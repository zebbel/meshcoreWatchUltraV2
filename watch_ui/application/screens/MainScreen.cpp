#include "MainScreen.h"
#include "Display.h"
#include "Navigation.h"
#include "screens.h"
#include "esp_log.h"
#include <algorithm>
#include <cstdlib>

namespace watch_ui::application {
    namespace {
        constexpr char tag[] = "MainScreen";
        constexpr int32_t gap = 10;
        constexpr int32_t full_scale = 256;
        constexpr int32_t neighbor_scale = 141;
        constexpr int32_t min_scale = 102;
        constexpr uint32_t item_count = 5;

        struct Item {
            lv_obj_t *slot;
            lv_obj_t *button;
            const char *name;
        };

        // The generated object pointers remain stable when children are reordered.
        void menu_items(Item (&items)[item_count]){
            items[0] = {objects.messages_slot, objects.messages_button, "Messages"};
            items[1] = {objects.contacts_slot, objects.contacts_button, "Contacts"};
            items[2] = {objects.activity_slot, objects.activity_button, "Activity"};
            items[3] = {objects.gps_slot, objects.gps_button, "GPS"};
            items[4] = {objects.sleep_slot, objects.sleep_button, "Sleep"};
        }

        int32_t center_x(const lv_obj_t *obj){
            lv_area_t area;
            lv_obj_get_coords(obj, &area);
            return area.x1 + lv_area_get_width(&area) / 2;
        }

        lv_obj_t *nearest_slot(){
            auto *carousel = objects.menu_carousel;
            auto *nearest = lv_obj_get_child(carousel, 0);
            const int32_t center = center_x(carousel);
            auto distance = std::abs(center_x(nearest) - center);
            for(uint32_t i = 1; i < item_count; ++i){
                auto *slot = lv_obj_get_child(carousel, static_cast<int32_t>(i));
                const auto d = std::abs(center_x(slot) - center);
                if(d < distance){
                    nearest = slot; 
                    distance = d;
                }
            }
            return nearest;
        }

        bool dragging(lv_obj_t *carousel){
            for(auto *indev = lv_indev_get_next(nullptr); indev; indev = lv_indev_get_next(indev)){
                if(lv_indev_get_scroll_obj(indev) == carousel && lv_indev_get_state(indev) == LV_INDEV_STATE_PRESSED) return true;
            }
            return false;
        }

        bool accepts_input(){
            const auto status = display::get_status();
            return status.state == display::State::awake && status.requested_awake && !status.shutdown_held && navigation::visible() == SCREEN_ID_MAIN && navigation::requested() == SCREEN_ID_MAIN && !navigation::is_transitioning();
        }

        // LVGL circular scrolling example: recycle a boundary child and compensate
        // its displacement. Measure an unchanged anchor after layout rather than
        // assuming that LVGL retained the old scroll offset during relayout.
        void move_and_compensate(lv_obj_t *carousel, lv_obj_t *moving, int32_t index, lv_obj_t *anchor){
            const int32_t before = center_x(anchor);
            lv_obj_move_to_index(moving, index);
            lv_obj_update_layout(carousel);
            const int32_t delta = center_x(anchor) - before;
            lv_obj_scroll_to_x(carousel, lv_obj_get_scroll_x(carousel) + delta, LV_ANIM_OFF);
        }
    }

