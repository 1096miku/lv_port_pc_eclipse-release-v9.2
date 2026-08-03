/**
 * @file main_fb.c
 * @brief 6818 开发板入口 — Linux framebuffer + 触摸滑动控制
 *
 * 显示: LVGL 官方 lv_linux_fbdev 驱动 (写 /dev/fb0)
 * 输入: 自定义 evdev 触摸驱动 (触摸点击 UI + 滑动控制蛇方向)
 * 用法: ./main [触摸设备路径]   (默认 /dev/input/event0)
 *
 * 与 PC 版 main.c 的区别: 仅 HAL 初始化不同, UI 流程完全复用
 *   (ui_init → ui_show_login → 主循环 lv_timer_handler)
 */

#define _DEFAULT_SOURCE /* needed for usleep() */
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>

#include "lvgl/lvgl.h"
#include "lvgl/src/drivers/display/fb/lv_linux_fbdev.h"

#include "snake_game/ui_screens.h"
#include "snake_game/linux_fb/touch_driver.h"

int main(int argc, char **argv)
{
    /* 触摸设备路径 (argv[1] 可指定, 默认 event0) */
    const char *touch_dev = "/dev/input/event0";
    if (argc > 1) {
        touch_dev = argv[1];
    }

    /* 初始化 LVGL */
    lv_init();

    /* ===== 显示: framebuffer ===== */
    lv_display_t *disp = lv_linux_fbdev_create();
    if (!disp) {
        fprintf(stderr, "[MAIN] Failed to create framebuffer display\n");
        return 1;
    }
    lv_linux_fbdev_set_file(disp, "/dev/fb0");
    lv_display_set_default(disp);

    /* ===== 输入: 触摸 (UI点击 + 滑动控制) ===== */
    if (!touch_driver_create(touch_dev)) {
        fprintf(stderr, "[MAIN] Failed to open touch device %s\n", touch_dev);
        /* 触摸失败不退出: 可仅作显示用 */
    }

    /* ===== UI (与 PC 版完全一致) ===== */
    lv_obj_t *scr = lv_screen_active();
    lv_obj_set_style_bg_color(scr, lv_color_black(), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, LV_PART_MAIN);

    ui_init(scr);
    ui_show_login();

    /* ===== 主循环 ===== */
    while (1) {
        lv_timer_handler();
        usleep(10 * 1000);
    }

    lv_deinit();
    return 0;
}
