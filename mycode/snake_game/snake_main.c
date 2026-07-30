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

/* Access SDL for SPACE key detection in game over */
#if LV_USE_SDL
#include "lvgl/src/drivers/sdl/lv_sdl_private.h"
#endif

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
    const snake_t *player = &g_world.snakes[0];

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

    char buf[64];
    const snake_t *player = &g_world.snakes[0];
    snprintf(buf, sizeof(buf),
             "GAME OVER! Score: %u  Press SPACE to restart",
             player->score);
    lv_label_set_text(g_status_label, "GAME OVER");
    lv_label_set_text(g_hint_label, "SPACE: Restart  ESC: Quit");
}

/* ==================== 定时器回调 ==================== */

static void game_tick_cb(lv_timer_t *timer)
{
    (void)timer;

    if (!g_running) return;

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
    point_t old_tail;
    if (player->tail < player->head) {
        old_tail = player->body[player->tail];
    } else {
        /* 环形缓冲区，tail在head之后（较少情况，蛇较短时不会出现） */
        uint16_t last_idx = (player->head == 0) ?
                            (SNAKE_MAX_LENGTH - 1) : (player->head - 1);
        old_tail = player->body[player->tail];
    }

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

    /* 暂停/继续（仅在游戏进行中有效） */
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

    /* 游戏结束后按空格重新开始 */
    if (g_world.phase == GAME_STATE_GAME_OVER) {
        const uint8_t *kb = SDL_GetKeyboardState(NULL);
        if (kb[SDL_SCANCODE_SPACE]) {
            start_new_game();
        }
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

    g_running = false;

    LV_LOG_WARN("Snake game stopped.");
}
