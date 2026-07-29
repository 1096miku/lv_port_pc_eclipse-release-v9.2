/**
 * @file snake_main.h
 * @brief 贪吃蛇游戏主入口
 */

#ifndef SNAKE_MAIN_H
#define SNAKE_MAIN_H

#include "lvgl/lvgl.h"

/**
 * @brief 初始化并启动贪吃蛇游戏
 *
 * 创建游戏界面（Canvas + HUD），注册LVGL定时器处理游戏逻辑。
 * 调用此函数后，游戏在LVGL主循环中自动运行。
 *
 * @param parent 父对象（通常为活动屏幕）
 */
void snake_game_start(lv_obj_t *parent);

/**
 * @brief 停止贪吃蛇游戏，清理资源
 */
void snake_game_stop(void);

#endif /* SNAKE_MAIN_H */
