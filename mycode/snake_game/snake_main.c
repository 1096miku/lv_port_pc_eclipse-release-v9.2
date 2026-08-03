/**
 * @file snake_main.c
 * @brief 贪吃蛇游戏主入口 - 单机模式
 *
 * 协调所有模块：game_core + game_render + input_handler
 * 使用LVGL定时器驱动游戏循环。
 */

#include "snake_main.h"
#include "game_core.h"
#include "game_render.h"
#include "input_handler.h"
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

/* ==================== 静态变量 ==================== */
static game_world_t    g_world;          /* 游戏世界 */
static game_renderer_t g_renderer;       /* 渲染器 */
static lv_timer_t     *g_game_timer;     /* 游戏逻辑定时器 */
static lv_timer_t     *g_render_timer;   /* 渲染定时器 */
static lv_timer_t     *g_input_timer;    /* 输入轮询定时器 */
static lv_obj_t       *g_score_label;    /* 分数显示 */
static lv_obj_t       *g_status_label;   /* 状态显示 */
static lv_obj_t       *g_hint_label;     /* 提示文字 */
static bool            g_running = false; /* 运行标志 */
static snake_game_over_cb_t g_game_over_cb = NULL; /* 游戏结束回调 */

/* 多人模式状态 */
static bool               g_multiplayer = false;  /* 是否多人模式 */
static network_client_t  *g_client = NULL;        /* 网络客户端 */
static uint8_t            g_my_player_id = 0;     /* 本玩家ID */
static bool               g_my_dead = false;      /* 本玩家是否已死 (多人) */

/* ==================== 前向声明 ==================== */
static void game_tick_cb(lv_timer_t *timer);
static void render_cb(lv_timer_t *timer);
static void input_cb(lv_timer_t *timer);
static void start_new_game(void);
static void handle_game_over(void);

/* ==================== HUD创建 ==================== */

static void create_hud(lv_obj_t *parent)
{
    /* 分数标签（左上角） */
    g_score_label = lv_label_create(parent);
    lv_label_set_text(g_score_label, "Score: 0");
    lv_obj_set_pos(g_score_label, 10, 5);
    lv_obj_set_style_text_color(g_score_label,
                                lv_color_white(), LV_PART_MAIN);
    lv_obj_set_style_text_font(g_score_label,
                               &lv_font_montserrat_16, LV_PART_MAIN);

    /* 状态标签（顶部居中） */
    g_status_label = lv_label_create(parent);
    lv_label_set_text(g_status_label, "Get Ready...");
    lv_obj_set_pos(g_status_label, 350, 5);
    lv_obj_set_style_text_color(g_status_label,
                                lv_color_hex(0xFFD700), LV_PART_MAIN);
    lv_obj_set_style_text_font(g_status_label,
                               &lv_font_montserrat_16, LV_PART_MAIN);

    /* 提示标签（右上角） */
    g_hint_label = lv_label_create(parent);
    lv_label_set_text(g_hint_label, "WASD/Arrows to move");
    lv_obj_set_pos(g_hint_label, 620, 5);
    lv_obj_set_style_text_color(g_hint_label,
                                lv_color_hex(0x888888), LV_PART_MAIN);
    lv_obj_set_style_text_font(g_hint_label,
                               &lv_font_montserrat_14, LV_PART_MAIN);
}

static void update_hud(void)
{
    char buf[64];
    /* 多人模式下显示自己的蛇的分数 (自己的蛇可能不在槽位0) */
    const snake_t *player = &g_world.snakes[0];
    if (g_multiplayer) {
        player = NULL;
        for (int i = 0; i < MAX_PLAYERS; i++) {
            if (g_world.snakes[i].length > 0 &&
                g_world.snakes[i].player_id == g_my_player_id) {
                player = &g_world.snakes[i];
                break;
            }
        }
        if (!player) {  /* 自己未出生或已移除 */
            lv_label_set_text(g_score_label, "Score: -");
            return;
        }
    }

    snprintf(buf, sizeof(buf), "Score: %u  Length: %u",
             player->score, player->length);
    lv_label_set_text(g_score_label, buf);

    if (g_world.phase == GAME_STATE_WAITING) {
        lv_label_set_text(g_status_label, "Press WASD/Arrow to start");
    } else if (g_world.phase == GAME_STATE_PLAYING) {
        lv_label_set_text(g_status_label, "Playing");
    } else if (g_world.phase == GAME_STATE_COUNTDOWN) {
        snprintf(buf, sizeof(buf), "Starting in %lu...",
                 (unsigned long)g_world.countdown_ticks);
        lv_label_set_text(g_status_label, buf);
    } else if (g_world.phase == GAME_STATE_GAME_OVER) {
        lv_label_set_text(g_status_label, "GAME OVER");
    } else if (g_world.phase == GAME_STATE_PAUSED) {
        lv_label_set_text(g_status_label, "PAUSED");
    } else {
        lv_label_set_text(g_status_label, "Get Ready...");
    }
}

