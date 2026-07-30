/**
 * @file game_config.h
 * @brief 贪吃蛇游戏全局配置常量
 */

#ifndef GAME_CONFIG_H
#define GAME_CONFIG_H

#include <stdint.h>
#include <stdbool.h>

/* ==================== 游戏网格配置 ==================== */
#define GRID_WIDTH         40      /* 网格宽度（格子数） */
#define GRID_HEIGHT        30      /* 网格高度（格子数） */
#define CELL_SIZE          15      /* 每格像素大小 */
#define CANVAS_WIDTH       (GRID_WIDTH  * CELL_SIZE)   /* 600px */
#define CANVAS_HEIGHT      (GRID_HEIGHT * CELL_SIZE)   /* 450px */

/* ==================== 蛇配置 ==================== */
#define SNAKE_MAX_LENGTH   256     /* 蛇身最大长度 */
#define SNAKE_INIT_LENGTH  3       /* 初始长度 */
#define MAX_PLAYERS        4       /* 最大联机人数 */

/* ==================== 游戏速度 ==================== */
#define GAME_TICK_MS       150     /* 游戏逻辑tick间隔（毫秒） */
#define RENDER_PERIOD_MS   33      /* 渲染刷新间隔（~30 FPS） */
#define INPUT_POLL_MS      16      /* 输入轮询间隔（~60Hz） */

/* ==================== 方向定义 ==================== */
typedef enum {
    DIR_UP    = 0,
    DIR_RIGHT = 1,
    DIR_DOWN  = 2,
    DIR_LEFT  = 3,
    DIR_NONE  = 0xFF
} direction_t;

/* ==================== 格子类型 ==================== */
typedef enum {
    CELL_EMPTY  = 0,
    CELL_SNAKE1 = 1,    /* 玩家1蛇身 */
    CELL_SNAKE2 = 2,    /* 玩家2蛇身 */
    CELL_SNAKE3 = 3,    /* 玩家3蛇身 */
    CELL_SNAKE4 = 4,    /* 玩家4蛇身 */
    CELL_HEAD1  = 5,    /* 玩家1蛇头 */
    CELL_HEAD2  = 6,    /* 玩家2蛇头 */
    CELL_HEAD3  = 7,    /* 玩家3蛇头 */
    CELL_HEAD4  = 8,    /* 玩家4蛇头 */
    CELL_FOOD   = 9,
    CELL_WALL   = 10
} cell_type_t;

/* ==================== 游戏状态 ==================== */
typedef enum {
    GAME_STATE_IDLE       = 0,
    GAME_STATE_WAITING    = 1,   /* 等待玩家按下方向键 */
    GAME_STATE_COUNTDOWN  = 2,   /* 倒计时3秒 */
    GAME_STATE_PLAYING    = 3,
    GAME_STATE_PAUSED     = 4,
    GAME_STATE_GAME_OVER  = 5
} game_phase_t;

/* ==================== 坐标结构 ==================== */
typedef struct {
    int32_t x;
    int32_t y;
} point_t;

/* ==================== 输入动作 ==================== */
typedef enum {
    INPUT_UP = 0,
    INPUT_DOWN,
    INPUT_LEFT,
    INPUT_RIGHT,
    INPUT_PAUSE,
    INPUT_COUNT
} input_action_t;

#endif /* GAME_CONFIG_H */
