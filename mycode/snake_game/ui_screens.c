/**
 * @file ui_screens.c
 * @brief LVGL UI界面管理实现
 *
 * 屏幕流转: Login → Lobby → Game → GameOver → (Lobby | Game)
 *                  Lobby → Ranking → Lobby
 *           Login → Register → Login
 */

#include "ui_screens.h"
#include "snake_main.h"
#include "game_config.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

/* ==================== 静态变量 ==================== */

static lv_obj_t *g_login_screen     = NULL;
static lv_obj_t *g_register_screen  = NULL;
static lv_obj_t *g_lobby_screen     = NULL;
static lv_obj_t *g_game_screen      = NULL;
static lv_obj_t *g_game_over_screen = NULL;
static lv_obj_t *g_ranking_screen   = NULL;

static char g_logged_in_user[32] = "";
static uint32_t g_final_score = 0;
static uint32_t g_final_length = 0;

static ui_login_cb_t   g_login_cb   = NULL;
static ui_game_over_cb_t g_game_over_cb = NULL;

/* Login screen textareas */
static lv_obj_t *g_login_ta_user = NULL;
static lv_obj_t *g_login_ta_pass = NULL;
static lv_obj_t *g_login_error_label = NULL;

/* Register screen textareas */
static lv_obj_t *g_reg_ta_user = NULL;
static lv_obj_t *g_reg_ta_pass = NULL;
static lv_obj_t *g_reg_ta_confirm = NULL;
static lv_obj_t *g_reg_msg_label = NULL;

/* ==================== 工具函数 ==================== */

static void screen_cleanup(lv_obj_t *screen)
{
    if (screen) {
        lv_obj_delete(screen);
    }
}

static void set_active_screen(lv_obj_t *screen)
{
    lv_scr_load(screen);
}

/* ==================== 排行榜屏幕 ==================== */

static void ranking_back_btn_cb(lv_event_t *e)
{
    (void)e;
    screen_cleanup(g_ranking_screen);
    g_ranking_screen = NULL;
    ui_show_lobby(g_logged_in_user);
}

static void ui_create_ranking_screen(void)
{
    g_ranking_screen = lv_obj_create(NULL);
    lv_obj_set_size(g_ranking_screen, 800, 480);
    lv_obj_set_style_bg_color(g_ranking_screen, lv_color_make(0x0A, 0x1E, 0x0A), LV_PART_MAIN);

    /* 标题 */
    lv_obj_t *title = lv_label_create(g_ranking_screen);
    lv_label_set_text(title, "Ranking - Top Scores");
    lv_obj_set_style_text_color(title, lv_color_hex(0xFFD700), LV_PART_MAIN);
    lv_obj_set_style_text_font(title, &lv_font_montserrat_20, LV_PART_MAIN);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 20);

    /* 获取排名数据 */
    ranking_entry_t entries[10];
    int count = file_account_get_ranking(entries, 10);

    /* 表头 */
    lv_obj_t *header = lv_label_create(g_ranking_screen);
    lv_label_set_text(header, "Rank  Username           Highest Score  Total Score  Games");
    lv_obj_set_style_text_color(header, lv_color_hex(0x888888), LV_PART_MAIN);
    lv_obj_set_style_text_font(header, &lv_font_montserrat_14, LV_PART_MAIN);
    lv_obj_align(header, LV_ALIGN_TOP_MID, 0, 55);

    /* 排名列表 */
    char buf[256] = "";
    for (int i = 0; i < count; i++) {
        char line[80];
        snprintf(line, sizeof(line),
                 " %-2d.  %-16s   %-10u    %-10u   %u\n",
                 i + 1,
                 entries[i].username,
                 entries[i].highest_score,
                 entries[i].total_score,
                 entries[i].total_games);
        strncat(buf, line, sizeof(buf) - strlen(buf) - 1);
    }

    if (count == 0) {
        strcat(buf, "\n   No records yet. Play a game!");
    }

    lv_obj_t *list = lv_label_create(g_ranking_screen);
    lv_label_set_text(list, buf);
    lv_obj_set_style_text_color(list, lv_color_white(), LV_PART_MAIN);
    lv_obj_set_style_text_font(list, &lv_font_montserrat_14, LV_PART_MAIN);
    lv_obj_align(list, LV_ALIGN_TOP_MID, 0, 80);

    /* 返回按钮 */
    lv_obj_t *btn = lv_btn_create(g_ranking_screen);
    lv_obj_set_size(btn, 120, 40);
    lv_obj_align(btn, LV_ALIGN_BOTTOM_MID, 0, -30);
    lv_obj_add_event_cb(btn, ranking_back_btn_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *btn_label = lv_label_create(btn);
    lv_label_set_text(btn_label, "Back");
}

