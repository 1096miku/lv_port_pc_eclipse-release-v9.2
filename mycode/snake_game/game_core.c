/**
 * @file game_core.c
 * @brief 贪吃蛇游戏核心逻辑实现
 *
 * 蛇身使用环形缓冲区存储：
 *   head → 最新段（蛇头）
 *   tail → 最老段（蛇尾，移动时移除）
 *
 *   索引递增方向: head++, tail++
 *   当 head == tail 时蛇身长度为1（仅蛇头）
 */

#include "game_core.h"
#include <stdlib.h>
#include <string.h>

 /* ==================== 内部工具函数 ==================== */

 /**
  * @brief 将蛇身写入网格
  */
static void snake_write_to_grid(game_world_t* world, const snake_t* snake) {
    cell_type_t body_cell, head_cell;
    switch (snake->player_id) {
    case 0: body_cell = CELL_SNAKE1; head_cell = CELL_HEAD1; break;
    case 1: body_cell = CELL_SNAKE2; head_cell = CELL_HEAD2; break;
    case 2: body_cell = CELL_SNAKE3; head_cell = CELL_HEAD3; break;
    case 3: body_cell = CELL_SNAKE4; head_cell = CELL_HEAD4; break;
    default: return;
    }

    /* 遍历蛇身所有段（通过环形缓冲区） */
    uint16_t idx = snake->tail;
    uint16_t segments_written = 0;
    while (segments_written < snake->length) {
        int32_t x = snake->body[idx].x;
        int32_t y = snake->body[idx].y;
        if (x >= 0 && x < GRID_WIDTH && y >= 0 && y < GRID_HEIGHT) {
            /* 最后一段为蛇头 */
            bool is_head = (segments_written == snake->length - 1);
            world->grid[x][y] = is_head ? head_cell : body_cell;
        }
        idx = (idx + 1) % SNAKE_MAX_LENGTH;
        segments_written++;
    }
}

/**
 * @brief 清除蛇在网格上的痕迹
 */
static void snake_clear_from_grid(game_world_t* world, const snake_t* snake) {
    uint16_t idx = snake->tail;
    uint16_t cleared = 0;
    while (cleared < snake->length) {
        int32_t x = snake->body[idx].x;
        int32_t y = snake->body[idx].y;
        if (x >= 0 && x < GRID_WIDTH && y >= 0 && y < GRID_HEIGHT) {
            world->grid[x][y] = CELL_EMPTY;
        }
        idx = (idx + 1) % SNAKE_MAX_LENGTH;
        cleared++;
    }
}

/**
 * @brief 重建整个网格（清空后重新绘制所有蛇和食物）
 */
static void grid_rebuild(game_world_t* world) {
    /* 清空网格 */
    memset(world->grid, CELL_EMPTY, sizeof(world->grid));

    /* 重新绘制活跃蛇 (★ 固定遍历所有槽位, snakes[]按player_id稀疏存放,
     * 遍历snake_count会漏掉空洞之后的蛇) */
    for (int i = 0; i < MAX_PLAYERS; i++) {
        if (world->snakes[i].length > 0 && world->snakes[i].alive) {
            snake_write_to_grid(world, &world->snakes[i]);
        }
    }

    /* 绘制食物 */
    world->grid[world->food.x][world->food.y] = CELL_FOOD;
}

/**
 * @brief 检查坐标是否与任何蛇身碰撞
 * @return 碰撞的蛇指针，无碰撞返回NULL
 */
static snake_t* check_collision_with_snakes(game_world_t* world, point_t pos,
    snake_t* self) {
    for (int i = 0; i < MAX_PLAYERS; i++) {
        snake_t* s = &world->snakes[i];
        if (s->length == 0 || !s->alive) continue;

        uint16_t idx = s->tail;
        uint16_t checked = 0;
        while (checked < s->length) {
            if (s->body[idx].x == pos.x && s->body[idx].y == pos.y) {
                /* 如果撞到自己，忽略蛇头（新位置就是旧位置） */
                if (s == self && checked == s->length - 1) {
                    /* 这是蛇当前位置的头部，不算碰撞 */
                } else {
                    return s;
                }
            }
            idx = (idx + 1) % SNAKE_MAX_LENGTH;
            checked++;
        }
    }
    return NULL;
}

/**
 * @brief 判断方向是否会导致180度反转
 */
static bool is_opposite_direction(direction_t current, direction_t new_dir) {
    return ((current == DIR_UP && new_dir == DIR_DOWN) ||
        (current == DIR_DOWN && new_dir == DIR_UP) ||
        (current == DIR_LEFT && new_dir == DIR_RIGHT) ||
        (current == DIR_RIGHT && new_dir == DIR_LEFT));
}

