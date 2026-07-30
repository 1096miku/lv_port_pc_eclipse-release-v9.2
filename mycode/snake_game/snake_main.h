/**
 * @file snake_main.h
 * @brief 贪吃蛇游戏主入口
 */

#ifndef SNAKE_MAIN_H
#define SNAKE_MAIN_H

#include "lvgl/lvgl.h"
#include <stdint.h>

/* ==================== 回调类型 ==================== */

/** 游戏结束回调 (score, snake_length) */
typedef void (*snake_game_over_cb_t)(uint32_t score, uint32_t length);

/* ==================== 公开API ==================== */

/**
 * @brief 初始化并启动贪吃蛇游戏
 * @param parent 父对象（通常为活动屏幕）
 */
void snake_game_start(lv_obj_t *parent);

/**
 * @brief 停止贪吃蛇游戏，清理资源
 */
void snake_game_stop(void);

/**
 * @brief 设置游戏结束回调
 */
void snake_set_game_over_callback(snake_game_over_cb_t cb);

#endif /* SNAKE_MAIN_H */
