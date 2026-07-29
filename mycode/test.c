#include "lvgl/lvgl.h"

void obj_test() {
    lv_obj_t* scr = lv_scr_act();

    lv_obj_t* obj = lv_obj_create(scr);

    lv_obj_set_align(obj, LV_ALIGN_CENTER);
}
