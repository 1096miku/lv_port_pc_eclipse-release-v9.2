/**
 * @file game_render.c
 * @brief 游戏渲染模块实现 - LVGL Canvas渲染
 *
 * 使用LVGL Canvas绘制游戏网格。每个格子CELL_SIZE×CELL_SIZE像素。
 * 采用脏矩形优化：每帧仅重绘变化的格子。
 */

#include "game_render.h"
#include <string.h>
#include <stdlib.h>

/* 注意：Canvas缓冲区使用系统malloc分配（LVGL内存池只有1MB，不够1.08MB的缓冲区） */

/* ==================== 内部工具函数 ==================== */

/**
 * @brief 获取cell_type对应的颜色
 */
static lv_color_t get_cell_color(const game_renderer_t *r, cell_type_t type)
{
    switch (type) {
        case CELL_EMPTY:  return r->cfg.bg_color;
        case CELL_SNAKE1: return r->cfg.snake_colors[0];
        case CELL_SNAKE2: return r->cfg.snake_colors[1];
        case CELL_SNAKE3: return r->cfg.snake_colors[2];
        case CELL_SNAKE4: return r->cfg.snake_colors[3];
        case CELL_HEAD1:  return r->cfg.head_colors[0];
        case CELL_HEAD2:  return r->cfg.head_colors[1];
        case CELL_HEAD3:  return r->cfg.head_colors[2];
        case CELL_HEAD4:  return r->cfg.head_colors[3];
        case CELL_FOOD:   return r->cfg.food_color;
        case CELL_WALL:   return r->cfg.wall_color;
        default:          return r->cfg.bg_color;
    }
}

/**
 * @brief 在Canvas上填充一个格子大小的矩形
 */
static void render_fill_cell(lv_obj_t *canvas, int32_t grid_x, int32_t grid_y,
                              lv_color_t color)
{
    int32_t px_start_x = grid_x * CELL_SIZE;
    int32_t px_start_y = grid_y * CELL_SIZE;

    for (int32_t dy = 0; dy < CELL_SIZE; dy++) {
        for (int32_t dx = 0; dx < CELL_SIZE; dx++) {
            lv_canvas_set_px(canvas,
                             px_start_x + dx,
                             px_start_y + dy,
                             color, LV_OPA_COVER);
        }
    }

    /* 网格线：在格子右边界和下边界画线 */
    /* 留1px空隙做网格线效果 */
    /* 实际上不做网格线以减少绘制开销，背景色已自然分区 */
}

/**
 * @brief 在Canvas上绘制网格线
 */
static void render_grid_lines(lv_obj_t *canvas, lv_color_t line_color)
{
    /* 水平线 */
    for (int y = 0; y <= GRID_HEIGHT; y++) {
        int32_t py = y * CELL_SIZE;
        if (py >= CANVAS_HEIGHT) py = CANVAS_HEIGHT - 1;
        for (int x = 0; x < CANVAS_WIDTH; x++) {
            lv_canvas_set_px(canvas, x, py, line_color, LV_OPA_50);
        }
    }

    /* 垂直线 */
    for (int x = 0; x <= GRID_WIDTH; x++) {
        int32_t px = x * CELL_SIZE;
        if (px >= CANVAS_WIDTH) px = CANVAS_WIDTH - 1;
        for (int y = 0; y < CANVAS_HEIGHT; y++) {
            lv_canvas_set_px(canvas, px, y, line_color, LV_OPA_50);
        }
    }
}

/* ==================== 公开API实现 ==================== */

void render_config_default(render_config_t *cfg)
{
    /* 经典贪吃蛇配色 */
    cfg->bg_color        = lv_color_make(0x0A, 0x1E, 0x0A);  /* 深绿色背景 */
    cfg->snake_colors[0] = lv_color_make(0x00, 0xCC, 0x00); /* P1: 绿色 */
    cfg->snake_colors[1] = lv_color_make(0x00, 0x88, 0xFF); /* P2: 蓝色 */
    cfg->snake_colors[2] = lv_color_make(0xFF, 0x88, 0x00); /* P3: 橙色 */
    cfg->snake_colors[3] = lv_color_make(0xCC, 0x00, 0xFF); /* P4: 紫色 */
    cfg->head_colors[0]  = lv_color_make(0x00, 0xFF, 0x00); /* P1头: 亮绿 */
    cfg->head_colors[1]  = lv_color_make(0x44, 0xBB, 0xFF); /* P2头: 亮蓝 */
    cfg->head_colors[2]  = lv_color_make(0xFF, 0xBB, 0x44); /* P3头: 亮橙 */
    cfg->head_colors[3]  = lv_color_make(0xEE, 0x44, 0xFF); /* P4头: 亮紫 */
    cfg->food_color      = lv_color_make(0xFF, 0x22, 0x22); /* 红色 */
    cfg->wall_color      = lv_color_make(0x44, 0x44, 0x44); /* 深灰色 */
    cfg->show_grid_lines = false;
    cfg->grid_line_color = lv_color_make(0x1A, 0x33, 0x1A); /* 浅深绿网格线 */
}