    void MainScreen::init(){
        auto *carousel = objects.menu_carousel;
        Item items[item_count];
        menu_items(items);
        if(!carousel || lv_obj_get_child_count(carousel) != item_count){
            ESP_LOGE(tag, "Expected four EEZ carousel slots");
            return;
        }
        for(const auto &item : items){
            if(!item.slot || !item.button || lv_obj_get_parent(item.slot) != carousel ||
               lv_obj_get_parent(item.button) != item.slot){
                ESP_LOGE(tag, "Invalid EEZ carousel widget hierarchy");
                return;
            }
        }

        lv_obj_update_layout(carousel);
        const int32_t width = lv_obj_get_width(carousel);
        const int32_t slot_width = lv_obj_get_width(items[0].slot);
        // Four equal slots must cover the viewport throughout the central band.
        // At either band edge the opposite boundary slot must be offscreen.
        if(slot_width <= 0 || width < slot_width || (width - slot_width) % 2 != 0 || width > 3 * slot_width + 2 * gap){
            ESP_LOGE(tag, "Unsupported carousel dimensions");
            return;
        }
        for(const auto &item : items){
            if(lv_obj_get_width(item.slot) != slot_width){
                ESP_LOGE(tag, "Carousel slots must have equal widths");
                return;
            }
        }

        const int32_t pad = (width - slot_width) / 2;
        lv_obj_set_style_pad_left(carousel, pad, LV_PART_MAIN);
        lv_obj_set_style_pad_right(carousel, pad, LV_PART_MAIN);
        lv_obj_set_style_pad_column(carousel, gap, LV_PART_MAIN);
        lv_obj_add_flag(carousel, static_cast<lv_obj_flag_t>(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_SCROLL_ONE | LV_OBJ_FLAG_SCROLL_MOMENTUM));
        lv_obj_remove_flag(carousel, static_cast<lv_obj_flag_t>(LV_OBJ_FLAG_SCROLL_ELASTIC | LV_OBJ_FLAG_SCROLL_CHAIN_HOR | LV_OBJ_FLAG_SCROLL_CHAIN_VER));
        lv_obj_set_scroll_dir(carousel, LV_DIR_HOR);
        lv_obj_set_scroll_snap_x(carousel, LV_SCROLL_SNAP_CENTER);
        lv_obj_set_scroll_snap_y(carousel, LV_SCROLL_SNAP_NONE);
        lv_obj_set_scrollbar_mode(carousel, LV_SCROLLBAR_MODE_OFF);

        for(const auto &item : items){
            lv_obj_add_flag(item.slot, static_cast<lv_obj_flag_t>(LV_OBJ_FLAG_SNAPPABLE | LV_OBJ_FLAG_SCROLL_CHAIN_HOR));
            lv_obj_remove_flag(item.slot, static_cast<lv_obj_flag_t>(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE));
            lv_obj_add_flag(item.button, static_cast<lv_obj_flag_t>(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLL_CHAIN_HOR));
            lv_obj_remove_flag(item.button, static_cast<lv_obj_flag_t>(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_SNAPPABLE));
            for(uint32_t i = 0; i < lv_obj_get_child_count(item.button); ++i){
                auto *child = lv_obj_get_child(item.button, static_cast<int32_t>(i));
                lv_obj_remove_flag(child, static_cast<lv_obj_flag_t>(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_SNAPPABLE));
                lv_obj_add_flag(child, LV_OBJ_FLAG_SCROLL_CHAIN_HOR);
            }
            lv_obj_set_style_transform_pivot_x(item.button, LV_PCT(50), LV_PART_MAIN);
            lv_obj_set_style_transform_pivot_y(item.button, LV_PCT(50), LV_PART_MAIN);
            lv_obj_add_event_cb(item.button, click_cb, LV_EVENT_CLICKED, this);
        }

        // Initial order: GPS, Messages, Contacts, Activity. Messages is centered
        // in the first of the two interior positions, with both neighbors present.
        lv_obj_move_to_index(objects.gps_slot, 0);
        ready_ = true;
        center_on(objects.messages_slot);
        lv_obj_add_event_cb(carousel, scroll_cb, LV_EVENT_SCROLL, this);
        lv_obj_add_event_cb(carousel, scroll_cb, LV_EVENT_SCROLL_END, this);
    }

    void MainScreen::update_scale(){
        auto *carousel = objects.menu_carousel;
        const int32_t center = center_x(carousel);

        Item items[item_count];
        menu_items(items);

        const int32_t pitch = lv_obj_get_width(items[0].slot) + gap;

        if(pitch <= 0) return;

        for(const auto &item : items){
            const int32_t distance = std::abs(center_x(item.slot) - center);
            const int32_t scale = std::max(min_scale, full_scale - (full_scale - neighbor_scale) * distance / pitch);
            if(lv_obj_get_style_transform_scale_x(item.button, LV_PART_MAIN) != scale) lv_obj_set_style_transform_scale_x(item.button, scale, LV_PART_MAIN);
            if(lv_obj_get_style_transform_scale_y(item.button, LV_PART_MAIN) != scale) lv_obj_set_style_transform_scale_y(item.button, scale, LV_PART_MAIN);
        }
    }

