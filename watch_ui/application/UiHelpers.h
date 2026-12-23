#pragma once

#include "lvgl.h"
#include <cstdio>
#include <cstring>
#include <stdint.h>

namespace watch_ui::application::ui_helpers {
    // Returns true only when the widget changes.

    inline bool set_text(lv_obj_t *obj, const char *text) {
        if (!obj || !text || std::strcmp(lv_label_get_text(obj), text) == 0) return false;
        lv_label_set_text(obj, text);
        return true;
    }

    inline bool set_text(lv_obj_t *obj, uint32_t value, const char *suffix = "") {
        char text[16];
        std::snprintf(text, sizeof(text), "%lu%s", static_cast<unsigned long>(value), suffix);
        return set_text(obj, text);
    }

    inline bool set_seconds(lv_obj_t *obj, uint64_t value_us){
        char text[24];
        std::snprintf(text, sizeof(text), "%.1f s", static_cast<double>(value_us) / 1000000.0);
        return set_text(obj, text);
    }

    inline bool set_minutes_seconds(lv_obj_t *obj, uint32_t value){
        char text[24];
        std::snprintf(text, sizeof(text), "%02llu:%02llu", static_cast<unsigned long long>(value / 60), static_cast<unsigned long long>(value % 60));
        return set_text(obj, text);
    }

    inline bool set_bar(lv_obj_t *obj, int32_t value, lv_anim_enable_t anim = LV_ANIM_OFF) {
        if (!obj || lv_bar_get_value(obj) == value) return false;
        lv_bar_set_value(obj, value, anim);
        return true;
    }

    inline void set_switch(lv_obj_t *obj, bool value){
        if(value){
            lv_obj_add_state(obj, LV_STATE_CHECKED);
        } else {
            lv_obj_remove_state(obj, LV_STATE_CHECKED);
        }
    }

    inline bool set_arc_value(lv_obj_t *arc, int32_t value) {
        if (!arc || lv_arc_get_value(arc) == value) return false;
        lv_arc_set_value(arc, value);
        return true;
    }

    inline bool set_text_color(lv_obj_t *obj, lv_color_t color) {
        if (!obj || lv_color_eq(lv_obj_get_style_text_color(obj, LV_PART_MAIN), color)) return false;
        lv_obj_set_style_text_color(obj, color, LV_PART_MAIN);
        return true;
    }

    inline bool set_hidden(lv_obj_t *obj, bool hidden) {
        if (!obj || lv_obj_has_flag(obj, LV_OBJ_FLAG_HIDDEN) == hidden) return false;
        if (hidden) lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_remove_flag(obj, LV_OBJ_FLAG_HIDDEN);
        return true;
    }

    inline bool set_enabled(lv_obj_t *obj, bool enabled) {
        if (!obj || lv_obj_has_state(obj, LV_STATE_DISABLED) == !enabled) return false;
        if (enabled) lv_obj_remove_state(obj, LV_STATE_DISABLED);
        else lv_obj_add_state(obj, LV_STATE_DISABLED);
        return true;
    }

    inline void make_passive(lv_obj_t *obj) {
        if (!obj) return;
        lv_obj_remove_flag(obj, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_remove_flag(obj, LV_OBJ_FLAG_CLICK_FOCUSABLE);
        lv_obj_remove_flag(obj, LV_OBJ_FLAG_SCROLLABLE);

        const auto count = lv_obj_get_child_count(obj);
        for (uint32_t i = 0; i < count; ++i)
            make_passive(lv_obj_get_child(obj, static_cast<int32_t>(i)));
    }
}