/* ==================== 游戏逻辑 ==================== */

static void start_new_game(void)
{
    /* 初始化游戏世界 */
    game_init(&g_world);

    /* 生成玩家蛇 */
    game_spawn_snake(&g_world, 0);

    /* 生成食物 */
    game_spawn_food(&g_world);

    /* 等待玩家按下方向键才开始 */
    g_world.phase = GAME_STATE_WAITING;
    g_world.countdown_ticks = 3;

    /* 重置输入状态（清除上一次游戏的锁存方向） */
    input_reset_direction();

    /* 强制全量重绘 */
    render_force_full_redraw(&g_renderer);

    lv_label_set_text(g_hint_label, "Press direction key to start...");

    g_running = true;
}

static void handle_game_over(void)
{
    g_running = false;

    /* 多人模式下，本玩家可能是任意ID (★ 固定遍历所有槽位) */
    const snake_t *player = NULL;
    if (g_multiplayer) {
        for (int i = 0; i < MAX_PLAYERS; i++) {
            if (g_world.snakes[i].length > 0 &&
                g_world.snakes[i].player_id == g_my_player_id) {
                player = &g_world.snakes[i];
                break;
            }
        }
        /* 未找到自己的蛇：蛇可能已被服务端移除，用默认值 */
        static snake_t dummy = {0};
        if (!player) player = &dummy;
    } else {
        player = &g_world.snakes[0];
    }

    lv_label_set_text(g_status_label, "GAME OVER");
    lv_label_set_text(g_hint_label, g_multiplayer ? "Back to Lobby" :
                                                  "SPACE: Restart  ESC: Quit");

    /* 通知UI层 */
    if (g_game_over_cb) {
        g_game_over_cb(player->score, player->length);
    }
}

/* ==================== 定时器回调 ==================== */

/* ==================== 多人模式消息处理 ==================== */

/**
 * @brief 处理来自服务端的网络消息
 * @param msg 收到的消息
 */
static void handle_network_message(const net_message_t *msg)
{
    switch (msg->type) {

    /* 全量游戏状态：反序列化到本地世界并渲染 */
    case MSG_GAME_STATE: {
        game_world_t new_world;
        if (net_deserialize_game_state(msg->data, msg->payload_len, &new_world)) {
            g_world = new_world;

            /* 检查游戏结束 (服务端 end_game 广播的最终状态) */
            if (g_world.phase == GAME_STATE_GAME_OVER) {
                g_my_dead = true;  /* 触发结算界面 */
            } else {
                /* 检查自己的蛇是否死亡 (服务端tick内死亡只更新world, 无SNAKE_DEATH消息)
                 * ★ 固定遍历所有槽位: snakes[]按player_id稀疏存放 */
                for (int i = 0; i < MAX_PLAYERS; i++) {
                    if (g_world.snakes[i].length > 0 &&
                        g_world.snakes[i].player_id == g_my_player_id &&
                        !g_world.snakes[i].alive) {
                        g_my_dead = true;
                        break;
                    }
                }
            }

            /* 全量状态到达 → 强制全量重绘 */
            render_force_full_redraw(&g_renderer);

            /* 更新HUD */
            update_hud();
        }
        break;
    }

    /* 本玩家死亡 */
    case MSG_SNAKE_DEATH: {
        const msg_snake_death_t *death = (const msg_snake_death_t *)msg->data;
        if (death && death->player_id == g_my_player_id) {
            g_my_dead = true;
        }
        break;
    }

    /* 游戏结束 */
    case MSG_GAME_START: {
        /* 游戏开始：重置本地状态 */
        g_my_dead = false;
        game_init(&g_world);
        render_force_full_redraw(&g_renderer);
        break;
    }

    default:
        /* 其他消息 (心跳、玩家加入等) 由UI层处理 */
        break;
    }
}

