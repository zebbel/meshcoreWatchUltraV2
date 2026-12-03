#include "CO5300.h"
#include "Board.h"
#include "AXP2101.h"
#include "XL9555.h"

#include "esp_lcd_co5300.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <algorithm>

namespace hardware::co5300 {
    namespace {
        constexpr char tag[] = "CO5300";
        constexpr spi_host_device_t host = SPI3_HOST;
        constexpr unsigned spi_hz = 40000000;
        constexpr int x_gap = 22;
        constexpr int scratch_rows = 8; // Transport scratch, not an LVGL buffer.
        constexpr size_t scratch_bytes = width * scratch_rows * sizeof(uint16_t);
        constexpr size_t max_pixels = scratch_bytes / sizeof(uint16_t);
        Status status{};
        bool bus_ready = false;
        bool panel_ready = false;
        bool gate_active = false; // Verified expander output, not panel readback.
        esp_lcd_panel_io_handle_t io = nullptr;
        esp_lcd_panel_handle_t panel = nullptr;
        uint8_t *scratch = nullptr;

        // T-Watch Ultra 2.06-inch panel settings, based on the board vendor's
        // CO5300 register sequence. Blank before DISPON as well as after init.
        // Static data lifetime is required by esp_lcd_co5300.
        constexpr uint8_t zero[] = {0x00};
        constexpr uint8_t iface[] = {0x80};
        constexpr uint8_t control[] = {0x20};
        constexpr uint8_t current[] = {0xff};
        constexpr uint8_t columns[] = {0x00, 0x16, 0x01, 0xaf};
        constexpr uint8_t rows[] = {0x00, 0x00, 0x01, 0xf5};
        const co5300_lcd_init_cmd_t init_commands[] = {
            {0xfe, zero, sizeof(zero), 0},
            {0xc4, iface, sizeof(iface), 0},
            // The pinned driver sets COLMOD (0x3A = 0x55) for 16 bpp.
            {0x35, zero, sizeof(zero), 0},
            {0x53, control, sizeof(control), 0},
            {0x63, current, sizeof(current), 0},
            {0x2a, columns, sizeof(columns), 0},
            {0x2b, rows, sizeof(rows), 0},
            {0x51, zero, sizeof(zero), 0},
            {0x11, nullptr, 0, 120},
            {0x29, nullptr, 0, 120},
            {0x51, zero, sizeof(zero), 0},
        };

        void settle(unsigned milliseconds) {
            // Round up and allow a partial starting tick.
            vTaskDelay(pdMS_TO_TICKS(milliseconds) + 1);
        }

        void retain_first(esp_err_t &first, esp_err_t next) {
            if(first == ESP_OK && next != ESP_OK) first = next;
        }

        esp_err_t set_gate(bool enabled) {
            const auto err = xl9555::set_display_enabled(enabled);
            gate_active = err == ESP_OK && enabled;
            return err;
        }

        esp_err_t drain() {
            // The documented parameter path drains queued color DMA. -1 sends
            // no command, and zero parameters generate no panel transaction.
            return io ? esp_lcd_panel_io_tx_param(io, -1, nullptr, 0) : ESP_OK;
        }

        void release_scratch() {
            if(scratch) {
                heap_caps_free(scratch);
                scratch = nullptr;
            }
        }

        esp_err_t fault(esp_err_t reason) {
            status.state = State::fault;
            status.last_error = reason;
            // Best effort, never claim physical sleep on a failed operation.
            // If DMA cannot be drained, retain its owned storage for recovery.
            esp_err_t cleanup = drain();
            if(cleanup == ESP_OK) {
                release_scratch();
                if(panel_ready && gate_active) {
                    retain_first(cleanup, esp_lcd_panel_co5300_set_brightness(panel, 0));
                    retain_first(cleanup, esp_lcd_panel_disp_on_off(panel, false));
                    retain_first(cleanup, esp_lcd_panel_disp_sleep(panel, true));
                }
            }
            const auto disable = set_gate(false);
            retain_first(cleanup, disable);
            // On failure visible=false is only the desired fail-closed state.
            status.visible = false;
            panel_ready = false;
            ESP_LOGE(tag, "Display fault: %s; cleanup=%s; ALDO2 not disabled",
                     esp_err_to_name(reason), esp_err_to_name(cleanup));
            return reason;
        }

