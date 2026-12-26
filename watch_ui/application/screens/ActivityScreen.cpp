#include "ActivityScreen.h"
#include "DailySteps.h"
#include "Navigation.h"
#include "UiHelpers.h"
#include "screens.h"
#include <algorithm>
#include <array>
#include <cstdio>

namespace watch_ui::application {
    namespace {
        constexpr std::array<const char *, 7> weekdays = {"Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"};
        constexpr int32_t plot_scale = 10000;
        constexpr int32_t pad_left = 54, pad_top = 18, pad_right = 8, bar_gap = 14;
        constexpr int32_t weekday_width = 42, axis_width = 48, label_height = 20;
        constexpr uint32_t previous_color = 0x3399ff, today_color = 0x00fd41, label_color = 0xcdd8df;
        std::array<lv_obj_t *, 7> day_labels{};
        std::array<lv_obj_t *, 5> axis_labels{};
        lv_chart_series_t *previous_series = nullptr;
        lv_chart_series_t *today_series = nullptr;
        daily_steps::History rendered{};
        bool have_rendered = false;

        // Round a quarter of the maximum up to a 1/2/5 x power-of-ten tick.
        uint64_t axis_max(const daily_steps::History &snapshot){
            uint32_t highest = 0;
            for(const auto &day : snapshot.days){
                if(day.valid()) highest = std::max(highest, day.steps);
            }
            if(!highest) return 1000;

            const uint64_t target = (static_cast<uint64_t>(highest) + 3) / 4;
            uint64_t unit = 1;
            while(target > 10 * unit) unit *= 10;
            const uint64_t tick = target <= unit ? unit : target <= 2 * unit ? 2 * unit : target <= 5 * unit ? 5 * unit : 10 * unit;
            return 4 * tick;
        }

        void set_axis_text(lv_obj_t *label, uint64_t value){
            uint64_t unit = 1;
            const char *suffix = "";
            if(value >= 1000000000){ unit = 1000000000; suffix = "B"; }
            else if(value >= 1000000){ unit = 1000000; suffix = "M"; }
            else if(value >= 1000){ unit = 1000; suffix = "k"; }

            char text[48];
            if(value % unit == 0) std::snprintf(text, sizeof(text), "%llu%s", static_cast<unsigned long long>(value / unit), suffix);
            else std::snprintf(text, sizeof(text), "%llu.%llu%s", static_cast<unsigned long long>(value / unit), static_cast<unsigned long long>((value % unit) * 10 / unit), suffix);
            ui_helpers::set_text(label, text);
        }

        lv_obj_t *make_label(int32_t width, lv_text_align_t align){
            auto *label = lv_label_create(objects.activity);
            lv_obj_set_size(label, width, label_height);
            lv_obj_set_style_text_font(label, &lv_font_montserrat_16, LV_PART_MAIN);
            lv_obj_set_style_text_align(label, align, LV_PART_MAIN);
            lv_obj_set_style_text_color(label, lv_color_hex(label_color), LV_PART_MAIN);
            lv_obj_set_style_bg_color(label, lv_color_hex(0x000000), LV_PART_MAIN);
            lv_obj_set_style_bg_opa(label, LV_OPA_COVER, LV_PART_MAIN);
            lv_obj_remove_flag(label, LV_OBJ_FLAG_CLICKABLE);
            lv_obj_remove_flag(label, LV_OBJ_FLAG_SCROLLABLE);
            return label;
        }

        void refresh(){
            const auto snapshot = daily_steps::get_history();
            if(have_rendered && snapshot == rendered) return;
            rendered = snapshot;
            have_rendered = true;

            ui_helpers::set_text(objects.activity_steps_value, snapshot.today_steps);
            const uint64_t maximum = axis_max(snapshot);

            for(size_t i = 0; i < axis_labels.size(); ++i) set_axis_text(axis_labels[i], maximum * i / 4);

            auto *chart = objects.activity_steps_chart;
            auto *previous_values = lv_chart_get_series_y_array(chart, previous_series);
            auto *today_values = lv_chart_get_series_y_array(chart, today_series);
            for(size_t i = 0; i < snapshot.days.size(); ++i){
                const auto &day = snapshot.days[i];
                // Normalize only the drawing values: LVGL 9.5 maps using 32-bit multiplication.
                const int32_t scaled = day.valid() ? static_cast<int32_t>(static_cast<uint64_t>(day.steps) * plot_scale / maximum) : 0;
                const int32_t value = scaled > 0 ? scaled : LV_CHART_POINT_NONE;
                const bool today = i == snapshot.today;
                previous_values[i] = today ? LV_CHART_POINT_NONE : value;
                today_values[i] = today ? value : LV_CHART_POINT_NONE;
                ui_helpers::set_text_color(day_labels[i], lv_color_hex(today ? today_color : label_color));
            }
            lv_chart_refresh(chart);
        }
    }

