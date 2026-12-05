#include "CO5300.h"
#include "Rgb565Wire.h"
#include "Board.h"
#include "AXP2101.h"
#include "XL9555.h"

#include "esp_lcd_co5300.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_heap_caps.h"
#include "esp_memory_utils.h"
#include "esp_idf_version.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "driver/gpio.h"
#include <algorithm>

namespace hardware::co5300 {
    namespace {
        constexpr char tag[] = "CO5300";
        constexpr spi_host_device_t host = SPI3_HOST;
        constexpr unsigned spi_hz = qspi_clock_hz;
        constexpr int x_gap = 22;
#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(6, 1, 0)
        constexpr bool direct_enabled = enable_direct_psram_dma;
#else
        constexpr bool direct_enabled = false;
#endif
        // 410*2 bytes per row; 16 rows is a multiple of 64 bytes.
        // The last 6 rows of a 502-row frame cannot satisfy that alignment.
        constexpr int direct_rows = 48;
        constexpr int aligned_rows = 16;
        static_assert(width * sizeof(uint16_t) * aligned_rows % direct_dma_alignment == 0);
        static_assert(direct_rows <= transfer_rows && direct_rows % aligned_rows == 0);
        constexpr int scratch_rows = transfer_rows; // Transport scratch, not an LVGL buffer.
        constexpr size_t scratch_bytes = width * scratch_rows * sizeof(uint16_t);
        constexpr size_t max_pixels = scratch_bytes / sizeof(uint16_t);
        // A/B switch: use two slots within the original allocation for large
        // synchronous frames. Partial LVGL async draws retain the whole buffer.
        constexpr bool pipeline_full_transfer = true;
        constexpr size_t slot_bytes = (scratch_bytes / 2) & ~size_t{3};
        constexpr size_t slot_pixels = slot_bytes / sizeof(uint16_t);
        static_assert(slot_bytes % 4 == 0 && 2 * slot_bytes <= scratch_bytes);
        static_assert(slot_pixels >= 2 * width);
        Status status{};
        bool bus_ready = false;
        bool panel_ready = false;
        bool gate_active = false; // Verified expander output, not panel readback.
        esp_lcd_panel_io_handle_t io = nullptr;
        esp_lcd_panel_handle_t panel = nullptr;
        uint8_t *scratch = nullptr;
        size_t scratch_capacity = 0;
        bool draw_pending = false; // Scratch must remain owned until the SDK queue drains.
        int64_t submitted_at_us = 0;
        TransferStats transfer_stats{};
        // Board installs a shared non-IRAM GPIO ISR service before init().
        // TE ISR only signals its dedicated static semaphore (no LVGL/SPI).
        StaticSemaphore_t te_storage{};
        SemaphoreHandle_t te_signal = nullptr;
        bool te_ready = false;
        bool te_suppressed = false;
        constexpr unsigned te_timeout_ms = 25;

        void te_isr(void *) {
            BaseType_t woken = pdFALSE;
            xSemaphoreGiveFromISR(te_signal, &woken);
            if(woken == pdTRUE) portYIELD_FROM_ISR();
        }

        void setup_te() {
            if(!enable_te_sync || te_ready) return;
            te_signal = xSemaphoreCreateBinaryStatic(&te_storage);
            if(!te_signal) {
                ESP_LOGW(tag, "TE semaphore unavailable; unsynchronized updates");
                return;
            }
            gpio_config_t cfg{};
            cfg.pin_bit_mask = 1ULL << board::pins::display_te;
            cfg.mode = GPIO_MODE_INPUT;
            cfg.pull_up_en = GPIO_PULLUP_DISABLE;
            cfg.pull_down_en = GPIO_PULLDOWN_ENABLE;
            cfg.intr_type = GPIO_INTR_DISABLE;
            auto err = gpio_config(&cfg);
            if(err == ESP_OK) err = gpio_isr_handler_add(board::pins::display_te, te_isr, nullptr);
            const bool installed = err == ESP_OK;
            if(installed) err = gpio_intr_disable(board::pins::display_te);
            if(err == ESP_OK) err = gpio_set_intr_type(board::pins::display_te, GPIO_INTR_POSEDGE);
            if(err != ESP_OK) {
                if(installed) gpio_isr_handler_remove(board::pins::display_te);
                ESP_LOGW(tag, "TE setup failed: %s; unsynchronized updates", esp_err_to_name(err));
                return;
            }
            te_ready = true;
        }

