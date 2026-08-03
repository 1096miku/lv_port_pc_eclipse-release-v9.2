/**
 * @file touch_driver.h
 * @brief 6818 触摸驱动 — evdev 触摸屏 + 滑动识别
 *
 * 功能:
 *   1. 读取 /dev/input/eventX 的触摸事件, 喂给 LVGL pointer indev (UI点击)
 *   2. 滑动识别: 手指滑动超过阈值 → 注入方向给 input_handler (控制蛇)
 */

#ifndef TOUCH_DRIVER_H
#define TOUCH_DRIVER_H

#include "lvgl/lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 创建触摸输入设备
 * @param dev_path evdev 设备路径 (如 "/dev/input/event0")
 * @return LVGL indev 句柄, 失败返回 NULL
 */
lv_indev_t *touch_driver_create(const char *dev_path);

/** @brief 销毁触摸设备 (可选调用) */
void touch_driver_destroy(lv_indev_t *indev);

#ifdef __cplusplus
}
#endif

#endif /* TOUCH_DRIVER_H */
