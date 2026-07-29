/**
 * @file input_handler.h
 * @brief 输入处理模块 - WASD + 箭头键双控制
 *
 * 使用SDL_GetKeyboardState()直接读取键盘状态，不依赖LVGL的indev。
 * 支持WASD和方向键作为方向控制，两个按键组可同时使用。
 */

#ifndef INPUT_HANDLER_H
#define INPUT_HANDLER_H

#include "game_config.h"
#include <stdbool.h>

/* ==================== API ==================== */

/**
 * @brief 初始化输入模块（需要在SDL初始化之后调用）
 */
void input_init(void);

/**
 * @brief 轮询键盘状态（每帧调用一次）
 *        更新内部按键状态，检测按键按下/释放
 */
void input_poll(void);

/**
 * @brief 检查某个动作是否正在被按下（持续触发）
 * @param action 动作类型
 * @return true 如果按键正在被按住
 */
bool input_is_pressed(input_action_t action);

/**
 * @brief 检查某个动作是否刚被按下（边沿触发，只触发一次）
 *        适用于需要单次响应的操作（如暂停）
 * @param action 动作类型
 * @return true 如果按键在上一帧未按下但当前帧被按下
 */
bool input_was_just_pressed(input_action_t action);

/**
 * @brief 将输入动作转换为游戏方向
 * @return 方向值，如果没有方向输入则返回DIR_NONE
 */
direction_t input_get_direction(void);

#endif /* INPUT_HANDLER_H */
