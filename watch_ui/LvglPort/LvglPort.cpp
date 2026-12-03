#include "LvglPort.h"
#include "CO5300.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include <algorithm>
#include <stddef.h>

#if LVGL_VERSION_MAJOR != 9 || LVGL_VERSION_MINOR != 5 || LVGL_VERSION_PATCH != 0
#error "LVGL must be exactly 9.5.0 to match EEZ Studio."
#endif
#if LV_USE_STDLIB_MALLOC != LV_STDLIB_CUSTOM || LV_USE_OS != LV_OS_NONE || LV_COLOR_DEPTH != 16
#error "Use the Stage 6.5 LVGL allocator, single owner and RGB565 configuration."
#endif
#if LV_DRAW_BUF_STRIDE_ALIGN != 1 || LV_DRAW_SW_DRAW_UNIT_CNT != 1 || !LV_USE_DRAW_SW
#error "Use packed RGB565 and one software draw unit. See docs/LvglPort.md."
#endif

namespace watch_ui::lvgl_port {
namespace {
    namespace panel = hardware::co5300;
    constexpr char tag[] = "LvglPort";
    constexpr size_t stride = panel::width * sizeof(uint16_t);
    constexpr size_t bytes = stride * buffer_rows;
    constexpr size_t alignment = LV_DRAW_BUF_ALIGN > 16 ? LV_DRAW_BUF_ALIGN : 16;
    constexpr uint32_t caps = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;
    static_assert(panel::width % 2 == 0 && panel::height % 2 == 0 && buffer_rows % 2 == 0);
    static_assert(bytes == 41000);
    Status status;
    lv_display_t *display = nullptr;
    void *buffer = nullptr;
    bool full_refresh = false;
    int full_rows = 0;

    uint32_t tick_ms() { return static_cast<uint32_t>(esp_timer_get_time() / 1000); }

    // LVGL uses inclusive coordinates. The panel requires X=0 and even
    // half-open Y bounds. LVGL also uses this callback to round chunk heights.
    void round_area(lv_event_t *event)
    {
        auto *a = static_cast<lv_area_t *>(lv_event_get_param(event));
        if (!a || a->y1 > a->y2 || a->y2 < 0 || a->y1 >= panel::height) return;
        a->x1 = 0;
        a->x2 = panel::width - 1;
        a->y1 = std::max<int32_t>(0, a->y1) & ~1;
        a->y2 = std::min<int32_t>(panel::height - 1, a->y2) | 1;
    }

    void record_failure(esp_err_t err)
    {
        ++status.failed_flushes;
        if (status.last_error == ESP_OK) {
            status.last_error = err;
            ESP_LOGE(tag, "Display flush failed: %s", esp_err_to_name(err));
        }
    }

    void flush(lv_display_t *disp, const lv_area_t *a, uint8_t *pixels)
    {
        // Synchronous CO5300 transfers use private DMA scratch, so no pointer
        // to LVGL memory survives the draw. Always release LVGL's buffer.
        if (status.last_error != ESP_OK) {
            lv_display_flush_ready(disp);
            return;
        }
        if (!status.rendering || disp != display || !a || !pixels ||
            a->x1 != 0 || a->x2 != panel::width - 1 || a->y1 < 0 ||
            a->y2 >= panel::height || a->y2 < a->y1 || (a->y1 & 1) ||
            !(a->y2 & 1) || a->y2 - a->y1 + 1 > static_cast<int>(buffer_rows) ||
            reinterpret_cast<uintptr_t>(pixels) % alignof(uint16_t) != 0 ||
            lv_display_get_color_format(disp) != LV_COLOR_FORMAT_RGB565) {
            record_failure(ESP_ERR_INVALID_ARG);
        } else {
            const auto *active = lv_display_get_buf_active(disp);
            if (!active || active->header.stride != stride || pixels != buffer ||
                active->data_size < stride * static_cast<size_t>(a->y2 - a->y1 + 1)) {
                record_failure(ESP_ERR_INVALID_SIZE);
            } else {
                const size_t count = static_cast<size_t>(panel::width) * (a->y2 - a->y1 + 1);
                const esp_err_t err = panel::draw_rgb565(0, a->y1, panel::width, a->y2 + 1,
                    reinterpret_cast<const uint16_t *>(pixels), count);
                if (err != ESP_OK) record_failure(err);
                else {
                    ++status.successful_flushes;
                    if (full_refresh && a->y1 == full_rows) full_rows = a->y2 + 1;
                }
            }
        }
        lv_display_flush_ready(disp);
    }