void render_init(game_renderer_t *r, lv_obj_t *parent, const render_config_t *cfg)
{
    memset(r, 0, sizeof(*r));

    /* 设置渲染配置 */
    if (cfg != NULL) {
        memcpy(&r->cfg, cfg, sizeof(render_config_t));
    } else {
        render_config_default(&r->cfg);
    }

    /* 创建Canvas */
    r->canvas = lv_canvas_create(parent);
    lv_obj_set_size(r->canvas, CANVAS_WIDTH, CANVAS_HEIGHT);
    lv_obj_set_pos(r->canvas, 0, 0);

    /* 使用系统malloc分配Canvas缓冲区（LVGL内存池只有1MB，不够600*450*4=1.08MB） */
    /* 必须用lv_draw_buf_width_to_stride计算步长，因为LVGL内部会按stride*h访问 */
    uint32_t stride = lv_draw_buf_width_to_stride(CANVAS_WIDTH, LV_COLOR_FORMAT_ARGB8888);
    size_t buf_size = stride * CANVAS_HEIGHT;
    void *buf = malloc(buf_size);
    LV_ASSERT_MSG(buf != NULL, "Canvas buffer malloc failed!");

    lv_canvas_set_buffer(r->canvas, buf,
                         CANVAS_WIDTH, CANVAS_HEIGHT,
                         LV_COLOR_FORMAT_ARGB8888);
    r->draw_buf = buf;

    /* 先全部填充背景色 */
    lv_canvas_fill_bg(r->canvas, r->cfg.bg_color, LV_OPA_COVER);

    /* 如果启用网格线 */
    if (r->cfg.show_grid_lines) {
        render_grid_lines(r->canvas, r->cfg.grid_line_color);
    }

    r->full_redraw = true;
}

void render_game(game_renderer_t *r, const game_world_t *world)
{
    if (r->full_redraw) {
        /* 全量重绘：填充背景 + 绘制所有非空格子 */
        lv_canvas_fill_bg(r->canvas, r->cfg.bg_color, LV_OPA_COVER);

        if (r->cfg.show_grid_lines) {
            render_grid_lines(r->canvas, r->cfg.grid_line_color);
        }

        for (int x = 0; x < GRID_WIDTH; x++) {
            for (int y = 0; y < GRID_HEIGHT; y++) {
                cell_type_t type = (cell_type_t)world->grid[x][y];
                if (type != CELL_EMPTY) {
                    lv_color_t color = get_cell_color(r, type);
                    render_fill_cell(r->canvas, x, y, color);
                }
            }
        }

        r->full_redraw = false;
        /* 重置脏标记 */
        memset(r->dirty_cells, 0, sizeof(r->dirty_cells));
    } else {
        /* 增量重绘：仅绘制脏格子 */
        for (int x = 0; x < GRID_WIDTH; x++) {
            for (int y = 0; y < GRID_HEIGHT; y++) {
                if (r->dirty_cells[x][y]) {
                    cell_type_t type = (cell_type_t)world->grid[x][y];

                    if (type == CELL_EMPTY) {
                        /* 用背景色覆盖 */
                        render_fill_cell(r->canvas, x, y, r->cfg.bg_color);
                    } else {
                        lv_color_t color = get_cell_color(r, type);
                        render_fill_cell(r->canvas, x, y, color);
                    }

                    r->dirty_cells[x][y] = false;
                }
            }
        }
    }
}

void render_mark_dirty(game_renderer_t *r, int x, int y)
{
    if (x >= 0 && x < GRID_WIDTH && y >= 0 && y < GRID_HEIGHT) {
        r->dirty_cells[x][y] = true;
    }
}

void render_force_full_redraw(game_renderer_t *r)
{
    r->full_redraw = true;
}

lv_obj_t *render_get_canvas(const game_renderer_t *r)
{
    return r->canvas;
}

void render_deinit(game_renderer_t *r)
{
    /* 释放系统malloc分配的缓冲区 */
    if (r->draw_buf != NULL) {
        free(r->draw_buf);
        r->draw_buf = NULL;
    }
    if (r->canvas != NULL) {
        lv_obj_delete(r->canvas);
        r->canvas = NULL;
    }
}