/* ==================== 公开API实现 ==================== */

void game_init(game_world_t* world) {
    memset(world, 0, sizeof(*world));
    memset(world->grid, CELL_EMPTY, sizeof(world->grid));
    world->phase = GAME_STATE_IDLE;
    world->tick_count = 0;
    world->food_value = 10;
    world->snake_count = 0;
    world->countdown_ticks = 3;  /* 3秒倒计时 */
}

bool game_spawn_snake(game_world_t* world, uint8_t player_id) {
    if (player_id >= MAX_PLAYERS || world->snake_count >= MAX_PLAYERS) {
        return false;
    }

    snake_t* snake = &world->snakes[player_id];
    memset(snake, 0, sizeof(*snake));

    /* 每个玩家在不同角落出生 */
    static const point_t spawn_positions[MAX_PLAYERS] = {
        {5,  5},           /* P1: 左上角 */
        {GRID_WIDTH - 6,  5},           /* P2: 右上角 */
        {5,  GRID_HEIGHT - 6},          /* P3: 左下角 */
        {GRID_WIDTH - 6,  GRID_HEIGHT - 6}  /* P4: 右下角 */
    };
    static const direction_t spawn_dirs[MAX_PLAYERS] = {
        DIR_RIGHT,  /* P1: 向右 */
        DIR_LEFT,   /* P2: 向左 */
        DIR_RIGHT,  /* P3: 向右 */
        DIR_LEFT    /* P4: 向左 */
    };

    point_t start = spawn_positions[player_id];
    direction_t dir = spawn_dirs[player_id];

    /* 检查出生点是否被占用 */
    for (int i = 0; i < SNAKE_INIT_LENGTH; i++) {
        int32_t x = start.x + (dir == DIR_LEFT ? i : (dir == DIR_RIGHT ? -i : 0));
        int32_t y = start.y + (dir == DIR_UP ? i : (dir == DIR_DOWN ? -i : 0));
        if (x < 0 || x >= GRID_WIDTH || y < 0 || y >= GRID_HEIGHT) continue;
        if (world->grid[x][y] != CELL_EMPTY) {
            return false;  /* 出生点被占用 */
        }
    }

    /* 初始化蛇身：逆方向排列 */
    snake->head = 0;
    snake->tail = 0;
    snake->length = SNAKE_INIT_LENGTH;
    snake->player_id = player_id;
    snake->dir = dir;
    snake->next_dir = dir;
    snake->alive = true;
    snake->score = 0;

    /* 在当前方向的反方向上初始化蛇身 */
    int32_t dx = (dir == DIR_LEFT) ? 1 : (dir == DIR_RIGHT ? -1 : 0);
    int32_t dy = (dir == DIR_UP) ? 1 : (dir == DIR_DOWN ? -1 : 0);

    /* 环形缓冲约定: body[0]=尾部(最老段), body[length-1]=头部(最新段=head-1)
     * 蛇头在start处, 身体沿反方向延伸, 故 body[i] = start + 反方向*(length-1-i) */
    for (int i = 0; i < SNAKE_INIT_LENGTH; i++) {
        snake->body[i].x = start.x + dx * (SNAKE_INIT_LENGTH - 1 - i);
        snake->body[i].y = start.y + dy * (SNAKE_INIT_LENGTH - 1 - i);
    }
    /* head指向下一个写入位置（即当前头部位置+1），tail指向最老段 */
    /* 初始化: body[0]=尾, body[2]=头, head=3(下一个写入), tail=0(最老段) */
    snake->head = SNAKE_INIT_LENGTH;     /* 下一个写入位置 = 3 */
    snake->tail = 0;                     /* 最老段（蛇尾）在索引0 */

    /* ★ 重算有效蛇数 (槽位可能稀疏: 如只有pid1/pid2 ready开局,
     * 不能简单++, 否则snake_count与snakes[]布局错位) */
    world->snake_count = 0;
    for (int i = 0; i < MAX_PLAYERS; i++) {
        if (world->snakes[i].length > 0) world->snake_count++;
    }
    grid_rebuild(world);

    return true;
}

void game_set_direction(snake_t* snake, direction_t new_dir) {
    if (new_dir >= DIR_NONE) return;
    if (!snake->alive) return;

    /* 禁止180度反转 */
    if (is_opposite_direction(snake->dir, new_dir)) return;

    snake->next_dir = new_dir;
}

