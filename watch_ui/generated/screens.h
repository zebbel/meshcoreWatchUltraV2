#ifndef EEZ_LVGL_UI_SCREENS_H
#define EEZ_LVGL_UI_SCREENS_H

#include <lvgl.h>

#ifdef __cplusplus
extern "C" {
#endif

// Screens

enum ScreensEnum {
    _SCREEN_ID_FIRST = 1,
    SCREEN_ID_MAIN = 1,
    SCREEN_ID_GPS = 2,
    SCREEN_ID_SLEEP = 3,
    SCREEN_ID_SLEEP_GUARDS = 4,
    SCREEN_ID_ACTIVITY = 5,
    SCREEN_ID_SETTINGS = 6,
    SCREEN_ID_SETTINGS_DISPLAY = 7,
    SCREEN_ID_SETTINGS_INPUT = 8,
    SCREEN_ID_SETTINGS_GPS = 9,
    SCREEN_ID_SETTINGS_USB = 10,
    SCREEN_ID_STATUS_OVERLAY = 11,
    SCREEN_ID_INFO = 12,
    SCREEN_ID_CHARGING = 13,
    SCREEN_ID_PAIRING = 14,
    SCREEN_ID_SHUTDOWN = 15,
    _SCREEN_ID_LAST = 15
};

typedef struct _objects_t {
    lv_obj_t *main;
    lv_obj_t *gps;
    lv_obj_t *sleep;
    lv_obj_t *sleep_guards;
    lv_obj_t *activity;
    lv_obj_t *settings;
    lv_obj_t *settings_display;
    lv_obj_t *settings_input;
    lv_obj_t *settings_gps;
    lv_obj_t *settings_usb;
    lv_obj_t *status_overlay;
    lv_obj_t *info;
    lv_obj_t *charging;
    lv_obj_t *pairing;
    lv_obj_t *shutdown;
    lv_obj_t *main_menu_carousel;
    lv_obj_t *main_activity_slot;
    lv_obj_t *main_activity_button;
    lv_obj_t *main_activity_label;
    lv_obj_t *main_activity_icon;
    lv_obj_t *main_settings_slot;
    lv_obj_t *main_settings_button;
    lv_obj_t *main_settings_label;
    lv_obj_t *main_settings_icon;
    lv_obj_t *main_gps_slot;
    lv_obj_t *main_gps_button;
    lv_obj_t *main_gps_label;
    lv_obj_t *main_gps_icon;
    lv_obj_t *main_sleep_slot;
    lv_obj_t *main_sleep_button;
    lv_obj_t *main_sleep_label;
    lv_obj_t *main_sleep_icon;
    lv_obj_t *main_messages_slot;
    lv_obj_t *main_messages_button;
    lv_obj_t *main_messages_label;
    lv_obj_t *main_messages_icon;
    lv_obj_t *main_contacts_slot;
    lv_obj_t *main_contacts_button;
    lv_obj_t *main_contacts_label;
    lv_obj_t *main_contacts_icon;
    lv_obj_t *gps_visible_label;
    lv_obj_t *gps_visible_value;
    lv_obj_t *gps_received_label;
    lv_obj_t *gps_received_value;
    lv_obj_t *gps_tracked_label;
    lv_obj_t *gps_tracked_value;
    lv_obj_t *gps_used_label;
    lv_obj_t *gps_used_value;
    lv_obj_t *gps_elapsed_label;
    lv_obj_t *gps_elapsed_value;
    lv_obj_t *gps_mode_label;
    lv_obj_t *gps_phase_label;
    lv_obj_t *gps_lead_label;
    lv_obj_t *gps_lead_value;
    lv_obj_t *sleep_enable_switch;
    lv_obj_t *sleep_percentage_value;
    lv_obj_t *sleep_percentage_bar;
    lv_obj_t *sleep_measured_time_label;
    lv_obj_t *sleep_sleep_time_label;
    lv_obj_t *sleep_measured_time_value;
    lv_obj_t *sleep_sleep_time_value;
    lv_obj_t *sleep_outside_sleep_label;
    lv_obj_t *sleep_outside_sleep_value;
    lv_obj_t *sleep_window_label;
    lv_obj_t *sleep_window_value;
    lv_obj_t *sleep_reset_button;
    lv_obj_t *sleep_guard_gps_bar;
    lv_obj_t *sleep_guard_gps_label;
    lv_obj_t *sleep_guard_gps_value;
    lv_obj_t *sleep_guard_sd_bar;
    lv_obj_t *sleep_guard_sd_label;
    lv_obj_t *sleep_guard_sd_value;
    lv_obj_t *sleep_guard_gps_percentage;
    lv_obj_t *sleep_guard_sd_percentage;
    lv_obj_t *activity_header;
    lv_obj_t *activity_steps_value;
    lv_obj_t *activity_steps_value_1;
    lv_obj_t *activity_steps_chart;
    lv_obj_t *settings_main_header;
    lv_obj_t *settings_main_list;
    lv_obj_t *settings_main_display_button;
    lv_obj_t *settings_main_display_icon_bg;
    lv_obj_t *settings_main_display_icon;
    lv_obj_t *settings_main_display_label;
    lv_obj_t *settings_main_display_arrow;
    lv_obj_t *settings_main_input_button;
    lv_obj_t *settings_main_input_icon_bg;
    lv_obj_t *settings_main_input_icon;
    lv_obj_t *settings_main_input_label;
    lv_obj_t *settings_main_input_arrow;
    lv_obj_t *settings_main_gps_button;
    lv_obj_t *settings_main_gps_icon_bg;
    lv_obj_t *settings_main_gps_icon;
    lv_obj_t *settings_main_gps_label;
    lv_obj_t *settings_main_gps_arrow;
    lv_obj_t *settings_main_usb_button;
    lv_obj_t *settings_main_usb_icon_bg;
    lv_obj_t *settings_main_usb_icon;
    lv_obj_t *settings_main_usb_label;
    lv_obj_t *settings_main_usb_arrow;
    lv_obj_t *settings_main_meshcore_button;
    lv_obj_t *settings_main_meshcore_icon_bg;
    lv_obj_t *settings_main_meshcore_icon;
    lv_obj_t *settings_main_meshcore_label;
    lv_obj_t *settings_main_meshcore_arrow;
    lv_obj_t *settings_display_header;
    lv_obj_t *settings_display_list;
    lv_obj_t *settings_display_brightness_panel;
    lv_obj_t *settings_display_brightness_label;
    lv_obj_t *settings_display_brightness_value;
    lv_obj_t *settings_display_brightness_slider;
    lv_obj_t *settings_display_charging_brightness_panel;
    lv_obj_t *settings_display_charging_brightness_label;
    lv_obj_t *settings_display_charging_brightness_value;
    lv_obj_t *settings_display_charging_brightness_slider;
    lv_obj_t *settings_display_info_timeout_panel;
    lv_obj_t *settings_display_info_timeout_label;
    lv_obj_t *settings_display_info_timeout_value;
    lv_obj_t *settings_display_info_timeout_plus;
    lv_obj_t *obj0;
    lv_obj_t *settings_display_info_timeout_minus;
    lv_obj_t *obj1;
    lv_obj_t *settings_display_main_timeout_panel;
    lv_obj_t *settings_display_main_timeout_label;
    lv_obj_t *settings_display_main_timeout_value;
    lv_obj_t *settings_display_main_timeout_plus;
    lv_obj_t *obj2;
    lv_obj_t *settings_display_main_timeout_minus;
    lv_obj_t *obj3;
    lv_obj_t *settings_input_header;
    lv_obj_t *settings_input_list;
    lv_obj_t *settings_input_touch_wake_panel;
    lv_obj_t *settings_input_touch_wake_label;
    lv_obj_t *settings_input_touch_wake_switch;
    lv_obj_t *settings_input_wrist_wake_panel;
    lv_obj_t *settings_input_wrist_wake_label;
    lv_obj_t *settings_input_wrist_wake_switch;
    lv_obj_t *settings_input_double_tap_panel;
    lv_obj_t *settings_input_double_tap_label;
    lv_obj_t *settings_input_double_tap_value;
    lv_obj_t *settings_input_double_tap_minus;
    lv_obj_t *obj4;
    lv_obj_t *settings_input_double_tap_plus;
    lv_obj_t *obj5;
    lv_obj_t *settings_gps_header;
    lv_obj_t *settings_gps_list;
    lv_obj_t *settings_gps_mode_panel;
    lv_obj_t *settings_gps_mode_label;
    lv_obj_t *settings_gps_mode_off;
    lv_obj_t *obj6;
    lv_obj_t *settings_gps_mode_demand;
    lv_obj_t *obj7;
    lv_obj_t *settings_gps_mode_periodic;
    lv_obj_t *obj8;
    lv_obj_t *settings_gps_mode_continuos;
    lv_obj_t *obj9;
    lv_obj_t *settings_gps_interval_panel;
    lv_obj_t *settings_gps_interval_label;
    lv_obj_t *settings_gps_interval_value;
    lv_obj_t *settings_gps_interval_plus;
    lv_obj_t *obj10;
    lv_obj_t *settings_gps_interval_minus;
    lv_obj_t *obj11;
    lv_obj_t *settings_gps_timeout_panel;
    lv_obj_t *settings_gps_timeout_label;
    lv_obj_t *settings_gps_timeout_value;
    lv_obj_t *settings_gps_timeout_plus;
    lv_obj_t *obj12;
    lv_obj_t *settings_gps_timeout_minus;
    lv_obj_t *obj13;
    lv_obj_t *settings_usb_header;
    lv_obj_t *settings_gps_list_1;
    lv_obj_t *settings_usb_auto_panel;
    lv_obj_t *settings_usb_auto_label;
    lv_obj_t *settings_usb_auto_switch;
    lv_obj_t *settings_usb_status_panel;
    lv_obj_t *settings_usb_status_label;
    lv_obj_t *settings_usb_detail_label;
    lv_obj_t *settings_gps_action_panel;
    lv_obj_t *settings_usb_action_button;
    lv_obj_t *settings_usb_action_label;
    lv_obj_t *settings_usb_hint;
    lv_obj_t *status_battery_icon;
    lv_obj_t *status_battery_text;
    lv_obj_t *status_bluetooth_icon;
    lv_obj_t *status_gps_icon;
    lv_obj_t *status_back_button;
    lv_obj_t *info_time_label;
    lv_obj_t *info_steps_const;
    lv_obj_t *info_steps;
    lv_obj_t *charge_percent_label;
    lv_obj_t *charge_prcentage_arc;
    lv_obj_t *pairing_pin_label;
    lv_obj_t *shutdown_confirm;
    lv_obj_t *shutdown_cancel;
    lv_obj_t *shutdown_status;
} objects_t;

extern objects_t objects;

void create_screen_main();
void tick_screen_main();

void create_screen_gps();
void tick_screen_gps();

void create_screen_sleep();
void tick_screen_sleep();

void create_screen_sleep_guards();
void tick_screen_sleep_guards();

void create_screen_activity();
void tick_screen_activity();

void create_screen_settings();
void tick_screen_settings();

void create_screen_settings_display();
void tick_screen_settings_display();

void create_screen_settings_input();
void tick_screen_settings_input();

void create_screen_settings_gps();
void tick_screen_settings_gps();

void create_screen_settings_usb();
void tick_screen_settings_usb();

void create_screen_status_overlay();
void tick_screen_status_overlay();

void create_screen_info();
void tick_screen_info();

void create_screen_charging();
void tick_screen_charging();

void create_screen_pairing();
void tick_screen_pairing();

void create_screen_shutdown();
void tick_screen_shutdown();

void tick_screen_by_id(enum ScreensEnum screenId);
void tick_screen(int screen_index);

void create_screens();

#ifdef __cplusplus
}
#endif

#endif /*EEZ_LVGL_UI_SCREENS_H*/