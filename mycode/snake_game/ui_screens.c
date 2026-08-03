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
#include "network_client.h"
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
static lv_obj_t *g_mp_screen        = NULL;  /* 联机大厅 */

static char g_logged_in_user[32] = "";
static char g_logged_in_pass[32] = "";  /* 本地登录密码 (联机登录使用) */
static bool g_mp_in_game        = false; /* 游戏画面中: mp_poll_cb暂停消费队列 */
static uint32_t g_final_score = 0;
static uint32_t g_final_length = 0;

static ui_login_cb_t   g_login_cb   = NULL;
static ui_game_over_cb_t g_game_over_cb = NULL;

/* 联机状态 */
static network_client_t g_net_client;           /* 全局网络客户端 */
static bool             g_net_initialized = false;
static bool             g_mp_connected = false; /* 是否已连接服务器 */
static uint8_t          g_mp_player_id = 0;     /* 本玩家ID */
static int              g_mp_player_count = 0;  /* 房间玩家数 */
static char             g_mp_players[4][32];    /* 房间玩家名 */
static lv_obj_t        *g_mp_status_label = NULL;
static lv_obj_t        *g_mp_players_label = NULL;
static lv_obj_t        *g_mp_ready_btn = NULL;
static lv_obj_t        *g_mp_ta_ip = NULL;

/* 联机大厅界面元素 */
static lv_obj_t *g_mp_connect_btn = NULL;
static lv_obj_t *g_mp_back_btn  = NULL;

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
    /* ★ 触摸屏平台: 关闭屏幕滚动, 防止上下滑动同时滚动整个窗口
     * (滑动仅用于控制蛇方向; 默认 lv_obj 可滚动, 触摸拖动会触发滚动) */
    lv_obj_remove_flag(screen, LV_OBJ_FLAG_SCROLLABLE);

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

/* ==================== 软键盘 (6818触摸屏, 无实体键盘) ==================== */

#if !LV_USE_SDL
static lv_obj_t *g_soft_kb = NULL;

/** 隐藏软键盘 */
static void soft_kb_hide(void)
{
    if (g_soft_kb) lv_obj_add_flag(g_soft_kb, LV_OBJ_FLAG_HIDDEN);
}

/** 显示软键盘并绑定目标textarea */
static void soft_kb_show(lv_obj_t *ta)
{
    if (!g_soft_kb) return;
    lv_keyboard_set_textarea(g_soft_kb, ta);
    lv_obj_remove_flag(g_soft_kb, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(g_soft_kb);
}

/** textarea 点击 → 弹出软键盘 */
static void soft_kb_ta_clicked_cb(lv_event_t *e)
{
    soft_kb_show(lv_event_get_target(e));
}

/** 键盘回车(READY)/关闭(CANCEL) → 隐藏 */
static void soft_kb_event_cb(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_READY || code == LV_EVENT_CANCEL) {
        soft_kb_hide();
    }
}