    void ActivityScreen::init(){
        auto *chart = objects.activity_steps_chart;
        lv_obj_remove_flag(objects.activity, LV_OBJ_FLAG_SCROLLABLE);
        lv_chart_set_type(chart, LV_CHART_TYPE_STACKED);
        lv_chart_set_point_count(chart, weekdays.size());
        lv_chart_set_div_line_count(chart, axis_labels.size(), 0);
        lv_chart_set_axis_range(chart, LV_CHART_AXIS_PRIMARY_Y, 0, plot_scale);

        lv_obj_set_style_bg_color(chart, lv_color_hex(0x000000), LV_PART_MAIN);
        lv_obj_set_style_bg_opa(chart, LV_OPA_COVER, LV_PART_MAIN);
        lv_obj_set_style_border_width(chart, 0, LV_PART_MAIN);
        lv_obj_set_style_radius(chart, 0, LV_PART_MAIN);
        lv_obj_set_style_pad_left(chart, pad_left, LV_PART_MAIN);
        lv_obj_set_style_pad_right(chart, pad_right, LV_PART_MAIN);
        lv_obj_set_style_pad_top(chart, pad_top, LV_PART_MAIN);
        lv_obj_set_style_pad_bottom(chart, 0, LV_PART_MAIN);
        lv_obj_set_style_pad_column(chart, bar_gap, LV_PART_MAIN);
        lv_obj_set_style_line_color(chart, lv_color_hex(0x333333), LV_PART_MAIN);
        lv_obj_set_style_line_width(chart, 1, LV_PART_MAIN);
        lv_obj_set_style_radius(chart, 0, LV_PART_ITEMS);
        lv_obj_set_style_border_width(chart, 0, LV_PART_ITEMS);

        // A stacked chart puts both series at the same x position; only one has a value per day.
        previous_series = lv_chart_add_series(chart, lv_color_hex(previous_color), LV_CHART_AXIS_PRIMARY_Y);
        today_series = lv_chart_add_series(chart, lv_color_hex(today_color), LV_CHART_AXIS_PRIMARY_Y);

        for(size_t i = 0; i < weekdays.size(); ++i){
            day_labels[i] = make_label(weekday_width, LV_TEXT_ALIGN_CENTER);
            ui_helpers::set_text(day_labels[i], weekdays[i]);
        }
        for(auto &label : axis_labels) label = make_label(axis_width, LV_TEXT_ALIGN_RIGHT);

        lv_obj_update_layout(chart);
        const int32_t width = lv_obj_get_content_width(chart);
        const int32_t height = lv_obj_get_content_height(chart);
        const int32_t bar_width = (width - 6 * bar_gap) / 7;
        for(int32_t i = 0; i < 7; ++i){
            const int32_t center = (width - bar_width) * i / 6 + bar_width / 2;
            lv_obj_align_to(day_labels[i], chart, LV_ALIGN_TOP_LEFT, center - weekday_width / 2, height + 5);
        }
        for(int32_t i = 0; i < 5; ++i) lv_obj_align_to(axis_labels[i], chart, LV_ALIGN_TOP_LEFT, -pad_left, height - height * i / 4 - label_height / 2);

        refresh();
    }

    void ActivityScreen::on_enter(){
        refresh();
    }

    void ActivityScreen::on_wake(){
        refresh();
    }

    esp_err_t ActivityScreen::on_back(){
        return navigation::show(SCREEN_ID_MAIN);
    }

    void ActivityScreen::on_activity(const input::Activity &){
        if(navigation::visible() == SCREEN_ID_ACTIVITY && navigation::requested() == SCREEN_ID_ACTIVITY) refresh();
    }
}
