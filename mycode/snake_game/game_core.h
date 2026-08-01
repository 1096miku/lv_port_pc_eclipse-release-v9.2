/**
 * @file game_core.h
 * @brief 贪吃蛇游戏核心逻辑 - 纯C实现，零依赖，客户端/服务端共享
 */

#ifndef GAME_CORE_H
#define GAME_CORE_H

#include "game_config.h"

/* ==================== 蛇结构 ==================== */
typedef struct {
    point_t  body[SNAKE_MAX_LENGTH];   /* 蛇身环形缓冲区 */
    uint16_t head;                      /* 头部索引（写入位置） */
    uint16_t tail;                      /* 尾部索引（读取位置） */
    uint16_t length;                    /* 当前长度 */
    direction_t dir;                    /* 当前方向 */
    direction_t next_dir;              /* 缓冲方向（防止180度反转） */
    uint8_t  player_id;                /* 玩家ID (0-3) */
    uint32_t score;                    /* 得分 */
    bool     alive;                    /* 是否存活 */
} snake_t;

/* ==================== 游戏世界 ==================== */
typedef struct {
    uint8_t   grid[GRID_WIDTH][GRID_HEIGHT];  /* 网格状态 */
    snake_t   snakes[MAX_PLAYERS];             /* 所有蛇 */
    uint8_t   snake_count;                     /* 活跃蛇数 */
    point_t   food;                            /* 食物位置 */
    uint32_t  food_value;                      /* 食物分值 */
    game_phase_t phase;                        /* 游戏阶段 */
    uint32_t  tick_count;                      /* tick计数器 */
    uint32_t  countdown_ticks;                 /* 倒计时tick */
} game_world_t;

/* ==================== 核心API ==================== */

/**
 * @brief 初始化游戏世界
 * @param world     游戏世界指针
 * @param w         网格宽度
 * @param h         网格高度
 */
void game_init(game_world_t *world);

/**
 * @brief 在指定位置生成一条新蛇
 * @param world     游戏世界指针
 * @param player_id 玩家ID (0-3)
 * @return          成功返回true
 */
bool game_spawn_snake(game_world_t *world, uint8_t player_id);

/**
 * @brief 设置蛇的方向（缓冲机制，防止180度反转）
 * @param snake  蛇指针
 * @param new_dir 新方向
 */
void game_set_direction(snake_t *snake, direction_t new_dir);

/**
 * @brief 执行一个游戏tick：移动所有蛇、碰撞检测、食物判断
 * @param world 游戏世界指针
 */
void game_tick(game_world_t *world);

/**
 * @brief 在空位置随机生成食物
 * @param world 游戏世界指针
 */
void game_spawn_food(game_world_t *world);

/**
 * @brief 获取指定格子的类型
 * @param world 游戏世界指针
 * @param x,y   坐标
 * @return      格子类型
 */
cell_type_t game_get_cell(const game_world_t *world, int32_t x, int32_t y);

/**
 * @brief 获取指定蛇的头部位置
 * @param snake 蛇指针
 * @return      头部坐标
 */
point_t game_get_snake_head(const snake_t *snake);

/**
 * @brief 获取指定蛇的分数
 * @param snake 蛇指针
 * @return      分数
 */
uint32_t game_get_score(const snake_t *snake);

/**
 * @brief 获取活跃蛇的数量
 * @param world 游戏世界指针
 * @return      存活蛇的数量
 */
int game_alive_snake_count(const game_world_t *world);

/**
 * @brief 判断游戏是否多人模式
 */
static inline bool game_is_multiplayer(const game_world_t *world) {
    return world->snake_count > 1;
}

/**
 * @brief 从蛇身数据重建网格 (用于反序列化后)
 *
 * 清空网格，重新绘制所有存活蛇和食物。
 * 服务端序列化时不含网格，客户端收到后调用此函数重建。
 *
 * @param world 游戏世界指针
 */
void game_rebuild_grid(game_world_t *world);

#endif /* GAME_CORE_H */