/** 创建软键盘 (顶层图层, 跨屏幕可用; ui_init 调用一次) */
static void soft_kb_create(void)
{
    g_soft_kb = lv_keyboard_create(lv_layer_top());
    lv_obj_set_size(g_soft_kb, 800, 200);
    lv_obj_align(g_soft_kb, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_add_flag(g_soft_kb, LV_OBJ_FLAG_HIDDEN);  /* 默认隐藏 */
    lv_obj_add_event_cb(g_soft_kb, soft_kb_event_cb, LV_EVENT_READY, NULL);
    lv_obj_add_event_cb(g_soft_kb, soft_kb_event_cb, LV_EVENT_CANCEL, NULL);
}
#endif /* !LV_USE_SDL */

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
        strncpy(g_logged_in_pass, password, sizeof(g_logged_in_pass) - 1);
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
#if !LV_USE_SDL
    lv_obj_add_event_cb(g_login_ta_user, soft_kb_ta_clicked_cb, LV_EVENT_CLICKED, NULL);
#endif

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
#if !LV_USE_SDL
    lv_obj_add_event_cb(g_login_ta_pass, soft_kb_ta_clicked_cb, LV_EVENT_CLICKED, NULL);
#endif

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
#if !LV_USE_SDL
    lv_obj_add_event_cb(g_reg_ta_user, soft_kb_ta_clicked_cb, LV_EVENT_CLICKED, NULL);
#endif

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
#if !LV_USE_SDL
    lv_obj_add_event_cb(g_reg_ta_pass, soft_kb_ta_clicked_cb, LV_EVENT_CLICKED, NULL);
#endif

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
#if !LV_USE_SDL
    lv_obj_add_event_cb(g_reg_ta_confirm, soft_kb_ta_clicked_cb, LV_EVENT_CLICKED, NULL);
#endif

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
    (void)e;
    screen_cleanup(g_lobby_screen);
    g_lobby_screen = NULL;
    ui_show_multiplayer_lobby(g_logged_in_user);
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

    /* 多人模式按钮 */
    lv_obj_t *btn_mp = lv_btn_create(g_lobby_screen);
    lv_obj_set_size(btn_mp, 250, 55);
    lv_obj_set_pos(btn_mp, 275, 200);
    lv_obj_add_event_cb(btn_mp, lobby_multiplayer_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *btn_mp_label = lv_label_create(btn_mp);
    lv_label_set_text(btn_mp_label, "Multiplayer");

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
    if (g_mp_in_game) {
        /* 多人模式: 回到联机大厅重新加入对战 */
        ui_show_multiplayer_lobby(g_logged_in_user);
    } else {
        ui_show_game(g_logged_in_user);
    }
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

#if !LV_USE_SDL
    /* 6818触摸屏: 创建软键盘 (顶层图层, 跨屏幕) */
    soft_kb_create();
#endif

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

/* ==================== 联机大厅 ==================== */

static void mp_back_cb(lv_event_t *e);
static void mp_connect_cb(lv_event_t *e);
static void mp_ready_cb(lv_event_t *e);
static void mp_poll_cb(lv_timer_t *t);
static void mp_process_network_message(const net_message_t *msg);
static void mp_update_ui(void);
static void mp_start_game_deferred(lv_timer_t *t);

/**
 * @brief 发送注册请求 (幂等: 账号已存在时服务端返回失败, 仍继续登录)
 */
static void mp_send_register(void)
{
    msg_register_req_t req;
    memset(&req, 0, sizeof(req));
    strncpy(req.username, g_logged_in_user, 31);
    strncpy(req.password, g_logged_in_pass, 31);

    net_message_t msg;
    net_msg_build(&msg, MSG_REGISTER_REQ, &req, sizeof(req));
    client_send(&g_net_client, &msg);
}

/**
 * @brief 发送登录请求
 */
static void mp_send_login(void)
{
    msg_login_req_t req;
    memset(&req, 0, sizeof(req));
    strncpy(req.username, g_logged_in_user, 31);
    /* 发送真实密码 (本地登录时已保存) */
    strncpy(req.password, g_logged_in_pass, 31);

    net_message_t msg;
    net_msg_build(&msg, MSG_LOGIN_REQ, &req, sizeof(req));
    client_send(&g_net_client, &msg);
}

/**
 * @brief 发送加入房间请求
 */
static void mp_send_join(void)
{
    msg_join_req_t req;
    memset(&req, 0, sizeof(req));
    strncpy(req.username, g_logged_in_user, 31);

    net_message_t msg;
    net_msg_build(&msg, MSG_JOIN_REQ, &req, sizeof(req));
    client_send(&g_net_client, &msg);
}

/**
 * @brief 发送准备就绪
 */
static void mp_send_ready(void)
{
    msg_ready_t req;
    req.ready = 1;

    net_message_t msg;
    net_msg_build(&msg, MSG_READY, &req, sizeof(req));
    client_send(&g_net_client, &msg);
}

/**
 * @brief 处理网络消息 (主线程轮询)
 */
static void mp_process_network_message(const net_message_t *msg)
{
    switch (msg->type) {

    /* 注册响应: 无论成功/已存在都继续登录 */
    case MSG_REGISTER_RESP: {
        mp_send_login();
        break;
    }

    /* 登录响应 */
    case MSG_LOGIN_RESP: {
        const msg_login_resp_t *resp = (const msg_login_resp_t *)msg->data;
        if (resp->success) {
            g_mp_connected = true;
            g_mp_player_id = resp->player_id;
            lv_label_set_text(g_mp_status_label,
                              "Connected! Joining game...");
            /* 登录成功后自动加入房间 */
            mp_send_join();
        } else {
            lv_label_set_text(g_mp_status_label,
                              "Server login failed!");
        }
        break;
    }

    /* 加入响应 */
    case MSG_JOIN_RESP: {
        const msg_join_resp_t *resp = (const msg_join_resp_t *)msg->data;
        if (resp->success) {
            g_mp_player_id = resp->assigned_id;
            g_mp_player_count = resp->player_count;

            /* 同步玩家列表 */
            for (int i = 0; i < 4 && i < resp->player_count; i++) {
                if (resp->usernames[i][0] != '\0') {
                    snprintf(g_mp_players[i], 32, "%s", resp->usernames[i]);
                } else {
                    g_mp_players[i][0] = '\0';
                }
            }

            lv_label_set_text(g_mp_status_label,
                              "In room! Click Ready to start");
            mp_update_ui();
        } else {
            lv_label_set_text(g_mp_status_label, "Join failed!");
        }
        break;
    }

    /* 其他玩家加入 */
    case MSG_PLAYER_JOINED: {
        const msg_player_joined_t *join = (const msg_player_joined_t *)msg->data;
        if (join->player_id < 4) {
            snprintf(g_mp_players[join->player_id], 32, "%s", join->username);
            g_mp_player_count++;
            mp_update_ui();
        }
        break;
    }

    /* 其他玩家离开 */
    case MSG_PLAYER_LEFT: {
        const msg_player_left_t *left = (const msg_player_left_t *)msg->data;
        if (left->player_id < 4) {
            g_mp_players[left->player_id][0] = '\0';
            g_mp_player_count--;
            mp_update_ui();
        }
        break;
    }

    /* 游戏开始 → 进入游戏界面 */
    case MSG_GAME_START: {
        const msg_game_start_t *start = (const msg_game_start_t *)msg->data;
        (void)start;

        /* 延迟到下一帧清理屏幕 (避免在timer回调中删除自身) */
        lv_timer_create((lv_timer_cb_t)mp_start_game_deferred, 1, NULL);
        break;
    }

    default:
        break;
    }
}

/**
 * @brief 延迟开始游戏 (避免在timer回调中切换屏幕)
 */
static void mp_start_game_deferred(lv_timer_t *t)
{
    (void)t;
    g_mp_in_game = true;  /* 进入游戏画面, 暂停大厅轮询 */
    screen_cleanup(g_mp_screen);
    g_mp_screen = NULL;

    /* 切换到游戏界面 (多人模式) */
    g_game_screen = lv_obj_create(NULL);
    lv_obj_set_size(g_game_screen, 800, 480);
    lv_obj_set_style_bg_color(g_game_screen, lv_color_black(), LV_PART_MAIN);

    snake_set_game_over_callback(on_game_over);
    snake_game_start_multiplayer(g_game_screen, &g_net_client, g_mp_player_id);
    set_active_screen(g_game_screen);

    lv_timer_delete(t);
}

/**
 * @brief 更新联机大厅UI (玩家列表、状态)
 */
static void mp_update_ui(void)
{
    if (!g_mp_players_label) return;

    char buf[256] = "";
    snprintf(buf, sizeof(buf), "Players (%d):\n", g_mp_player_count);
    for (int i = 0; i < 4; i++) {
        if (g_mp_players[i][0] != '\0') {
            char line[64];
            snprintf(line, sizeof(line), "  %s%s\n",
                     g_mp_players[i],
                     (i == g_mp_player_id) ? " (You)" : "");
            strncat(buf, line, sizeof(buf) - strlen(buf) - 1);
        }
    }
    lv_label_set_text(g_mp_players_label, buf);
}

/**
 * @brief 轮询网络消息 (LVGL定时器，每50ms)
 */
static void mp_poll_cb(lv_timer_t *t)
{
    (void)t;

    if (!g_net_initialized) return;

    /* 游戏画面中: 消息队列由 snake_main 消费 (GAME_STATE等), 这里暂停 */
    if (g_mp_in_game) return;

    /* 检查连接状态变化 */
    client_state_t state = client_get_state(&g_net_client);
    if (state == CLIENT_CONNECTED && !g_mp_connected) {
        /* 连接已建立 → 先注册(幂等)再登录, 保证本地注册的账号也能联机 */
        lv_label_set_text(g_mp_status_label, "Connected! Logging in...");
        mp_send_register();
        g_mp_connected = true;  /* 防止重复发送 */
    } else if (state == CLIENT_DISCONNECTED && g_mp_connected) {
        /* 断线 */
        g_mp_connected = false;
        lv_label_set_text(g_mp_status_label, "Disconnected from server");
    }

    /* 处理接收队列中的消息 */
    net_message_t msg;
    while (msg_queue_try_pop(&g_net_client.recv_queue, &msg)) {
        mp_process_network_message(&msg);
    }
}

/**
 * @brief 连接服务器按钮
 */
static void mp_connect_cb(lv_event_t *e)
{
    (void)e;

    const char *ip = lv_textarea_get_text(g_mp_ta_ip);
    if (strlen(ip) == 0) {
        lv_label_set_text(g_mp_status_label, "Please enter server IP");
        return;
    }

    /* 已有连接时 (登录失败/断线后重连), 先彻底断开旧连接 */
    if (client_is_connected(&g_net_client)) {
        client_disconnect(&g_net_client);
        g_mp_connected = false;
    }

    /* 读取配置获取端口 */
    app_config_t cfg;
    file_config_load(&cfg);
    uint16_t port = cfg.server_port > 0 ? cfg.server_port : NET_PORT;

    lv_label_set_text(g_mp_status_label, "Connecting...");

    if (!client_connect(&g_net_client, ip, port)) {
        lv_label_set_text(g_mp_status_label, "Connection failed!");
        return;
    }
}

/**
 * @brief 准备按钮
 */
static void mp_ready_cb(lv_event_t *e)
{
    (void)e;
    if (!g_mp_connected) {
        lv_label_set_text(g_mp_status_label, "Not connected yet!");
        return;
    }
    mp_send_ready();
    lv_label_set_text(g_mp_status_label, "Ready! Waiting for others...");
}

/**
 * @brief 返回大厅
 */
static void mp_back_cb(lv_event_t *e)
{
    (void)e;

    /* 断开连接 */
    if (g_net_initialized) {
        client_disconnect(&g_net_client);
        g_net_initialized = false;
    }

    screen_cleanup(g_mp_screen);
    g_mp_screen = NULL;
    ui_show_lobby(g_logged_in_user);
}

/**
 * @brief 创建联机大厅屏幕
 */
static void ui_create_mp_screen(void)
{
    g_mp_screen = lv_obj_create(NULL);
    lv_obj_set_size(g_mp_screen, 800, 480);
    lv_obj_set_style_bg_color(g_mp_screen, lv_color_make(0x0A, 0x1E, 0x0A), LV_PART_MAIN);

    /* 标题 */
    lv_obj_t *title = lv_label_create(g_mp_screen);
    lv_label_set_text(title, "Multiplayer Lobby");
    lv_obj_set_style_text_color(title, lv_color_hex(0x00FF00), LV_PART_MAIN);
    lv_obj_set_style_text_font(title, &lv_font_montserrat_20, LV_PART_MAIN);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 20);

    /* 服务端IP输入 */
    lv_obj_t *ip_label = lv_label_create(g_mp_screen);
    lv_label_set_text(ip_label, "Server IP:");
    lv_obj_set_style_text_color(ip_label, lv_color_white(), LV_PART_MAIN);
    lv_obj_set_pos(ip_label, 150, 70);

    g_mp_ta_ip = lv_textarea_create(g_mp_screen);
    lv_obj_set_size(g_mp_ta_ip, 200, 30);
    lv_obj_set_pos(g_mp_ta_ip, 250, 65);
    lv_textarea_set_one_line(g_mp_ta_ip, true);
    lv_textarea_set_max_length(g_mp_ta_ip, 31);
    lv_textarea_set_placeholder_text(g_mp_ta_ip, "127.0.0.1");
    /* 默认填入配置的IP */
    app_config_t cfg;
    file_config_load(&cfg);
    if (cfg.server_ip[0] != '\0') {
        lv_textarea_set_text(g_mp_ta_ip, cfg.server_ip);
    }
#if !LV_USE_SDL
    lv_obj_add_event_cb(g_mp_ta_ip, soft_kb_ta_clicked_cb, LV_EVENT_CLICKED, NULL);
#endif

    /* 连接按钮 */
    g_mp_connect_btn = lv_btn_create(g_mp_screen);
    lv_obj_set_size(g_mp_connect_btn, 100, 35);
    lv_obj_set_pos(g_mp_connect_btn, 460, 65);
    lv_obj_add_event_cb(g_mp_connect_btn, mp_connect_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *btn_connect_label = lv_label_create(g_mp_connect_btn);
    lv_label_set_text(btn_connect_label, "Connect");

    /* 状态标签 */
    g_mp_status_label = lv_label_create(g_mp_screen);
    lv_label_set_text(g_mp_status_label, "Enter server IP to connect");
    lv_obj_set_style_text_color(g_mp_status_label, lv_color_hex(0xFFD700), LV_PART_MAIN);
    lv_obj_set_pos(g_mp_status_label, 150, 115);

    /* 玩家列表 */
    g_mp_players_label = lv_label_create(g_mp_screen);
    lv_label_set_text(g_mp_players_label, "Players:\n");
    lv_obj_set_style_text_color(g_mp_players_label, lv_color_white(), LV_PART_MAIN);
    lv_obj_set_style_text_font(g_mp_players_label, &lv_font_montserrat_14, LV_PART_MAIN);
    lv_obj_set_pos(g_mp_players_label, 150, 150);

    /* 准备按钮 */
    g_mp_ready_btn = lv_btn_create(g_mp_screen);
    lv_obj_set_size(g_mp_ready_btn, 200, 45);
    lv_obj_set_pos(g_mp_ready_btn, 300, 300);
    lv_obj_add_event_cb(g_mp_ready_btn, mp_ready_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *btn_ready_label = lv_label_create(g_mp_ready_btn);
    lv_label_set_text(btn_ready_label, "Ready!");

    /* 返回按钮 */
    g_mp_back_btn = lv_btn_create(g_mp_screen);
    lv_obj_set_size(g_mp_back_btn, 100, 35);
    lv_obj_set_pos(g_mp_back_btn, 150, 380);
    lv_obj_add_event_cb(g_mp_back_btn, mp_back_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *btn_back_label = lv_label_create(g_mp_back_btn);
    lv_label_set_text(btn_back_label, "Back");

    /* 创建轮询定时器 */
    lv_timer_create(mp_poll_cb, 50, NULL);

    /* 初始化客户端 (如果还没初始化) */
    if (!g_net_initialized) {
        client_init(&g_net_client);
        g_net_initialized = true;
    }

    /* 重置连接状态 */
    g_mp_connected = false;
    g_mp_player_id = 0;
    g_mp_player_count = 0;
    memset(g_mp_players, 0, sizeof(g_mp_players));
}

void ui_show_multiplayer_lobby(const char *username)
{
    (void)username;
    if (!g_mp_screen) ui_create_mp_screen();
    g_mp_in_game = false;  /* 回到大厅, 恢复轮询消费队列 */
    set_active_screen(g_mp_screen);
}

void ui_show_lobby(const char *username)
{
    (void)username;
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
