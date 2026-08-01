/**
 * @file snake_main.h
 * @brief 贪吃蛇游戏主入口
 */

#ifndef SNAKE_MAIN_H
#define SNAKE_MAIN_H

#include "lvgl/lvgl.h"
#include "network_client.h"
#include <stdint.h>

/* ==================== 回调类型 ==================== */

/** 游戏结束回调 (score, snake_length) */
typedef void (*snake_game_over_cb_t)(uint32_t score, uint32_t length);

/* ==================== 公开API ==================== */

/**
 * @brief 初始化并启动贪吃蛇游戏 (单人模式)
 * @param parent 父对象（通常为活动屏幕）
 */
void snake_game_start(lv_obj_t *parent);

/**
 * @brief 初始化并启动贪吃蛇游戏 (多人模式)
 *
 * 多人模式下游戏逻辑由服务端权威驱动:
 *   - 本地不再运行 game_tick()
 *   - 从网络线程的 recv_queue 接收 MSG_GAME_STATE 并渲染
 *   - 输入方向通过 send_queue 发送 MSG_DIRECTION 到服务端
 *
 * @param parent    父对象（通常为活动屏幕）
 * @param client    已连接的网络客户端
 * @param player_id 本玩家在服务端的ID (0-3)
 */
void snake_game_start_multiplayer(lv_obj_t *parent, network_client_t *client,
                                   uint8_t player_id);

/**
 * @brief 停止贪吃蛇游戏，清理资源
 */
void snake_game_stop(void);

/**
 * @brief 设置游戏结束回调
 */
void snake_set_game_over_callback(snake_game_over_cb_t cb);

/**
 * @brief 查询当前是否为多人模式
 * @return true=多人模式 (由服务端驱动), false=单人模式
 */
bool snake_is_multiplayer_mode(void);

#endif /* SNAKE_MAIN_H */
