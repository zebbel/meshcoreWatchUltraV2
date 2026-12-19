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
        constexpr int32_t middle_index = item_count / 2;
        constexpr int32_t drag_slop_px = 8;
        constexpr int32_t snap_threshold_divisor = 4;
        constexpr uint32_t snap_duration_ms = 130;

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

        bool accepts_input(){
            const auto status = display::get_status();
            return status.state == display::State::awake && status.requested_awake && !status.shutdown_held && navigation::visible() == SCREEN_ID_MAIN && navigation::requested() == SCREEN_ID_MAIN && !navigation::is_transitioning();
        }

        bool within_carousel(int32_t x, int32_t y){
            lv_area_t view;
            lv_obj_get_coords(objects.menu_carousel, &view);
            return x >= view.x1 && x <= view.x2 && y >= view.y1 && y <= view.y2;
        }
    }

    void MainScreen::init(){
        auto *carousel = objects.menu_carousel;
        Item items[item_count];
        menu_items(items);
        if(!carousel || lv_obj_get_child_count(carousel) != item_count){
            ESP_LOGE(tag, "Expected five EEZ carousel slots");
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
        // Five equal slots, with the selected card at index 2, cover the
        // viewport throughout a one-slot drag in either direction. The slot
        // moved during normalization must be offscreen.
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

        for(const auto type : {EventType::TouchPressed, EventType::TouchMoved,
                               EventType::TouchReleased, EventType::TouchCancelled}){
            if(subscribe(type) != ESP_OK){
                ESP_LOGE(tag, "Cannot subscribe to carousel touch events");
                return;
            }
        }

        pitch_ = slot_width + gap;
        const int32_t pad = (width - slot_width) / 2;
        lv_obj_set_style_pad_left(carousel, pad, LV_PART_MAIN);
        lv_obj_set_style_pad_right(carousel, pad, LV_PART_MAIN);
        lv_obj_set_style_pad_column(carousel, gap, LV_PART_MAIN);
        // Keep the LVGL scroll offset as our position, but disable its gesture
        // scrolling, momentum and snap. Only this screen controls the offset.
        lv_obj_remove_flag(carousel, static_cast<lv_obj_flag_t>(
            LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_SCROLL_ONE | LV_OBJ_FLAG_SCROLL_MOMENTUM |
            LV_OBJ_FLAG_SCROLL_ELASTIC | LV_OBJ_FLAG_SCROLL_CHAIN_HOR | LV_OBJ_FLAG_SCROLL_CHAIN_VER |
            LV_OBJ_FLAG_SCROLL_ON_FOCUS));
        lv_obj_set_scroll_dir(carousel, LV_DIR_HOR);
        lv_obj_set_scroll_snap_x(carousel, LV_SCROLL_SNAP_NONE);
        lv_obj_set_scroll_snap_y(carousel, LV_SCROLL_SNAP_NONE);
        lv_obj_set_scrollbar_mode(carousel, LV_SCROLLBAR_MODE_OFF);

        for(const auto &item : items){
            lv_obj_remove_flag(item.slot, static_cast<lv_obj_flag_t>(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SNAPPABLE | LV_OBJ_FLAG_SCROLL_ON_FOCUS));
            lv_obj_add_flag(item.button, LV_OBJ_FLAG_CLICKABLE);
            lv_obj_remove_flag(item.button, static_cast<lv_obj_flag_t>(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_SNAPPABLE | LV_OBJ_FLAG_SCROLL_ON_FOCUS));
            for(uint32_t i = 0; i < lv_obj_get_child_count(item.button); ++i){
                auto *child = lv_obj_get_child(item.button, static_cast<int32_t>(i));
                lv_obj_remove_flag(child, static_cast<lv_obj_flag_t>(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_SNAPPABLE | LV_OBJ_FLAG_SCROLL_ON_FOCUS));
            }
            lv_obj_set_style_transform_pivot_x(item.button, LV_PCT(50), LV_PART_MAIN);
            lv_obj_set_style_transform_pivot_y(item.button, LV_PCT(50), LV_PART_MAIN);
            lv_obj_add_event_cb(item.button, click_cb, LV_EVENT_CLICKED, this);
        }

        // Preserve the existing cyclic order (GPS first in the original code)
        // and rotate it so Messages starts in the middle, with two neighbors
        // on either side. The EEZ objects and all their callbacks stay intact.
        lv_obj_move_to_index(objects.gps_slot, 0);
        ready_ = true;
        normalize(objects.messages_slot);
    }

    void MainScreen::update_scale(){
        auto *carousel = objects.menu_carousel;
        const int32_t center = center_x(carousel);

        Item items[item_count];
        menu_items(items);

        if(pitch_ <= 0) return;

        for(const auto &item : items){
            const int32_t distance = std::abs(center_x(item.slot) - center);
            const int32_t scale = std::max(min_scale, full_scale - (full_scale - neighbor_scale) * distance / pitch_);
            if(lv_obj_get_style_transform_scale_x(item.button, LV_PART_MAIN) != scale) lv_obj_set_style_transform_scale_x(item.button, scale, LV_PART_MAIN);
            if(lv_obj_get_style_transform_scale_y(item.button, LV_PART_MAIN) != scale) lv_obj_set_style_transform_scale_y(item.button, scale, LV_PART_MAIN);
        }
    }

    void MainScreen::scroll_to(int32_t x){
        auto *carousel = objects.menu_carousel;
        const int32_t diff = lv_obj_get_scroll_x(carousel) - x;
        if(!diff) return;

        // Snap/drag targets are bounded by our verified five-slot geometry.
        // scroll_by(OFF) moves the children directly without a layout/bounds
        // pass for every pointer report or animation frame.
        lv_obj_scroll_by(carousel, diff, 0, LV_ANIM_OFF);
        update_scale();
    }

    void MainScreen::normalize(lv_obj_t *slot, bool preserve_position){
        auto *carousel = objects.menu_carousel;
        lv_obj_update_layout(carousel);
        const int32_t offset = preserve_position ? center_x(slot) - center_x(carousel) : 0;
        const int32_t index = lv_obj_get_index(slot);

        // Rotation happens only after a snap, or when an animation is taken
        // over by a new press. Never reorder or relayout while dragging.
        if(index < middle_index){
            for(int32_t i = index; i < middle_index; ++i)
                lv_obj_move_to_index(lv_obj_get_child(carousel, item_count - 1), 0);
        }else if(index > middle_index){
            for(int32_t i = index; i > middle_index; --i)
                lv_obj_move_to_index(lv_obj_get_child(carousel, 0), item_count - 1);
        }
        if(index != middle_index) lv_obj_update_layout(carousel);

        // Measure the unchanged anchor after relayout; LVGL may have changed
        // the scroll offset. Correct exactly even if the error is only 1 px.
        center_scroll_ = lv_obj_get_scroll_x(carousel) + center_x(slot) - center_x(carousel);
        const int32_t target = center_scroll_ - offset;
        if(lv_obj_get_scroll_x(carousel) != target) scroll_to(target);
        else update_scale();
    }

    void MainScreen::cancel_snap(){
        if(!snap_target_) return;
        snap_target_ = nullptr;
        lv_anim_delete(this, snap_step);
    }

    void MainScreen::snap_to(lv_obj_t *slot){
        cancel_snap();
        const int32_t from = lv_obj_get_scroll_x(objects.menu_carousel);
        const int32_t to = from + center_x(slot) - center_x(objects.menu_carousel);
        if(from == to){
            normalize(slot);
            return;
        }

        snap_target_ = slot;
        lv_anim_t anim;
        lv_anim_init(&anim);
        lv_anim_set_var(&anim, this);
        lv_anim_set_user_data(&anim, this);
        lv_anim_set_exec_cb(&anim, snap_step);
        lv_anim_set_values(&anim, from, to);
        lv_anim_set_duration(&anim, snap_duration_ms);
        lv_anim_set_path_cb(&anim, lv_anim_path_ease_out);
        lv_anim_set_completed_cb(&anim, snap_completed);
        if(!lv_anim_start(&anim)){
            // Allocation failure must still leave the carousel centered.
            snap_target_ = nullptr;
            normalize(slot);
        }
    }

    void MainScreen::snap_step(void *context, int32_t x){
        auto *self = static_cast<MainScreen *>(context);
        if(self->snap_target_) self->scroll_to(x);
    }

    void MainScreen::snap_completed(lv_anim_t *anim){
        auto *self = static_cast<MainScreen *>(lv_anim_get_user_data(anim));
        auto *slot = self->snap_target_;
        self->snap_target_ = nullptr;
        if(slot) self->normalize(slot);
    }

    void MainScreen::settle(){
        if(!ready_) return;
        tracking_ = captured_ = false;
        axis_ = DragAxis::undecided;
        cancel_snap();
        normalize(nearest_slot());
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

    bool MainScreen::touch_pressed(int32_t x, int32_t y){
        if(!within_carousel(x, y)) return false;
        // A new press can interrupt a snap. Preserve the current on-screen
        // position, rebase to the nearest card and use this new drag origin.
        // Consume this contact even if it is only a tap, so a moving card
        // cannot accidentally open a page.
        const bool interrupted = snap_target_ != nullptr;
        if(interrupted){
            cancel_snap();
            normalize(nearest_slot(), true);
        }
        tracking_ = true;
        captured_ = interrupted;
        axis_ = DragAxis::undecided;
        press_x_ = x;
        press_y_ = y;
        press_scroll_ = lv_obj_get_scroll_x(objects.menu_carousel);
        return captured_;
    }

    bool MainScreen::touch_moved(int32_t x, int32_t y){
        if(!tracking_) return false;
        const int32_t dx = press_x_ - x;
        const int32_t dy = press_y_ - y;
        if(axis_ == DragAxis::undecided &&
           std::max(std::abs(dx), std::abs(dy)) >= drag_slop_px){
            axis_ = std::abs(dx) >= std::abs(dy) ? DragAxis::horizontal : DragAxis::vertical;
            // Capturing a raw touch event cancels the native LVGL pointer
            // without a synthetic click. Ordinary taps remain native clicks.
            captured_ = true;
        }
        if(axis_ == DragAxis::horizontal){
            const int32_t target = std::clamp(press_scroll_ + dx,
                                             center_scroll_ - pitch_, center_scroll_ + pitch_);
            scroll_to(target);
        }
        return captured_;
    }

    bool MainScreen::touch_released(int32_t x, int32_t y){
        if(!tracking_) return false;
        const bool consumed = touch_moved(x, y);
        const int32_t dx = press_x_ - x;
        int32_t index = middle_index;
        if(axis_ == DragAxis::horizontal){
            const int32_t threshold = std::max(drag_slop_px, pitch_ / snap_threshold_divisor);
            if(dx >= threshold) ++index;
            else if(dx <= -threshold) --index;
        }

        tracking_ = captured_ = false;
        axis_ = DragAxis::undecided;
        if(consumed) snap_to(lv_obj_get_child(objects.menu_carousel, index));
        return consumed;
    }

    bool MainScreen::on_event(const UIEvent &event){
        if(!ready_ || !active_) return false;
        if(event.type() == EventType::TouchCancelled){
            if(!tracking_) return false;
            const bool consumed = captured_;
            settle();
            return consumed;
        }
        if(!accepts_input()) return false;
        if(const auto *p = event.get_if<::events::TouchPressed>()) return touch_pressed(p->x, p->y);
        if(const auto *p = event.get_if<::events::TouchMoved>()) return touch_moved(p->x, p->y);
        if(const auto *p = event.get_if<::events::TouchReleased>()) return touch_released(p->x, p->y);
        return false;
    }

    void MainScreen::on_activity(const input::Activity &activity){
        // Source disable/context cancellation can suppress raw touch delivery.
        // The mandatory owner snapshot still reports the contact as no longer
        // held. Recover without adding a timer or polling task.
        if(ready_ && active_ && tracking_ && !activity.pointer_held) settle();
    }

    void MainScreen::on_click(lv_obj_t *button){
        if(!ready_ || !active_ || tracking_ || snap_target_ || !accepts_input()) return;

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

    void MainScreen::click_cb(lv_event_t *event){
        static_cast<MainScreen *>(lv_event_get_user_data(event))->on_click(
            static_cast<lv_obj_t *>(lv_event_get_current_target(event)));
    }
}