    void MainScreen::recycle_edges(){
        auto *carousel = objects.menu_carousel;
        lv_area_t view;
        lv_obj_get_coords(carousel, &view);
        const int32_t center = center_x(carousel);
        // Keep the viewport between the two interior centers. Recycle only a
        // fully offscreen slot; do not move a visible card across the display.
        auto *first = lv_obj_get_child(carousel, 0);
        auto *second = lv_obj_get_child(carousel, 1);
        auto *penultimate = lv_obj_get_child(carousel, item_count - 2);
        auto *last = lv_obj_get_child(carousel, item_count - 1);
        lv_area_t edge;
        if(center_x(second) > center){
            lv_obj_get_coords(last, &edge);
            if(edge.x1 > view.x2) move_and_compensate(carousel, last, 0, second);
        }else if(center_x(penultimate) < center){
            lv_obj_get_coords(first, &edge);
            if(edge.x2 < view.x1) move_and_compensate(carousel, first, item_count - 1, penultimate);
        }
    }

    void MainScreen::center_on(lv_obj_t *slot){
        auto *carousel = objects.menu_carousel;
        adjusting_ = true;
        lv_obj_update_layout(carousel);
        lv_obj_scroll_to_x(carousel, lv_obj_get_scroll_x(carousel) + center_x(slot) - center_x(carousel), LV_ANIM_OFF);
        recycle_edges();
        update_scale();
        adjusting_ = false;
    }

    void MainScreen::settle(){
        if(!ready_) return;
        // Do not allow a deleted native scroll animation to reenter our callback.
        adjusting_ = true;
        lv_obj_stop_scroll_anim(objects.menu_carousel);
        lv_obj_update_layout(objects.menu_carousel);
        center_on(nearest_slot());
    }

    void MainScreen::on_enter(){
        active_ = true; settle();
    }

    void MainScreen::on_wake(){
        active_ = true; settle();
    }

    void MainScreen::on_exit(){
        active_ = false; settle();
    }

    void MainScreen::on_sleep(){
        active_ = false; settle();
    }

    void MainScreen::on_scroll(lv_event_code_t code){
        if(!ready_ || !active_ || adjusting_) return;
        auto *carousel = objects.menu_carousel;
        adjusting_ = true;
        if(code == LV_EVENT_SCROLL){
            // Recycle while the finger owns the scroll. scroll_to_x(OFF) would
            // cancel a native snap animation, so do not recycle during its frames.
            if(dragging(carousel)) recycle_edges();
        }else if(code == LV_EVENT_SCROLL_END){
            // LVGL can emit END at finger release before its snap animation ends.
            lv_point_t end;
            lv_obj_get_scroll_end(carousel, &end);
            if(!dragging(carousel) && end.x == lv_obj_get_scroll_x(carousel) &&
               center_x(nearest_slot()) == center_x(carousel)) recycle_edges();
        }
        update_scale();
        adjusting_ = false;
    }

    void MainScreen::on_click(lv_obj_t *button){
        if(!ready_ || !active_ || adjusting_ || !accepts_input()) return;

        Item items[item_count];
        menu_items(items);

        for(const auto &item : items){
            if(item.button == button){
                if(button == objects.gps_button){
                    navigation::show(SCREEN_ID_GPS);
                }
                else if(button == objects.sleep_button){
                    navigation::show(SCREEN_ID_SLEEP);
                }
                else if(button == objects.messages_button){
                    // Open Messages screen
                }
                else if(button == objects.contacts_button){
                    // Open Contacts screen
                }
                else if(button == objects.activity_button){
                    // Open Activity screen
                }

                return;
            }
        }
    }

    void MainScreen::scroll_cb(lv_event_t *event){
        if(lv_event_get_target(event) != lv_event_get_current_target(event)) return;
        static_cast<MainScreen *>(lv_event_get_user_data(event))->on_scroll(lv_event_get_code(event));
    }

    void MainScreen::click_cb(lv_event_t *event){
        static_cast<MainScreen *>(lv_event_get_user_data(event))->on_click(
            static_cast<lv_obj_t *>(lv_event_get_current_target(event)));
    }
}
