#include "LvglPort.h"
#include "CO5300.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_pm.h"
#include "esp_private/esp_clk.h"
#include <algorithm>
#include <stddef.h>
#include <inttypes.h>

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
    // Set false to compare sequential and pipelined timing on the target.
    constexpr bool use_double_buffer = true;
    // Retain a screen-sized buffer: a page change fits in one LVGL flush,
    // but ordinary widget invalidations need not redraw the entire screen.
    // Disable dirty_regions to restore Stage 8.13 FULL rendering.
    constexpr bool prefer_full_frame = true;
    constexpr bool dirty_regions = true;
    constexpr bool boost_render_cpu = true;
    // Only reuse a complete frame transmitted since this resume,
    // and only while the panel is still blank. Process any newer dirties first.
    constexpr bool reuse_blank_frame = true;
    constexpr bool log_refresh_timings = true;
    constexpr size_t stride = panel::width * sizeof(uint16_t);
    constexpr size_t bytes = stride * buffer_rows;
    constexpr size_t frame_bytes = stride * panel::height;
    constexpr size_t alignment = LV_DRAW_BUF_ALIGN > panel::direct_dma_alignment ? LV_DRAW_BUF_ALIGN : panel::direct_dma_alignment;
    constexpr auto color_format = panel::render_swapped_rgb565 ? LV_COLOR_FORMAT_RGB565_SWAPPED : LV_COLOR_FORMAT_RGB565;
    constexpr auto pixel_order = panel::render_swapped_rgb565 ? panel::PixelOrder::wire : panel::PixelOrder::native;
    static_assert(!panel::render_swapped_rgb565 || LV_DRAW_SW_SUPPORT_RGB565_SWAPPED,
                  "Enable LVGL RGB565_SWAPPED software renderer in sdkconfig");
    constexpr uint32_t caps = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;
    static_assert(panel::width % 2 == 0 && panel::height % 2 == 0 && buffer_rows % 2 == 0);
    static_assert(bytes == 41000 && buffer_rows <= panel::transfer_rows);
    Status status;
    lv_display_t *display = nullptr;
    void *buffer = nullptr;
    void *buffer2 = nullptr;
    bool flush_pending = false;
    // Capacity, not LVGL render mode: a screen-sized PARTIAL buffer can
    // render a whole invalidation in one pass as well as a packed dirty band.
    bool full_frame_mode = false;
    const char *render_mode_name() {
        return full_frame_mode ? (dirty_regions ? "dirty" : "full") : "partial";
    }
    lv_obj_t *last_full_screen = nullptr;
    esp_pm_lock_handle_t render_lock = nullptr;
    int64_t first_flush_us = -1;

    // Owner-only scope: no lock persists across service passes or suspend.
    // Failure to create/acquire a performance lock is not a display fault.
    class RenderBoost {
        bool held_ = false;
    public:
        RenderBoost() {
            if (render_lock) {
                const auto err = esp_pm_lock_acquire(render_lock);
                held_ = err == ESP_OK;
                if (!held_) ESP_LOGW(tag, "Render CPU lock acquire failed: %s", esp_err_to_name(err));
            }
        }
        ~RenderBoost() {
            // A failed release is an invariant violation; do not silently leak
            // a global PM lock and prevent sleep. Match System's PM policy.
            if (held_) ESP_ERROR_CHECK(esp_pm_lock_release(render_lock));
        }
        RenderBoost(const RenderBoost &) = delete;
        RenderBoost &operator=(const RenderBoost &) = delete;
        bool held() const { return held_; }
    };
    int pending_y1 = 0, pending_y2 = 0;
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

    // LVGL 9.5 waits for the previous flush AFTER rendering its other buffer.
    // The owner drains the SDK queue here; no ISR calls LVGL and no new task is needed.
    void wait_flush(lv_display_t *disp)
    {
        if (flush_pending) {
            const auto err = panel::wait_draw();
            flush_pending = false;
            if (err != ESP_OK) record_failure(err);
            else {
                ++status.successful_flushes;
                if (full_refresh && pending_y1 == full_rows) full_rows = pending_y2 + 1;
            }
        }
        lv_display_flush_ready(disp);
    }

    void flush(lv_display_t *disp, const lv_area_t *a, uint8_t *pixels)
    {
        // Defensive check: LVGL normally invokes wait_flush before the next flush.
        if (flush_pending) {
            wait_flush(disp);
            record_failure(ESP_ERR_INVALID_STATE);
            return;
        }
        if (status.last_error != ESP_OK) {
            lv_display_flush_ready(disp);
            return;
        }
        if (!status.rendering || disp != display || !a || !pixels ||
            a->x1 != 0 || a->x2 != panel::width - 1 || a->y1 < 0 ||
            a->y2 >= panel::height || a->y2 < a->y1 || (a->y1 & 1) ||
            !(a->y2 & 1) || a->y2 - a->y1 + 1 > (full_frame_mode ? panel::height : static_cast<int>(buffer_rows)) ||
            (full_frame_mode && !dirty_regions && (a->y1 != 0 || a->y2 != panel::height - 1)) ||
            reinterpret_cast<uintptr_t>(pixels) % alignof(uint16_t) != 0 ||
            lv_display_get_color_format(disp) != color_format) {
            record_failure(ESP_ERR_INVALID_ARG);
        } else {
            const auto *active = lv_display_get_buf_active(disp);
            if (!active || active->header.stride != stride || (pixels != buffer && pixels != buffer2) ||
                active->data != pixels || active->data_size < stride * static_cast<size_t>(a->y2 - a->y1 + 1)) {
                record_failure(ESP_ERR_INVALID_SIZE);
            } else {
                const size_t count = static_cast<size_t>(panel::width) * (a->y2 - a->y1 + 1);
                if (first_flush_us < 0) first_flush_us = esp_timer_get_time();
                if (full_frame_mode) {
                    // PARTIAL mode supplies a packed dirty band at buffer base;
                    // do not offset the source by y. A full invalidation still
                    // fits in this allocation and is rendered before any DMA.
                    const bool whole = a->y1 == 0 && a->y2 == panel::height - 1;
                    const auto *source = reinterpret_cast<const uint16_t *>(pixels);
                    // Only a whole, long-lived wire frame qualifies for direct
                    // DMA (disabled after the Stage 8.12 B hardware failure).
                    const auto err = whole && pixel_order == panel::PixelOrder::wire
                        ? panel::draw_wire_frame(source, count)
                        : panel::draw_rgb565(0, a->y1, panel::width, a->y2 + 1, source, count, pixel_order);
                    if (err != ESP_OK) record_failure(err);
                    else {
                        ++status.successful_flushes;
                        auto *active_screen = lv_display_get_screen_active(disp);
                        if (whole) last_full_screen = active_screen;
                        else if (last_full_screen != active_screen) last_full_screen = nullptr;
                        if (full_refresh && a->y1 == full_rows) full_rows = a->y2 + 1;
                    }
                    lv_display_flush_ready(disp);
                    return;
                }
                const auto err = panel::draw_rgb565_async(0, a->y1, panel::width, a->y2 + 1,
                    reinterpret_cast<const uint16_t *>(pixels), count, pixel_order);
                if (err != ESP_OK) record_failure(err);
                else {
                    pending_y1 = a->y1;
                    pending_y2 = a->y2;
                    flush_pending = true;
                    // Do not release LVGL's flush until the owner drains DMA.
                    return;
                }
            }
        }
        lv_display_flush_ready(disp);
    }

    // One timing report per service/refresh that submitted pixels. No polling,
    // no per-strip logging. Inflight is an upper bound (includes render overlap).
    void report_refresh(const char *kind, int64_t started, const panel::TransferStats &before,
                        int cpu_start, bool boosted)
    {
        if (!log_refresh_timings) return;
        const auto after = panel::get_transfer_stats();
        const uint64_t transfers = after.submitted - before.submitted;
        if (!transfers) return;
        const uint64_t wall = esp_timer_get_time() - started;
        const uint64_t convert = after.conversion_us - before.conversion_us;
        const uint64_t submit = after.submit_us - before.submit_us;
        const uint64_t wait = after.wait_us - before.wait_us;
        const uint64_t copy = after.copy_us - before.copy_us;
        const uint64_t direct = after.direct_bytes - before.direct_bytes;
        const uint64_t te_wait = after.te_wait_us - before.te_wait_us;
        const uint64_t driver = copy + convert + submit + wait + te_wait;
        const uint64_t other = wall > driver ? wall - driver : 0;
        const uint64_t before_flush = first_flush_us >= started ? first_flush_us - started : 0;
        const uint64_t flush_phase = wall > before_flush ? wall - before_flush : 0;
        ESP_LOGI(tag, "%s: wall=%" PRIu64 " us, lvgl_other=%" PRIu64 " us, convert=%" PRIu64
            " us, copy=%" PRIu64 " us, direct_bytes=%" PRIu64 ", submit=%" PRIu64 " us, wait=%" PRIu64 " us, inflight<=%" PRIu64
            " us, transfers=%" PRIu64 ", bytes=%" PRIu64
            ", te_wait=%" PRIu64 " us, te_edges=%" PRIu64 ", te_timeouts=%" PRIu64
            ", mode=%s, cpu=%d/%d MHz, boost=%d, before_flush=%" PRIu64 " us, flush_phase=%" PRIu64 " us, screen=%p",
            kind, wall, other, convert, copy, direct, submit, wait, after.inflight_us - before.inflight_us,
            transfers, after.bytes - before.bytes, te_wait, after.te_edges - before.te_edges,
            after.te_timeouts - before.te_timeouts, render_mode_name(),
            cpu_start, esp_clk_cpu_freq() / 1000000, static_cast<int>(boosted), before_flush,
            flush_phase, static_cast<void *>(lv_display_get_screen_active(display)));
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
    if (prefer_full_frame) {
        buffer = heap_caps_aligned_alloc(alignment, frame_bytes, caps);
        full_frame_mode = buffer != nullptr;
        if (!buffer) ESP_LOGW(tag, "Full PSRAM frame unavailable; using partial rendering");
    }
    if (!full_frame_mode) {
        buffer = heap_caps_aligned_alloc(alignment, bytes, caps);
        if (!buffer) return status.last_error = ESP_ERR_NO_MEM;
        if (use_double_buffer) buffer2 = heap_caps_aligned_alloc(alignment, bytes, caps);
        if (use_double_buffer && !buffer2) ESP_LOGW(tag, "Second PSRAM draw buffer unavailable; using single buffer");
    }
    lv_init();
    lv_tick_set_cb(tick_ms);
    lv_timer_enable(false);
    display = lv_display_create(panel::width, panel::height);
    if (!display || lv_draw_buf_width_to_stride(panel::width, color_format) != stride) {
        const esp_err_t err = display ? ESP_ERR_INVALID_SIZE : ESP_ERR_NO_MEM;
        if (display) lv_display_delete(display);
        display = nullptr;
        lv_deinit();
        heap_caps_free(buffer);
        if (buffer2) heap_caps_free(buffer2);
        buffer = buffer2 = nullptr;
        full_frame_mode = false;
        return status.last_error = err;
    }
    lv_display_set_color_format(display, color_format);
    const size_t draw_bytes = full_frame_mode ? frame_bytes : bytes;
    lv_display_set_buffers(display, buffer, buffer2, draw_bytes,
        full_frame_mode && !dirty_regions ? LV_DISPLAY_RENDER_MODE_FULL : LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_add_event_cb(display, round_area, LV_EVENT_INVALIDATE_AREA, nullptr);
    lv_display_set_flush_cb(display, flush);
    lv_display_set_flush_wait_cb(display, wait_flush);
    if (boost_render_cpu) {
        const auto err = esp_pm_lock_create(ESP_PM_CPU_FREQ_MAX, 0, "lvgl_render", &render_lock);
        if (err != ESP_OK) {
            render_lock = nullptr;
            ESP_LOGW(tag, "Render CPU lock unavailable: %s", esp_err_to_name(err));
        }
    }
    status.initialized = true;
    status.buffer_bytes = draw_bytes * (buffer2 ? 2 : 1);
    status.last_error = ESP_OK;
    ESP_LOGI(tag, "Ready: LVGL 9.5.0, %dx%d %s, %u PSRAM buffer(s), %u bytes total (%u rows each), mode=%s, CPU lock=%s, rendering suspended",
        panel::width, panel::height, panel::render_swapped_rgb565 ? "RGB565_SWAPPED" : "RGB565", buffer2 ? 2u : 1u, static_cast<unsigned>(status.buffer_bytes),
        full_frame_mode ? static_cast<unsigned>(panel::height) : buffer_rows,
        render_mode_name(), render_lock ? "enabled" : "off");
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
    last_full_screen = nullptr;
    status.rendering = true;
    lv_obj_invalidate(lv_display_get_screen_active(display));
    lv_timer_enable(true);
    return ESP_OK;
}

void suspend()
{
    if (!status.initialized) return;
    if (flush_pending) wait_flush(display);
    lv_timer_enable(false);
    last_full_screen = nullptr;
    status.rendering = false;
}

esp_err_t refresh_full()
{
    if (!status.rendering || ensure_awake() != ESP_OK) return ESP_ERR_INVALID_STATE;
    if (status.last_error != ESP_OK) return finish_render();
    const RenderBoost boost;
    const int cpu_start = esp_clk_cpu_freq() / 1000000;
    const auto before = panel::get_transfer_stats();
    const int64_t started = esp_timer_get_time();
    first_flush_us = -1;
    full_refresh = true;
    full_rows = 0;
    const bool may_reuse = reuse_blank_frame && full_frame_mode && !panel::get_status().visible &&
        last_full_screen && last_full_screen == lv_display_get_screen_active(display);
    if (!may_reuse) lv_obj_invalidate(lv_display_get_screen_active(display));
    lv_refr_now(display);
    // A prior full frame was already drained in this wake cycle. LVGL has
    // now processed newer invalidations (if any). A change of active screen
    // without a corresponding full flush must still force a complete redraw.
    if (may_reuse && status.last_error == ESP_OK && full_rows != panel::height) {
        if (last_full_screen == lv_display_get_screen_active(display)) {
            full_rows = panel::height;
            if (log_refresh_timings) ESP_LOGI(tag, "full: reused completed blank frame; newer dirty bands drained");
        } else {
            lv_obj_invalidate(lv_display_get_screen_active(display));
            lv_refr_now(display);
        }
    }
    // The final flush is not necessarily waited by LVGL. Drain before coverage
    // validation and before the caller can make the panel visible.
    if (flush_pending) wait_flush(display);
    full_refresh = false;
    report_refresh("full", started, before, cpu_start, boost.held());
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
    const RenderBoost boost;
    const int cpu_start = esp_clk_cpu_freq() / 1000000;
    const auto before = panel::get_transfer_stats();
    const int64_t started = esp_timer_get_time();
    first_flush_us = -1;
    next_ms = lv_timer_handler();
    // Leave no pending DMA across owner passes, sleep, or shutdown.
    if (flush_pending) wait_flush(display);
    report_refresh("service", started, before, cpu_start, boost.held());
    const esp_err_t err = finish_render();
    if (err != ESP_OK) next_ms = LV_NO_TIMER_READY;
    return err;
}
}