void game_tick(game_world_t* world) {
    if (world->phase != GAME_STATE_PLAYING) return;

    world->tick_count++;

    /* 移动每条活跃蛇 (★ 固定遍历所有槽位, 跳过从未出生的空洞槽位) */
    for (int i = 0; i < MAX_PLAYERS; i++) {
        snake_t* snake = &world->snakes[i];
        if (snake->length == 0 || !snake->alive) continue;

        /* 应用缓冲方向 */
        snake->dir = snake->next_dir;

        /* 计算新头部位置 */
        point_t new_head = game_get_snake_head(snake);
        switch (snake->dir) {
        case DIR_UP:    new_head.y--; break;
        case DIR_DOWN:  new_head.y++; break;
        case DIR_LEFT:  new_head.x--; break;
        case DIR_RIGHT: new_head.x++; break;
        default: break;
        }

        /* 墙壁碰撞检测 */
        bool hit_wall = (new_head.x < 0 || new_head.x >= GRID_WIDTH ||
            new_head.y < 0 || new_head.y >= GRID_HEIGHT);

        /* 蛇身碰撞检测 */
        snake_t* hit_snake = NULL;
        if (!hit_wall) {
            hit_snake = check_collision_with_snakes(world, new_head, snake);
        }

        if (hit_wall || hit_snake != NULL) {
            /* 蛇死亡 */
            snake->alive = false;
            snake_clear_from_grid(world, snake);
            continue;
        }

        /* 吃食物判断 */
        bool ate_food = (new_head.x == world->food.x &&
            new_head.y == world->food.y);

        /* 环形缓冲区：写入新头部 */
        uint16_t new_head_idx = snake->head;
        snake->body[new_head_idx].x = new_head.x;
        snake->body[new_head_idx].y = new_head.y;

        if (!ate_food) {
            /* 没吃到食物：移除尾部 */
            int32_t tail_x = snake->body[snake->tail].x;
            int32_t tail_y = snake->body[snake->tail].y;
            if (tail_x >= 0 && tail_x < GRID_WIDTH &&
                tail_y >= 0 && tail_y < GRID_HEIGHT) {
                world->grid[tail_x][tail_y] = CELL_EMPTY;
            }
            snake->tail = (snake->tail + 1) % SNAKE_MAX_LENGTH;
        } else {
            /* 吃到食物：蛇增长，生成新食物 */
            snake->length++;
            snake->score += world->food_value;
            world->food_value += 5;  /* 食物分值递增 */
            game_spawn_food(world);
        }

        /* 头部移动 */
        snake->head = new_head_idx;
        snake->head = (snake->head + 1) % SNAKE_MAX_LENGTH;
    }

    /* 检查是否所有蛇都死了 (与主循环end_game判定一致: 全部死亡才结束)
     * 注意: 若单蛇死亡就置GAME_OVER, game_tick会提前return,
     * 导致剩余活蛇被冻住、游戏僵死 */
    if (game_alive_snake_count(world) == 0 && world->snake_count > 0) {
        world->phase = GAME_STATE_GAME_OVER;
    }

    /* 重建网格 */
    grid_rebuild(world);
}

void game_spawn_food(game_world_t* world) {
    /* 收集所有空格子 */
    point_t empty_cells[GRID_WIDTH * GRID_HEIGHT];
    int empty_count = 0;

    for (int x = 0; x < GRID_WIDTH; x++) {
        for (int y = 0; y < GRID_HEIGHT; y++) {
            if (world->grid[x][y] == CELL_EMPTY) {
                empty_cells[empty_count].x = x;
                empty_cells[empty_count].y = y;
                empty_count++;
            }
        }
    }

    if (empty_count == 0) {
        /* 没有空格子，游戏胜利 */
        world->phase = GAME_STATE_GAME_OVER;
        return;
    }

    /* 随机选择一个空格子 */
    int idx = rand() % empty_count;
    world->food = empty_cells[idx];
    world->grid[world->food.x][world->food.y] = CELL_FOOD;
}

cell_type_t game_get_cell(const game_world_t* world, int32_t x, int32_t y) {
    if (x < 0 || x >= GRID_WIDTH || y < 0 || y >= GRID_HEIGHT) {
        return CELL_WALL;
    }
    return (cell_type_t)world->grid[x][y];
}

point_t game_get_snake_head(const snake_t* snake) {
    /* head指向下一个写入位置，所以头部在head-1 */
    uint16_t head_idx = (snake->head == 0) ?
        (SNAKE_MAX_LENGTH - 1) : (snake->head - 1);
    return snake->body[head_idx];
}

uint32_t game_get_score(const snake_t* snake) {
    return snake->score;
}

int game_alive_snake_count(const game_world_t* world) {
    int count = 0;
    for (int i = 0; i < MAX_PLAYERS; i++) {
        if (world->snakes[i].length > 0 && world->snakes[i].alive) count++;
    }
    return count;
}

void game_rebuild_grid(game_world_t* world) {
    grid_rebuild(world);
}
