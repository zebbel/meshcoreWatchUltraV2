#ifndef EEZ_LVGL_UI_SCREENS_H
#define EEZ_LVGL_UI_SCREENS_H

#include <lvgl.h>

#ifdef __cplusplus
extern "C" {
#endif

// Screens

enum ScreensEnum {
    _SCREEN_ID_FIRST = 1,
    SCREEN_ID_INFO = 1,
    SCREEN_ID_MAIN = 2,
    SCREEN_ID_CHARGING = 3,
    SCREEN_ID_PAIRING = 4,
    SCREEN_ID_SHUTDOWN = 5,
    SCREEN_ID_STATUS_BAR_HOST = 6,
    _SCREEN_ID_LAST = 6
};

typedef struct _objects_t {
    lv_obj_t *info;
    lv_obj_t *main;
    lv_obj_t *charging;
    lv_obj_t *pairing;
    lv_obj_t *shutdown;
    lv_obj_t *status_bar_host;
    lv_obj_t *time_label_1;
    lv_obj_t *charge_percent_label;
    lv_obj_t *charge_prcentage_arc;
    lv_obj_t *obj0;
    lv_obj_t *shutdown_confirm;
    lv_obj_t *shutdown_cancel;
    lv_obj_t *shutdown_status;
    lv_obj_t *status_bar;
    lv_obj_t *status_bar__status_battery_text;
    lv_obj_t *status_bar__status_battery_level;
    lv_obj_t *status_bar__status_charging_icon;
    lv_obj_t *status_bar__status_bluetooth_icon;
    lv_obj_t *status_bar__status_gps_icon;
} objects_t;

extern objects_t objects;

void create_screen_info();
void tick_screen_info();

void create_screen_main();
void tick_screen_main();

void create_screen_charging();
void tick_screen_charging();

void create_screen_pairing();
void tick_screen_pairing();

void create_screen_shutdown();
void tick_screen_shutdown();

void create_screen_status_bar_host();
void tick_screen_status_bar_host();

void create_user_widget_status_bar(lv_obj_t *parent_obj, int startWidgetIndex);
void tick_user_widget_status_bar(int startWidgetIndex);

void tick_screen_by_id(enum ScreensEnum screenId);
void tick_screen(int screen_index);

void create_screens();

#ifdef __cplusplus
}
#endif

#endif /*EEZ_LVGL_UI_SCREENS_H*/