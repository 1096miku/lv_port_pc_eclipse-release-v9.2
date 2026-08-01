/**
 * @file ui_screens.h
 * @brief LVGL UI界面管理模块
 *
 * 管理所有游戏界面: 登录、注册、大厅、游戏、结算、排行榜。
 * 使用LVGL屏幕对象(lv_obj_t *)进行屏幕切换。
 */

#ifndef UI_SCREENS_H
#define UI_SCREENS_H

#include "lvgl/lvgl.h"
#include "file_io.h"
#include <stdbool.h>

/* ==================== 回调类型 ==================== */

/** 登录成功回调 */
typedef void (*ui_login_cb_t)(const char *username);

/** 游戏结束回调 (score, length) */
typedef void (*ui_game_over_cb_t)(uint32_t score, uint32_t length);

/** 无参数简单回调 */
typedef void (*ui_simple_cb_t)(void);

/* ==================== 公开API ==================== */

/**
 * @brief 初始化UI系统 (创建所有屏幕)
 * @param parent 父对象 (通常为 lv_scr_act())
 */
void ui_init(lv_obj_t *parent);

/**
 * @brief 显示登录界面
 */
void ui_show_login(void);

/**
 * @brief 显示注册界面
 */
void ui_show_register(void);

/**
 * @brief 显示大厅界面
 * @param username 已登录的用户名
 */
void ui_show_lobby(const char *username);

/**
 * @brief 启动单人游戏
 * @param username 玩家名
 */
void ui_show_game(const char *username);

/**
 * @brief 显示游戏结算界面
 * @param username 玩家名
 * @param score 最终得分
 * @param length 蛇最终长度
 */
void ui_show_game_over(const char *username, uint32_t score, uint32_t length);

/**
 * @brief 显示排行榜
 */
void ui_show_ranking(void);

/**
 * @brief 显示联机大厅
 *
 * 包含服务端IP输入框 + 连接按钮。连接成功后显示玩家列表和准备按钮。
 *
 * @param username 已登录的用户名
 */
void ui_show_multiplayer_lobby(const char *username);

/**
 * @brief 设置回调
 */
void ui_set_login_callback(ui_login_cb_t cb);
void ui_set_game_over_callback(ui_game_over_cb_t cb);

/**
 * @brief 获取已登录的用户名
 */
const char *ui_get_logged_in_user(void);

#endif /* UI_SCREENS_H */
