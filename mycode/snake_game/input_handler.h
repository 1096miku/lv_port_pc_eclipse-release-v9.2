/**
 * @file input_handler.h
 * @brief 输入处理模块 - WASD + 箭头键双控制
 *
 * 使用SDL_GetKeyboardState()直接读取键盘状态，不依赖LVGL的indev。
 * 采用锁存方向机制：input_poll()每16ms检测边沿触发并锁存，
 * game_tick每150ms读取锁存方向——保证快速点击不丢失。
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
 * @brief 轮询键盘状态（建议每16ms调用一次）
 *        更新内部按键状态，检测边沿触发并锁存方向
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
 * @param action 动作类型
 * @return true 如果按键在上一帧未按下但当前帧被按下
 */
bool input_was_just_pressed(input_action_t action);

/**
 * @brief 获取锁存的方向（保持最后一次按键方向直到被reset）
 *        解决了长按检测延迟和快速点击丢失的问题
 * @return 方向值，如果没有方向输入则返回DIR_NONE
 */
direction_t input_get_direction(void);

/**
 * @brief 是否曾经按过任何方向键
 *        用于判断游戏是否应该开始（等待首次按键）
 */
bool input_has_ever_pressed(void);

/**
 * @brief 重置锁存方向（游戏tick处理完后调用）
 */
void input_reset_direction(void);

/**
 * @brief 软件注入方向（触摸滑动识别 / 模拟按键）
 *        与键盘锁存语义一致：直接置锁存方向，被游戏tick消费。
 *        6818 触摸屏平台通过此接口控制蛇的方向。
 * @param dir 要注入的方向 (DIR_UP/DOWN/LEFT/RIGHT)
 */
void input_set_direction(direction_t dir);

#endif /* INPUT_HANDLER_H */