        esp_err_t create_transport() {
            esp_err_t err = ESP_OK;
            if(!bus_ready) {
                spi_bus_config_t bus{};
                bus.sclk_io_num = board::pins::display_sck;
                bus.data0_io_num = board::pins::display_d0;
                bus.data1_io_num = board::pins::display_d1;
                bus.data2_io_num = board::pins::display_d2;
                bus.data3_io_num = board::pins::display_d3;
                bus.data4_io_num = -1;
                bus.data5_io_num = -1;
                bus.data6_io_num = -1;
                bus.data7_io_num = -1;
                bus.max_transfer_sz = scratch_bytes;
                bus.flags = SPICOMMON_BUSFLAG_MASTER | SPICOMMON_BUSFLAG_QUAD;
                err = spi_bus_initialize(host, &bus, SPI_DMA_CH_AUTO);
                if(err != ESP_OK) return err;
                bus_ready = true;
            }
            if(!io) {
                esp_lcd_panel_io_spi_config_t cfg{};
                cfg.cs_gpio_num = board::pins::display_cs;
                cfg.dc_gpio_num = static_cast<gpio_num_t>(-1);
                cfg.spi_mode = 0;
                cfg.pclk_hz = spi_hz;
                cfg.trans_queue_depth = 1;
                cfg.lcd_cmd_bits = 32;
                cfg.lcd_param_bits = 8;
                cfg.flags.quad_mode = true;
                esp_lcd_panel_io_handle_t created = nullptr;
                err = esp_lcd_new_panel_io_spi(static_cast<esp_lcd_spi_bus_handle_t>(host), &cfg, &created);
                if(err != ESP_OK) return err;
                io = created;
            }
            if(!panel) {
                co5300_vendor_config_t vendor{};
                vendor.init_cmds = init_commands;
                vendor.init_cmds_size = sizeof(init_commands) / sizeof(init_commands[0]);
                vendor.flags.use_qspi_interface = true;
                esp_lcd_panel_dev_config_t cfg{};
                // LilyGO's Ultra reference uses software reset, no reset GPIO.
                // v2.2.0 enters deep standby if a reset GPIO is configured;
                // retain normal Sleep In/Out for decision 1B.
                cfg.reset_gpio_num = static_cast<gpio_num_t>(-1);
                cfg.rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB;
                cfg.bits_per_pixel = 16;
                cfg.vendor_config = &vendor;
                esp_lcd_panel_handle_t created = nullptr;
                err = esp_lcd_new_panel_co5300(io, &cfg, &created);
                if(err != ESP_OK) return err;
                panel = created;
            }
            return ESP_OK;
        }

        esp_err_t blank() {
            auto err = esp_lcd_panel_co5300_set_brightness(panel, 0);
            if(err == ESP_OK) err = esp_lcd_panel_disp_on_off(panel, false);
            if(err == ESP_OK) status.visible = false;
            return err;
        }
    }

    Status get_status() { return status; }

    esp_err_t init() {
        if(status.state == State::sleeping || status.state == State::awake) return ESP_OK;
        // Keep the gate disabled until supply settles. Do not cut the shared
        // display/touch supply during ordinary sleep or on display faults.
        auto err = set_gate(false);
        if(err == ESP_OK) err = drain();
        if(err == ESP_OK) release_scratch();
        if(err == ESP_OK) err = axp2101::set_power(axp2101::Rail::display, true);
        if(err != ESP_OK) return fault(err);
        settle(20);
        err = set_gate(true);
        if(err != ESP_OK) return fault(err);
        settle(20);
        err = create_transport();
        if(err == ESP_OK) err = esp_lcd_panel_reset(panel);
        if(err == ESP_OK) err = esp_lcd_panel_init(panel);
        if(err != ESP_OK) return fault(err);
        panel_ready = true;
        err = esp_lcd_panel_set_gap(panel, x_gap, 0);
        if(err != ESP_OK) return fault(err);
        status.state = State::awake;
        err = sleep();
        if(err == ESP_OK) {
            ESP_LOGI(tag, "Initialized: %dx%d RGB565, SPI3 QSPI %u Hz, offset=(%d,0); sleeping, ALDO2 retained",
                     width, height, spi_hz, x_gap);
        }
        return err;
    }