        // Only a complete visible frame is synchronized, once before its first
        // color submission. No wait while blank, asleep, or for widget bands.
        // On absent TE, fall back for the rest of this wake cycle. No polling,
        // GPIO wake source, or continuously enabled interrupt.
        void sync_te() {
            if(!te_ready || te_suppressed || !status.visible || status.state != State::awake) return;
            (void)xSemaphoreTake(te_signal, 0);
            const int64_t started = esp_timer_get_time();
            auto err = gpio_intr_enable(board::pins::display_te);
            bool edge = false;
            if(err == ESP_OK) {
                // FreeRTOS tick conversion plus one tick; scheduling can extend
                // the observed wall time beyond the nominal 25 ms timeout.
                edge = xSemaphoreTake(te_signal, pdMS_TO_TICKS(te_timeout_ms) + 1) == pdTRUE;
            }
            const auto disable = gpio_intr_disable(board::pins::display_te);
            transfer_stats.te_wait_us += esp_timer_get_time() - started;
            if(err != ESP_OK || disable != ESP_OK) {
                gpio_isr_handler_remove(board::pins::display_te);
                te_ready = false;
                ESP_LOGW(tag, "TE interrupt control failed; unsynchronized updates");
            } else if(edge) {
                ++transfer_stats.te_edges;
            } else {
                ++transfer_stats.te_timeouts;
                te_suppressed = true;
                ESP_LOGW(tag, "TE edge timeout; unsynchronized until next wake");
            }
        }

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
            const int64_t started = draw_pending ? esp_timer_get_time() : 0;
            const auto err = io ? esp_lcd_panel_io_tx_param(io, -1, nullptr, 0) : ESP_OK;
            if(draw_pending) {
                const int64_t ended = esp_timer_get_time();
                transfer_stats.wait_us += ended - started;
                if(err == ESP_OK) {
                    transfer_stats.inflight_us += ended - submitted_at_us;
                    draw_pending = false;
                }
            }
            return err;
        }