    esp_err_t ensure_awake()
    {
        if (!status.initialized || panel::get_status().state != panel::State::awake)
            return ESP_ERR_INVALID_STATE;
        return ESP_OK;
    }

    esp_err_t finish_render()
    {
        if (status.last_error != ESP_OK) suspend();
        return status.last_error;
    }
}

esp_err_t init()
{
    if (status.initialized) return ESP_OK;
    if (lv_is_initialized()) return ESP_ERR_INVALID_STATE;
    // Allocate before LVGL initialization so a missing PSRAM draw buffer is
    // handled explicitly. Upstream LVGL's own assertions remain enabled.
    buffer = heap_caps_aligned_alloc(alignment, bytes, caps);
    if (!buffer) return status.last_error = ESP_ERR_NO_MEM;
    lv_init();
    lv_tick_set_cb(tick_ms);
    lv_timer_enable(false);
    display = lv_display_create(panel::width, panel::height);
    if (!display || lv_draw_buf_width_to_stride(panel::width, LV_COLOR_FORMAT_RGB565) != stride) {
        const esp_err_t err = display ? ESP_ERR_INVALID_SIZE : ESP_ERR_NO_MEM;
        if (display) lv_display_delete(display);
        display = nullptr;
        lv_deinit();
        heap_caps_free(buffer);
        buffer = nullptr;
        return status.last_error = err;
    }
    lv_display_set_color_format(display, LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers(display, buffer, nullptr, bytes, LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_add_event_cb(display, round_area, LV_EVENT_INVALIDATE_AREA, nullptr);
    lv_display_set_flush_cb(display, flush);
    status.initialized = true;
    status.buffer_bytes = bytes;
    status.last_error = ESP_OK;
    ESP_LOGI(tag, "Ready: LVGL 9.5.0, %dx%d RGB565, PSRAM buffer=%u bytes (%u rows), rendering suspended",
        panel::width, panel::height, static_cast<unsigned>(bytes), static_cast<unsigned>(buffer_rows));
    return ESP_OK;
}

Status get_status() { return status; }
lv_display_t *get_display() { return display; }

esp_err_t resume()
{
    const esp_err_t err = ensure_awake();
    if (err != ESP_OK) return err;
    if (status.rendering) return status.last_error;
    status.last_error = ESP_OK;
    status.rendering = true;
    lv_obj_invalidate(lv_display_get_screen_active(display));
    lv_timer_enable(true);
    return ESP_OK;
}

void suspend()
{
    if (!status.initialized) return;
    lv_timer_enable(false);
    status.rendering = false;
}

esp_err_t refresh_full()
{
    if (!status.rendering || ensure_awake() != ESP_OK) return ESP_ERR_INVALID_STATE;
    if (status.last_error != ESP_OK) return finish_render();
    full_refresh = true;
    full_rows = 0;
    lv_obj_invalidate(lv_display_get_screen_active(display));
    lv_refr_now(display);
    full_refresh = false;
    if (status.last_error == ESP_OK && full_rows != panel::height) record_failure(ESP_ERR_INVALID_STATE);
    return finish_render();
}

esp_err_t service(uint32_t &next_ms)
{
    next_ms = LV_NO_TIMER_READY;
    if (!status.initialized) return ESP_ERR_INVALID_STATE;
    if (!status.rendering) return status.last_error;
    if (ensure_awake() != ESP_OK) {
        suspend();
        return status.last_error = ESP_ERR_INVALID_STATE;
    }
    next_ms = lv_timer_handler();
    const esp_err_t err = finish_render();
    if (err != ESP_OK) next_ms = LV_NO_TIMER_READY;
    return err;
}
}