static void game_tick_cb(lv_timer_t *timer)
{
    (void)timer;

    if (!g_running) return;

    /* ★ 多人模式：游戏逻辑由服务端驱动，本地只处理网络消息 */
    if (g_multiplayer && g_client) {
        net_message_t msg;
        while (msg_queue_try_pop(&g_client->recv_queue, &msg)) {
            handle_network_message(&msg);
        }

        /* 检查本玩家是否死亡 */
        if (g_my_dead) {
            handle_game_over();
            return;
        }
        return;
    }

    /* ★ 等待首次按键：蛇不动，等玩家按下方向键 */
    if (g_world.phase == GAME_STATE_WAITING) {
        direction_t dir = input_get_direction();
        if (dir != DIR_NONE) {
            /* 玩家按下方向键 → 设置初始方向并开始倒计时 */
            snake_t *player = &g_world.snakes[0];
            game_set_direction(player, dir);
            /* 立即应用方向（跳过缓冲机制，直接设dir） */
            player->dir = dir;
            player->next_dir = dir;
            g_world.phase = GAME_STATE_COUNTDOWN;
            g_world.countdown_ticks = 3;
            lv_label_set_text(g_hint_label, "WASD/Arrows to move");
        }
        /* 仍然渲染（让玩家看到蛇和食物的初始位置） */
        return;
    }

    /* 倒计时阶段 */
    if (g_world.phase == GAME_STATE_COUNTDOWN) {
        g_world.countdown_ticks--;
        if (g_world.countdown_ticks == 0) {
            g_world.phase = GAME_STATE_PLAYING;
        }
        update_hud();
        return;
    }

    if (g_world.phase != GAME_STATE_PLAYING) return;

    snake_t *player = &g_world.snakes[0];

    /* 读取锁存方向（通过input_poll的边沿触发确保快速点击不丢失） */
    direction_t dir = input_get_direction();
    if (dir != DIR_NONE) {
        game_set_direction(player, dir);
    }

    /* 记录蛇尾位置（移动前） */
    point_t old_tail = player->body[player->tail];

    /* 记录蛇头位置（移动前） */
    point_t old_head = game_get_snake_head(player);

    /* 执行游戏tick */
    game_tick(&g_world);

    /* 标记脏格子 */
    /* 蛇头旧位置 */
    render_mark_dirty(&g_renderer, old_head.x, old_head.y);

    /* 蛇头新位置 */
    point_t new_head = game_get_snake_head(player);
    render_mark_dirty(&g_renderer, new_head.x, new_head.y);

    /* 蛇尾旧位置 */
    render_mark_dirty(&g_renderer, old_tail.x, old_tail.y);

    /* 如果吃到了食物，食物位置变了 */
    render_mark_dirty(&g_renderer, g_world.food.x, g_world.food.y);

    /* 检查游戏结束 */
    if (!player->alive || g_world.phase == GAME_STATE_GAME_OVER) {
        handle_game_over();
        return;  /* 游戏结束，不再执行后续的 update_hud 等操作 */
    }

    update_hud();
}

static void render_cb(lv_timer_t *timer)
{
    (void)timer;

    /* 渲染游戏画面 */
    render_game(&g_renderer, &g_world);
}

static void input_cb(lv_timer_t *timer)
{
    (void)timer;

    /* 轮询输入 */
    input_poll();

    /* 多人模式：方向键 → 发送MSG_DIRECTION到服务端 */
    if (g_multiplayer && g_client && g_running) {
        direction_t dir = input_get_direction();
        if (dir != DIR_NONE && !g_my_dead) {
            msg_direction_t dir_data;
            memset(&dir_data, 0, sizeof(dir_data));
            dir_data.direction = (uint8_t)dir;
            dir_data.player_id = g_my_player_id;

            net_message_t msg;
            net_msg_build(&msg, MSG_DIRECTION, &dir_data, sizeof(dir_data));
            client_send(g_client, &msg);
        }
        /* 多人模式下不处理暂停 (由服务端统一管理) */
        return;
    }

    /* 单人模式：暂停/继续（仅在游戏进行中有效） */
    if (input_was_just_pressed(INPUT_PAUSE)) {
        if (g_world.phase == GAME_STATE_PLAYING) {
            g_world.phase = GAME_STATE_PAUSED;
            lv_label_set_text(g_status_label, "PAUSED");
            update_hud();
        } else if (g_world.phase == GAME_STATE_PAUSED) {
            g_world.phase = GAME_STATE_PLAYING;
            lv_label_set_text(g_status_label, "Playing");
            update_hud();
        }
        /* WAITING/COUNTDOWN/GAME_OVER阶段不响应暂停 */
    }

}

