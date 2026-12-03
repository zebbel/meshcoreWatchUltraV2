#include "lvgl.h"
#include "esp_heap_caps.h"
#include <string.h>

#if LV_USE_STDLIB_MALLOC != LV_STDLIB_CUSTOM
#error "Stage 6.5 requires CONFIG_LV_USE_CUSTOM_MALLOC=y. See docs/LvglPort.md."
#endif

/* LVGL's public custom allocator contract. This is the shared PSRAM heap,
 * not a private pool. Never fall back silently to the BLE/DMA internal heap. */
#define LVGL_CAPS (MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)

void lv_mem_init(void) {}
void lv_mem_deinit(void) {}

lv_mem_pool_t lv_mem_add_pool(void *mem, size_t bytes)
{
    (void)mem;
    (void)bytes;
    return NULL; /* External heap; independent LVGL pools are unsupported. */
}

void lv_mem_remove_pool(lv_mem_pool_t pool) { (void)pool; }

void *lv_malloc_core(size_t size)
{
    return size ? heap_caps_malloc(size, LVGL_CAPS) : NULL;
}

void *lv_realloc_core(void *p, size_t new_size)
{
    if (!new_size) {
        heap_caps_free(p);
        return NULL;
    }
    /* ESP-IDF preserves the old allocation on realloc failure. */
    return heap_caps_realloc(p, new_size, LVGL_CAPS);
}

void lv_free_core(void *p) { heap_caps_free(p); }

void lv_mem_monitor_core(lv_mem_monitor_t *mon)
{
    if (!mon) return;
    multi_heap_info_t info = {0};
    heap_caps_get_info(&info, LVGL_CAPS);
    memset(mon, 0, sizeof(*mon));
    mon->total_size = info.total_allocated_bytes + info.total_free_bytes;
    mon->free_cnt = info.free_blocks;
    mon->free_size = info.total_free_bytes;
    mon->free_biggest_size = info.largest_free_block;
    mon->used_cnt = info.allocated_blocks;
    mon->max_used = mon->total_size > info.minimum_free_bytes
        ? mon->total_size - info.minimum_free_bytes : 0;
    if (mon->total_size) {
        mon->used_pct = (uint8_t)((100ULL * info.total_allocated_bytes) / mon->total_size);
    }
    if (mon->free_size) {
        mon->frag_pct = (uint8_t)(100 - (100ULL * mon->free_biggest_size) / mon->free_size);
    }
}

lv_result_t lv_mem_test_core(void)
{
    return heap_caps_check_integrity(LVGL_CAPS, true) ? LV_RESULT_OK : LV_RESULT_INVALID;
}