/* ==================== 登录屏幕 ==================== */

static void login_do_login(void)
{
    const char *username = lv_textarea_get_text(g_login_ta_user);
    const char *password = lv_textarea_get_text(g_login_ta_pass);

    if (strlen(username) == 0 || strlen(password) == 0) {
        lv_label_set_text(g_login_error_label, "Please enter username and password");
        return;
    }

    if (file_account_login(username, password, NULL)) {
        strncpy(g_logged_in_user, username, sizeof(g_logged_in_user) - 1);
        screen_cleanup(g_login_screen);
        g_login_screen = NULL;
        ui_show_lobby(username);
    } else {
        lv_label_set_text(g_login_error_label, "Login failed! Check username/password");
    }
}

static void login_btn_cb(lv_event_t *e)
{
    (void)e;
    login_do_login();
}

static void login_register_btn_cb(lv_event_t *e)
{
    (void)e;
    screen_cleanup(g_login_screen);
    g_login_screen = NULL;
    ui_show_register();
}

/* 键盘事件：回车键触发登录 */
static void login_ta_event_cb(lv_event_t *e)
{
    uint32_t key = lv_event_get_key(e);
    if (key == LV_KEY_ENTER) {
        login_do_login();
    }
}

static void ui_create_login_screen(void)
{
    g_login_screen = lv_obj_create(NULL);
    lv_obj_set_size(g_login_screen, 800, 480);
    lv_obj_set_style_bg_color(g_login_screen, lv_color_make(0x0A, 0x1E, 0x0A), LV_PART_MAIN);

    /* 标题 */
    lv_obj_t *title = lv_label_create(g_login_screen);
    lv_label_set_text(title, "Snake Online");
    lv_obj_set_style_text_color(title, lv_color_hex(0x00FF00), LV_PART_MAIN);
    lv_obj_set_style_text_font(title, &lv_font_montserrat_28, LV_PART_MAIN);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 40);

    lv_obj_t *subtitle = lv_label_create(g_login_screen);
    lv_label_set_text(subtitle, "Multiplayer Snake Game");
    lv_obj_set_style_text_color(subtitle, lv_color_hex(0x888888), LV_PART_MAIN);
    lv_obj_set_style_text_font(subtitle, &lv_font_montserrat_14, LV_PART_MAIN);
    lv_obj_align(subtitle, LV_ALIGN_TOP_MID, 0, 75);

    /* 用户名标签 */
    lv_obj_t *user_label = lv_label_create(g_login_screen);
    lv_label_set_text(user_label, "Username:");
    lv_obj_set_style_text_color(user_label, lv_color_white(), LV_PART_MAIN);
    lv_obj_set_pos(user_label, 250, 130);

    /* 用户名输入 */
    g_login_ta_user = lv_textarea_create(g_login_screen);
    lv_obj_set_size(g_login_ta_user, 300, 35);
    lv_obj_set_pos(g_login_ta_user, 250, 155);
    lv_textarea_set_max_length(g_login_ta_user, 31);
    lv_textarea_set_one_line(g_login_ta_user, true);
    lv_textarea_set_placeholder_text(g_login_ta_user, "Enter username");
    lv_obj_add_event_cb(g_login_ta_user, login_ta_event_cb, LV_EVENT_KEY, NULL);

    /* 密码标签 */
    lv_obj_t *pass_label = lv_label_create(g_login_screen);
    lv_label_set_text(pass_label, "Password:");
    lv_obj_set_style_text_color(pass_label, lv_color_white(), LV_PART_MAIN);
    lv_obj_set_pos(pass_label, 250, 200);

    /* 密码输入 */
    g_login_ta_pass = lv_textarea_create(g_login_screen);
    lv_obj_set_size(g_login_ta_pass, 300, 35);
    lv_obj_set_pos(g_login_ta_pass, 250, 225);
    lv_textarea_set_max_length(g_login_ta_pass, 31);
    lv_textarea_set_one_line(g_login_ta_pass, true);
    lv_textarea_set_password_mode(g_login_ta_pass, true);
    lv_textarea_set_placeholder_text(g_login_ta_pass, "Enter password");
    lv_obj_add_event_cb(g_login_ta_pass, login_ta_event_cb, LV_EVENT_KEY, NULL);

    /* 错误提示 */
    g_login_error_label = lv_label_create(g_login_screen);
    lv_label_set_text(g_login_error_label, "");
    lv_obj_set_style_text_color(g_login_error_label, lv_color_hex(0xFF4444), LV_PART_MAIN);
    lv_obj_set_pos(g_login_error_label, 250, 270);

    /* 登录按钮 */
    lv_obj_t *btn_login = lv_btn_create(g_login_screen);
    lv_obj_set_size(btn_login, 140, 40);
    lv_obj_set_pos(btn_login, 250, 300);
    lv_obj_add_event_cb(btn_login, login_btn_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *btn_login_label = lv_label_create(btn_login);
    lv_label_set_text(btn_login_label, "Login");

    /* 注册按钮 */
    lv_obj_t *btn_register = lv_btn_create(g_login_screen);
    lv_obj_set_size(btn_register, 140, 40);
    lv_obj_set_pos(btn_register, 410, 300);
    lv_obj_add_event_cb(btn_register, login_register_btn_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *btn_reg_label = lv_label_create(btn_register);
    lv_label_set_text(btn_reg_label, "Register");
}

/* ==================== 注册屏幕 ==================== */

static void register_do_register(void)
{
    const char *username = lv_textarea_get_text(g_reg_ta_user);
    const char *password = lv_textarea_get_text(g_reg_ta_pass);
    const char *confirm  = lv_textarea_get_text(g_reg_ta_confirm);

    if (strlen(username) == 0 || strlen(password) == 0) {
        lv_label_set_text(g_reg_msg_label, "Please fill all fields");
        return;
    }
    if (strlen(username) < 2) {
        lv_label_set_text(g_reg_msg_label, "Username must be at least 2 characters");
        return;
    }
    if (strlen(password) < 3) {
        lv_label_set_text(g_reg_msg_label, "Password must be at least 3 characters");
        return;
    }
    if (strcmp(password, confirm) != 0) {
        lv_label_set_text(g_reg_msg_label, "Passwords do not match!");
        return;
    }
    if (file_account_exists(username)) {
        lv_label_set_text(g_reg_msg_label, "Username already exists!");
        return;
    }

    if (file_account_register(username, password)) {
        lv_label_set_text(g_reg_msg_label, "Registration successful! Go back to login.");
    } else {
        lv_label_set_text(g_reg_msg_label, "Registration failed! Try again.");
    }
}

static void reg_register_btn_cb(lv_event_t *e)
{
    (void)e;
    register_do_register();
}

static void reg_back_btn_cb(lv_event_t *e)
{
    (void)e;
    screen_cleanup(g_register_screen);
    g_register_screen = NULL;
    ui_show_login();
}

static void ui_create_register_screen(void)
{
    g_register_screen = lv_obj_create(NULL);
    lv_obj_set_size(g_register_screen, 800, 480);
    lv_obj_set_style_bg_color(g_register_screen, lv_color_make(0x0A, 0x1E, 0x0A), LV_PART_MAIN);

    /* 标题 */
    lv_obj_t *title = lv_label_create(g_register_screen);
    lv_label_set_text(title, "Create Account");
    lv_obj_set_style_text_color(title, lv_color_hex(0x00FF00), LV_PART_MAIN);
    lv_obj_set_style_text_font(title, &lv_font_montserrat_24, LV_PART_MAIN);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 30);

    /* 用户名 */
    lv_obj_t *user_label = lv_label_create(g_register_screen);
    lv_label_set_text(user_label, "Username:");
    lv_obj_set_style_text_color(user_label, lv_color_white(), LV_PART_MAIN);
    lv_obj_set_pos(user_label, 250, 90);
    g_reg_ta_user = lv_textarea_create(g_register_screen);
    lv_obj_set_size(g_reg_ta_user, 300, 35);
    lv_obj_set_pos(g_reg_ta_user, 250, 110);
    lv_textarea_set_max_length(g_reg_ta_user, 31);
    lv_textarea_set_one_line(g_reg_ta_user, true);
    lv_textarea_set_placeholder_text(g_reg_ta_user, "Enter username");

    /* 密码 */
    lv_obj_t *pass_label = lv_label_create(g_register_screen);
    lv_label_set_text(pass_label, "Password:");
    lv_obj_set_style_text_color(pass_label, lv_color_white(), LV_PART_MAIN);
    lv_obj_set_pos(pass_label, 250, 155);
    g_reg_ta_pass = lv_textarea_create(g_register_screen);
    lv_obj_set_size(g_reg_ta_pass, 300, 35);
    lv_obj_set_pos(g_reg_ta_pass, 250, 175);
    lv_textarea_set_max_length(g_reg_ta_pass, 31);
    lv_textarea_set_one_line(g_reg_ta_pass, true);
    lv_textarea_set_password_mode(g_reg_ta_pass, true);
    lv_textarea_set_placeholder_text(g_reg_ta_pass, "Enter password");

    /* 确认密码 */
    lv_obj_t *confirm_label = lv_label_create(g_register_screen);
    lv_label_set_text(confirm_label, "Confirm Password:");
    lv_obj_set_style_text_color(confirm_label, lv_color_white(), LV_PART_MAIN);
    lv_obj_set_pos(confirm_label, 250, 220);
    g_reg_ta_confirm = lv_textarea_create(g_register_screen);
    lv_obj_set_size(g_reg_ta_confirm, 300, 35);
    lv_obj_set_pos(g_reg_ta_confirm, 250, 240);
    lv_textarea_set_max_length(g_reg_ta_confirm, 31);
    lv_textarea_set_one_line(g_reg_ta_confirm, true);
    lv_textarea_set_password_mode(g_reg_ta_confirm, true);
    lv_textarea_set_placeholder_text(g_reg_ta_confirm, "Re-enter password");

    /* 消息 */
    g_reg_msg_label = lv_label_create(g_register_screen);
    lv_label_set_text(g_reg_msg_label, "");
    lv_obj_set_style_text_color(g_reg_msg_label, lv_color_hex(0xFFD700), LV_PART_MAIN);
    lv_obj_set_pos(g_reg_msg_label, 250, 285);

    /* 注册按钮 */
    lv_obj_t *btn = lv_btn_create(g_register_screen);
    lv_obj_set_size(btn, 140, 40);
    lv_obj_set_pos(btn, 250, 315);
    lv_obj_add_event_cb(btn, reg_register_btn_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *btn_label = lv_label_create(btn);
    lv_label_set_text(btn_label, "Register");

    /* 返回按钮 */
    lv_obj_t *btn_back = lv_btn_create(g_register_screen);
    lv_obj_set_size(btn_back, 140, 40);
    lv_obj_set_pos(btn_back, 410, 315);
    lv_obj_add_event_cb(btn_back, reg_back_btn_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *btn_back_label = lv_label_create(btn_back);
    lv_label_set_text(btn_back_label, "Back to Login");
}

/* ==================== 大厅屏幕 ==================== */

static void lobby_single_player_cb(lv_event_t *e)
{
    (void)e;
    screen_cleanup(g_lobby_screen);
    g_lobby_screen = NULL;
    ui_show_game(g_logged_in_user);
}

static void lobby_ranking_cb(lv_event_t *e)
{
    (void)e;
    screen_cleanup(g_lobby_screen);
    g_lobby_screen = NULL;
    ui_show_ranking();
}

static void lobby_logout_cb(lv_event_t *e)
{
    (void)e;
    screen_cleanup(g_lobby_screen);
    g_lobby_screen = NULL;
    g_logged_in_user[0] = '\0';
    ui_show_login();
}

static void lobby_multiplayer_cb(lv_event_t *e)
{
    /* 多人模式暂未实现 */
    (void)e;
}

static void ui_create_lobby_screen(void)
{
    g_lobby_screen = lv_obj_create(NULL);
    lv_obj_set_size(g_lobby_screen, 800, 480);
    lv_obj_set_style_bg_color(g_lobby_screen, lv_color_make(0x0A, 0x1E, 0x0A), LV_PART_MAIN);

    /* 欢迎标题 */
    char welcome[64];
    snprintf(welcome, sizeof(welcome), "Welcome, %s!", g_logged_in_user);
    lv_obj_t *title = lv_label_create(g_lobby_screen);
    lv_label_set_text(title, welcome);
    lv_obj_set_style_text_color(title, lv_color_hex(0x00FF00), LV_PART_MAIN);
    lv_obj_set_style_text_font(title, &lv_font_montserrat_24, LV_PART_MAIN);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 40);

    lv_obj_t *subtitle = lv_label_create(g_lobby_screen);
    lv_label_set_text(subtitle, "Select Game Mode");
    lv_obj_set_style_text_color(subtitle, lv_color_hex(0x888888), LV_PART_MAIN);
    lv_obj_set_style_text_font(subtitle, &lv_font_montserrat_14, LV_PART_MAIN);
    lv_obj_align(subtitle, LV_ALIGN_TOP_MID, 0, 75);

    /* 单人模式按钮 */
    lv_obj_t *btn_sp = lv_btn_create(g_lobby_screen);
    lv_obj_set_size(btn_sp, 250, 55);
    lv_obj_set_pos(btn_sp, 275, 130);
    lv_obj_add_event_cb(btn_sp, lobby_single_player_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *btn_sp_label = lv_label_create(btn_sp);
    lv_label_set_text(btn_sp_label, "Single Player");

    /* 多人模式按钮 (暂不可用) */
    lv_obj_t *btn_mp = lv_btn_create(g_lobby_screen);
    lv_obj_set_size(btn_mp, 250, 55);
    lv_obj_set_pos(btn_mp, 275, 200);
    lv_obj_set_style_bg_opa(btn_mp, LV_OPA_50, LV_PART_MAIN);
    lv_obj_add_event_cb(btn_mp, lobby_multiplayer_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *btn_mp_label = lv_label_create(btn_mp);
    lv_label_set_text(btn_mp_label, "Multiplayer (Coming Soon)");

    /* 排行榜按钮 */
    lv_obj_t *btn_rank = lv_btn_create(g_lobby_screen);
    lv_obj_set_size(btn_rank, 250, 55);
    lv_obj_set_pos(btn_rank, 275, 270);
    lv_obj_add_event_cb(btn_rank, lobby_ranking_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *btn_rank_label = lv_label_create(btn_rank);
    lv_label_set_text(btn_rank_label, "Ranking");

    /* 退出登录按钮 */
    lv_obj_t *btn_logout = lv_btn_create(g_lobby_screen);
    lv_obj_set_size(btn_logout, 250, 40);
    lv_obj_set_pos(btn_logout, 275, 350);
    lv_obj_set_style_bg_color(btn_logout, lv_color_make(0x66, 0x33, 0x33), LV_PART_MAIN);
    lv_obj_add_event_cb(btn_logout, lobby_logout_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *btn_logout_label = lv_label_create(btn_logout);
    lv_label_set_text(btn_logout_label, "Logout");
}

/* ==================== 游戏结束回调 (来自snake_main) ==================== */

/**
 * @brief 延迟执行游戏清理和界面切换 (避免在timer回调中删除自身)
 */
static void deferred_game_over_cleanup(lv_timer_t *t)
{
    (void)t;
    snake_game_stop();
    screen_cleanup(g_game_screen);
    g_game_screen = NULL;
    ui_show_game_over(g_logged_in_user, g_final_score, g_final_length);

    /* 删除自身 (这不是当前正在执行的timer) */
    lv_timer_delete(t);
}

static void on_game_over(uint32_t score, uint32_t length)
{
    g_final_score = score;
    g_final_length = length;

    /* 保存统计 (文件IO，在当前timer回调中安全) */
    if (g_logged_in_user[0] != '\0') {
        file_account_update_stats(g_logged_in_user, score, false);

        history_record_t rec;
        memset(&rec, 0, sizeof(rec));
        rec.timestamp = (uint32_t)time(NULL);
        rec.player_count = 1;
        strncpy(rec.usernames[0], g_logged_in_user, 31);
        rec.scores[0] = score;
        rec.snake_lengths[0] = length;
        rec.duration_sec = 0;
        file_history_add(&rec);
    }

    /* ★ 延迟到下一帧执行清理和界面切换
     * 因为 on_game_over 是从 game_tick_cb (LVGL timer) 中调用的，
     * 如果在这里直接调用 snake_game_stop() 会删除当前正在执行的timer，
     * 导致 LVGL 内部状态混乱 → 程序卡死。 */
    lv_timer_create(deferred_game_over_cleanup, 1, NULL);
}

/* ==================== 游戏屏幕 ==================== */

static void ui_create_game_screen(void)
{
    g_game_screen = lv_obj_create(NULL);
    lv_obj_set_size(g_game_screen, 800, 480);
    lv_obj_set_style_bg_color(g_game_screen, lv_color_black(), LV_PART_MAIN);

    /* 设置游戏结束回调 */
    snake_set_game_over_callback(on_game_over);

    /* 启动游戏 */
    snake_game_start(g_game_screen);
}

/* ==================== 结算屏幕 ==================== */

static void gameover_restart_cb(lv_event_t *e)
{
    (void)e;
    screen_cleanup(g_game_over_screen);
    g_game_over_screen = NULL;
    ui_show_game(g_logged_in_user);
}

static void gameover_lobby_cb(lv_event_t *e)
{
    (void)e;
    screen_cleanup(g_game_over_screen);
    g_game_over_screen = NULL;
    ui_show_lobby(g_logged_in_user);
}

static void ui_create_game_over_screen(void)
{
    g_game_over_screen = lv_obj_create(NULL);
    lv_obj_set_size(g_game_over_screen, 800, 480);
    lv_obj_set_style_bg_color(g_game_over_screen, lv_color_make(0x0A, 0x0A, 0x1E), LV_PART_MAIN);

    /* 标题 */
    lv_obj_t *title = lv_label_create(g_game_over_screen);
    lv_label_set_text(title, "GAME OVER");
    lv_obj_set_style_text_color(title, lv_color_hex(0xFF4444), LV_PART_MAIN);
    lv_obj_set_style_text_font(title, &lv_font_montserrat_28, LV_PART_MAIN);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 50);

    /* 分数信息 */
    char info[128];
    snprintf(info, sizeof(info),
             "Player: %s\nScore: %u\nSnake Length: %u",
             g_logged_in_user[0] ? g_logged_in_user : "Guest",
             g_final_score, g_final_length);
    lv_obj_t *info_label = lv_label_create(g_game_over_screen);
    lv_label_set_text(info_label, info);
    lv_obj_set_style_text_color(info_label, lv_color_white(), LV_PART_MAIN);
    lv_obj_set_style_text_font(info_label, &lv_font_montserrat_18, LV_PART_MAIN);
    lv_obj_align(info_label, LV_ALIGN_TOP_MID, 0, 120);

    /* 再来一局按钮 */
    lv_obj_t *btn_restart = lv_btn_create(g_game_over_screen);
    lv_obj_set_size(btn_restart, 200, 50);
    lv_obj_set_pos(btn_restart, 200, 280);
    lv_obj_add_event_cb(btn_restart, gameover_restart_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *btn_restart_label = lv_label_create(btn_restart);
    lv_label_set_text(btn_restart_label, "Play Again");

    /* 返回大厅按钮 */
    lv_obj_t *btn_lobby = lv_btn_create(g_game_over_screen);
    lv_obj_set_size(btn_lobby, 200, 50);
    lv_obj_set_pos(btn_lobby, 420, 280);
    lv_obj_add_event_cb(btn_lobby, gameover_lobby_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *btn_lobby_label = lv_label_create(btn_lobby);
    lv_label_set_text(btn_lobby_label, "Back to Lobby");
}

/* ==================== 公开API ==================== */

void ui_init(lv_obj_t *parent)
{
    (void)parent;

    /* 初始化文件 */
    file_accounts_init();
    file_history_init();

    /* 加载配置 */
    app_config_t cfg;
    file_config_load(&cfg);
}

void ui_show_login(void)
{
    if (!g_login_screen) ui_create_login_screen();
    set_active_screen(g_login_screen);
}

void ui_show_register(void)
{
    if (!g_register_screen) ui_create_register_screen();
    set_active_screen(g_register_screen);
}

void ui_show_lobby(const char *username)
{
    if (!g_lobby_screen) ui_create_lobby_screen();
    set_active_screen(g_lobby_screen);
}

void ui_show_game(const char *username)
{
    (void)username;
    if (!g_game_screen) ui_create_game_screen();
    set_active_screen(g_game_screen);
}

void ui_show_game_over(const char *username, uint32_t score, uint32_t length)
{
    (void)username;
    g_final_score = score;
    g_final_length = length;
    if (!g_game_over_screen) ui_create_game_over_screen();
    set_active_screen(g_game_over_screen);
}

void ui_show_ranking(void)
{
    if (!g_ranking_screen) ui_create_ranking_screen();
    set_active_screen(g_ranking_screen);
}

void ui_set_login_callback(ui_login_cb_t cb)
{
    g_login_cb = cb;
}

void ui_set_game_over_callback(ui_game_over_cb_t cb)
{
    g_game_over_cb = cb;
}

const char *ui_get_logged_in_user(void)
{
    return g_logged_in_user;
}