/* ==================== 公开API ==================== */

void snake_game_start(lv_obj_t *parent)
{
    /* 初始化随机数种子 */
    srand((unsigned int)time(NULL));

    /* 初始化输入模块 */
    input_init();

    /* 初始化渲染器 */
    render_config_t cfg;
    render_config_default(&cfg);
    cfg.show_grid_lines = true;  /* 显示网格线更直观 */
    render_init(&g_renderer, parent, &cfg);

    /* Canvas居中放置 */
    int32_t canvas_x = (lv_obj_get_width(parent) - CANVAS_WIDTH) / 2;
    int32_t canvas_y = 35;  /* HUD高度 */
    lv_obj_set_pos(g_renderer.canvas, canvas_x, canvas_y);

    /* 创建HUD */
    create_hud(parent);

    /* 创建定时器 */
    g_game_timer   = lv_timer_create(game_tick_cb, GAME_TICK_MS, NULL);
    g_render_timer = lv_timer_create(render_cb, RENDER_PERIOD_MS, NULL);
    g_input_timer  = lv_timer_create(input_cb, INPUT_POLL_MS, NULL);

    /* 启动新游戏 */
    start_new_game();

    LV_LOG_USER("Snake game started!");
}

void snake_set_game_over_callback(snake_game_over_cb_t cb)
{
    g_game_over_cb = cb;
}

void snake_game_start_multiplayer(lv_obj_t *parent, network_client_t *client,
                                   uint8_t player_id)
{
    /* 设置多人模式状态 */
    g_multiplayer = true;
    g_client      = client;
    g_my_player_id = player_id;
    g_my_dead      = false;

    /* 初始化输入模块 */
    input_init();

    /* 初始化渲染器 */
    render_config_t cfg;
    render_config_default(&cfg);
    cfg.show_grid_lines = true;
    render_init(&g_renderer, parent, &cfg);

    /* Canvas居中放置 */
    int32_t canvas_x = (lv_obj_get_width(parent) - CANVAS_WIDTH) / 2;
    int32_t canvas_y = 35;  /* HUD高度 */
    lv_obj_set_pos(g_renderer.canvas, canvas_x, canvas_y);

    /* 创建HUD */
    create_hud(parent);
    lv_label_set_text(g_hint_label, "Waiting for server...");

    /* 创建定时器 */
    g_game_timer   = lv_timer_create(game_tick_cb, GAME_TICK_MS, NULL);
    g_render_timer = lv_timer_create(render_cb, RENDER_PERIOD_MS, NULL);
    g_input_timer  = lv_timer_create(input_cb, INPUT_POLL_MS, NULL);

    g_running = true;

    LV_LOG_USER("Snake game started (multiplayer, player_id=%u)", player_id);
}

bool snake_is_multiplayer_mode(void)
{
    return g_multiplayer;
}

void snake_game_stop(void)
{
    /* 停止定时器 */
    if (g_game_timer) {
        lv_timer_delete(g_game_timer);
        g_game_timer = NULL;
    }
    if (g_render_timer) {
        lv_timer_delete(g_render_timer);
        g_render_timer = NULL;
    }
    if (g_input_timer) {
        lv_timer_delete(g_input_timer);
        g_input_timer = NULL;
    }

    /* 清理渲染器 */
    render_deinit(&g_renderer);

    /* 清理标签 */
    if (g_score_label)  { lv_obj_delete(g_score_label);  g_score_label  = NULL; }
    if (g_status_label) { lv_obj_delete(g_status_label); g_status_label = NULL; }
    if (g_hint_label)   { lv_obj_delete(g_hint_label);   g_hint_label   = NULL; }

    /* 重置多人模式状态 */
    g_multiplayer = false;
    g_client      = NULL;
    g_my_player_id = 0;
    g_my_dead      = false;

    g_running = false;

    LV_LOG_WARN("Snake game stopped.");
}