        void release_scratch() {
            if(scratch) {
                heap_caps_free(scratch);
                scratch = nullptr;
                scratch_capacity = 0;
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
#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(6, 1, 0)
                cfg.flags.psram_dma_direct = direct_enabled;
#endif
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
    TransferStats get_transfer_stats() { return transfer_stats; }

    esp_err_t init() {
        if(status.state == State::sleeping || status.state == State::awake) return ESP_OK;
        // Silence the managed driver's routine brightness INFO messages only.
        // Warnings/errors and this wrapper's diagnostics remain enabled.
        esp_log_level_set("co5300_spi", ESP_LOG_WARN);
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
        setup_te();
        status.state = State::awake;
        err = sleep();
        if(err == ESP_OK) {
            ESP_LOGI(tag, "Initialized: %dx%d RGB565, SPI3 QSPI requested %u Hz, offset=(%d,0); sleeping, ALDO2 retained",
                     width, height, spi_hz, x_gap);
            ESP_LOGI(tag, "Direct PSRAM DMA: %s (aligned full-frame regions only)",
                     direct_enabled ? "enabled/experimental" : "off");
            ESP_LOGI(tag, "TE synchronization: %s", te_ready ? "enabled/experimental (GPIO6)" : "off");
            ESP_LOGI(tag, "Full-frame transport: %s, scratch=%u bytes, slot=%u bytes",
                     pipeline_full_transfer ? "pipelined" : "sequential",
                     static_cast<unsigned>(scratch_bytes), static_cast<unsigned>(slot_bytes));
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
        te_suppressed = false;
        status.last_error = ESP_OK;
        return ESP_OK;
    }

    esp_err_t show() {
        if(status.state != State::awake) return ESP_ERR_INVALID_STATE;
        auto err = wait_draw();
        if(err != ESP_OK) return err;
        if(status.visible) return ESP_OK;
        err = esp_lcd_panel_disp_on_off(panel, true);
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
            auto err = wait_draw();
            if(err != ESP_OK) return err;
            err = esp_lcd_panel_co5300_set_brightness(panel, percent);
            if(err != ESP_OK) return fault(err);
        }
        status.brightness_percent = percent;
        return ESP_OK;
    }

    namespace {
        // Validate the entire region before any transfer is submitted.
        esp_err_t validate_draw(int x_start, int y_start, int x_end, int y_end, const uint16_t *pixels, size_t pixel_count) {
            if(!pixels || x_start != 0 || x_end <= 0 || x_end > width || y_start < 0 || y_end > height || y_end <= y_start ||
               (x_end & 1) || (y_start & 1) || (y_end & 1)) return ESP_ERR_INVALID_ARG;
            if(static_cast<size_t>(x_end) * (y_end - y_start) != pixel_count) return ESP_ERR_INVALID_ARG;
            if(status.state != State::awake) return ESP_ERR_INVALID_STATE;
            return ESP_OK;
        }
    }

    esp_err_t wait_draw() {
        if(status.state == State::fault) return status.last_error;
        if(!draw_pending) return ESP_OK;
        const auto err = drain();
        return err == ESP_OK ? ESP_OK : fault(err);
    }

    namespace {
        esp_err_t ensure_scratch(size_t needed = scratch_bytes) {
            if(scratch_capacity >= needed) return ESP_OK;
            if(draw_pending) return ESP_ERR_INVALID_STATE;
            release_scratch();
            scratch = static_cast<uint8_t *>(heap_caps_malloc(needed,
                MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA | MALLOC_CAP_8BIT));
            if(!scratch) return ESP_ERR_NO_MEM;
            scratch_capacity = needed;
            return ESP_OK;
        }

        void prepare_wire(uint8_t *dst, const uint16_t *pixels, size_t count, PixelOrder order) {
            const int64_t started = esp_timer_get_time();
            memcpy(dst, pixels, count * sizeof(uint16_t));
            const int64_t copied = esp_timer_get_time();
            transfer_stats.copy_us += copied - started;
            if(order == PixelOrder::native) {
                detail::swap_rgb565_wire(dst, count);
                transfer_stats.conversion_us += esp_timer_get_time() - copied;
            }
        }

        // Owner-only: prepared slot must not be modified until wait_draw().
        // The SDK still has exactly one outstanding color transfer at a time.
        esp_err_t submit_wire(int x_start, int y_start, int x_end, int y_end,
                              const uint8_t *wire, size_t count) {
            if(draw_pending) return ESP_ERR_INVALID_STATE;
            submitted_at_us = esp_timer_get_time();
            draw_pending = true; // A failure can leave a partial SDK queue.
            const auto err = esp_lcd_panel_draw_bitmap(panel, x_start, y_start, x_end, y_end, wire);
            transfer_stats.submit_us += esp_timer_get_time() - submitted_at_us;
            if(err != ESP_OK) return fault(err);
            ++transfer_stats.submitted;
            transfer_stats.bytes += count * sizeof(uint16_t);
            return ESP_OK;
        }
    }

    esp_err_t draw_rgb565_async(int x_start, int y_start, int x_end, int y_end, const uint16_t *pixels, size_t pixel_count, PixelOrder order) {
        auto err = validate_draw(x_start, y_start, x_end, y_end, pixels, pixel_count);
        if(err != ESP_OK) return err;
        if(pixel_count > max_pixels) return ESP_ERR_INVALID_SIZE;
        if(draw_pending) return ESP_ERR_INVALID_STATE;
        err = ensure_scratch();
        if(err != ESP_OK) return err;
        prepare_wire(scratch, pixels, pixel_count, order);
        return submit_wire(x_start, y_start, x_end, y_end, scratch, pixel_count);
    }

    esp_err_t draw_rgb565(int x_start, int y_start, int x_end, int y_end, const uint16_t *pixels, size_t pixel_count, PixelOrder order) {
        auto err = validate_draw(x_start, y_start, x_end, y_end, pixels, pixel_count);
        if(err != ESP_OK) return err;
        err = wait_draw();
        if(err != ESP_OK) return err;
        err = ensure_scratch();
        if(err != ESP_OK) return err;
        const bool pipeline = pipeline_full_transfer && pixel_count > max_pixels;
        const size_t capacity = pipeline ? slot_pixels : max_pixels;
        const int rows_per_transfer = static_cast<int>(capacity / static_cast<size_t>(x_end)) & ~1;
        unsigned slot = 0;
        for(int y = y_start; y < y_end;) {
            const int n = std::min(rows_per_transfer, y_end - y);
            const size_t samples = static_cast<size_t>(x_end) * n;
            uint8_t *wire = scratch + (pipeline ? slot * slot_bytes : 0);
            // In pipeline mode this slot is disjoint from the previous DMA
            // source, so convert while that transfer runs. In sequential mode
            // the prior iteration has already drained before we get here.
            prepare_wire(wire, pixels, samples, order);
            err = wait_draw();
            if(err != ESP_OK) return err; // fault() may free scratch; do not touch wire.
            if(y == 0 && x_end == width && y_start == 0 && y_end == height) sync_te();
            err = submit_wire(x_start, y, x_end, y + n, wire, samples);
            if(err != ESP_OK) return err;
            if(!pipeline) {
                err = wait_draw();
                if(err != ESP_OK) return err;
            }
            pixels += samples;
            y += n;
            slot ^= 1u;
        }
        // Never allow caller reuse, sleep or brightness change with DMA pending.
        return wait_draw();
    }

    esp_err_t draw_wire_frame(const uint16_t *pixels, size_t pixel_count) {
        auto err = validate_draw(0, 0, width, height, pixels, pixel_count);
        if(err != ESP_OK) return err;
        // Only this full-frame API may borrow the caller's storage. Generic
        // draw APIs always copy, even when direct DMA is enabled globally.
        if(!direct_enabled || !esp_ptr_external_ram(pixels) ||
           !esp_ptr_external_ram(reinterpret_cast<const uint8_t *>(pixels) + pixel_count * 2 - 1) ||
           reinterpret_cast<uintptr_t>(pixels) % direct_dma_alignment != 0) {
            return draw_rgb565(0, 0, width, height, pixels, pixel_count, PixelOrder::wire);
        }
        err = wait_draw();
        if(err != ESP_OK) return err;
        // Preallocate only the small unaligned tail before submitting anything.
        // A failed allocation cannot leave a partly updated frame.
        constexpr int tail_rows = height % aligned_rows;
        static_assert(tail_rows == 6);
        constexpr size_t tail_pixels = width * tail_rows;
        // The tail uses a temporary driver-owned buffer, retained on drain failure.
        err = ensure_scratch(tail_pixels * sizeof(uint16_t));
        if(err != ESP_OK) return err;
        constexpr int aligned_height = height - tail_rows;
        sync_te();
        for(int y = 0; y < aligned_height;) {
            const int n = std::min(direct_rows, aligned_height - y);
            const size_t count = static_cast<size_t>(width) * n;
            const auto *source = reinterpret_cast<const uint8_t *>(pixels + static_cast<size_t>(y) * width);
            err = submit_wire(0, y, width, y + n, source, count);
            if(err != ESP_OK) return err;
            err = wait_draw();
            if(err != ESP_OK) return err;
            transfer_stats.direct_bytes += count * sizeof(uint16_t);
            y += n;
        }
        prepare_wire(scratch, pixels + static_cast<size_t>(aligned_height) * width, tail_pixels, PixelOrder::wire);
        err = submit_wire(0, aligned_height, width, height, scratch, tail_pixels);
        return err == ESP_OK ? wait_draw() : err;
    }
}