    esp_err_t wake() {
        if(status.state == State::awake) return ESP_OK;
        if(status.state != State::sleeping) return ESP_ERR_INVALID_STATE;
        auto err = set_gate(true);
        if(err != ESP_OK) return fault(err);
        settle(20);
        err = esp_lcd_panel_disp_sleep(panel, false);
        if(err == ESP_OK) err = blank();
        if(err != ESP_OK) return fault(err);
        status.state = State::awake;
        status.last_error = ESP_OK;
        return ESP_OK;
    }

    esp_err_t show() {
        if(status.state != State::awake) return ESP_ERR_INVALID_STATE;
        if(status.visible) return ESP_OK;
        auto err = esp_lcd_panel_disp_on_off(panel, true);
        if(err == ESP_OK) err = esp_lcd_panel_co5300_set_brightness(panel, status.brightness_percent);
        if(err != ESP_OK) return fault(err);
        status.visible = true;
        return ESP_OK;
    }

    esp_err_t sleep() {
        if(status.state == State::sleeping) return ESP_OK;
        if(status.state != State::awake) return ESP_ERR_INVALID_STATE;
        auto err = drain();
        if(err == ESP_OK) release_scratch();
        if(err == ESP_OK) err = blank();
        if(err == ESP_OK) err = esp_lcd_panel_disp_sleep(panel, true);
        // Normal Sleep In has a 120 ms settling delay in the pinned driver.
        if(err == ESP_OK) err = set_gate(false);
        if(err != ESP_OK) return fault(err);
        status.state = State::sleeping;
        status.last_error = ESP_OK;
        return ESP_OK;
    }

    esp_err_t set_brightness(uint8_t percent) {
        if(percent > 100) return ESP_ERR_INVALID_ARG;
        if(status.state == State::fault) return ESP_ERR_INVALID_STATE;
        if(status.brightness_percent == percent) return ESP_OK;
        if(status.state == State::awake && status.visible) {
            const auto err = esp_lcd_panel_co5300_set_brightness(panel, percent);
            if(err != ESP_OK) return fault(err);
        }
        status.brightness_percent = percent;
        return ESP_OK;
    }

    esp_err_t draw_rgb565(int x_start, int y_start, int x_end, int y_end,
                         const uint16_t *pixels, size_t pixel_count) {
        // LilyGO's LVGL rounder expands Ultra invalidations to start at x=0
        // and even boundaries. Keep the hardware API conservatively aligned.
        if(!pixels || x_start != 0 || x_end <= 0 || x_end > width ||
           y_start < 0 || y_end > height || y_end <= y_start ||
           (x_end & 1) || (y_start & 1) || (y_end & 1)) return ESP_ERR_INVALID_ARG;
        const size_t count = static_cast<size_t>(x_end) * (y_end - y_start);
        if(count != pixel_count) return ESP_ERR_INVALID_ARG;
        if(status.state != State::awake) return ESP_ERR_INVALID_STATE;
        if(!scratch) {
            scratch = static_cast<uint8_t *>(heap_caps_malloc(scratch_bytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA | MALLOC_CAP_8BIT));
            if(!scratch) return ESP_ERR_NO_MEM;
        }
        // DMA source is owned here, converted to MSB-first bytes. Limit each
        // transfer to an even number of rows and wait before recycling it.
        static_assert(max_pixels >= 2 * width, "scratch must hold two rows");
        const int rows_per_transfer = static_cast<int>(max_pixels / static_cast<size_t>(x_end)) & ~1;
        for(int y = y_start; y < y_end;) {
            const int n = std::min(rows_per_transfer, y_end - y);
            const size_t samples = static_cast<size_t>(x_end) * n;
            for(size_t i = 0; i < samples; ++i) {
                const uint16_t value = pixels[i];
                scratch[2 * i] = static_cast<uint8_t>(value >> 8);
                scratch[2 * i + 1] = static_cast<uint8_t>(value);
            }
            auto err = esp_lcd_panel_draw_bitmap(panel, x_start, y, x_end, y + n, scratch);
            // Drain even on a failed submission: a partial SDK queue may exist.
            retain_first(err, drain());
            if(err != ESP_OK) return fault(err);
            pixels += samples;
            y += n;
        }
        return ESP_OK;
    }
}
