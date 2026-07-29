/**
 * @file game_render.h
 * @brief 游戏渲染模块 - LVGL Canvas渲染
 */

#ifndef GAME_RENDER_H
#define GAME_RENDER_H

#include "lvgl/lvgl.h"
#include "game_core.h"

/* ==================== 渲染配置 ==================== */
typedef struct {
    lv_color_t bg_color;             /* 背景色 */
    lv_color_t snake_colors[4];      /* 蛇身颜色（4人） */
    lv_color_t head_colors[4];       /* 蛇头颜色（4人，比蛇身亮） */
    lv_color_t food_color;           /* 食物颜色 */
    lv_color_t wall_color;           /* 墙壁颜色 */
    bool       show_grid_lines;      /* 是否显示网格线 */
    lv_color_t grid_line_color;      /* 网格线颜色 */
} render_config_t;

/* ==================== 渲染器结构 ==================== */
typedef struct {
    lv_obj_t    *canvas;             /* LVGL Canvas对象 */
    void        *draw_buf;           /* Canvas绘制缓冲区（系统malloc分配） */
    render_config_t cfg;             /* 颜色配置 */
    bool        dirty_cells[GRID_WIDTH][GRID_HEIGHT];  /* 脏标记 */
    bool        full_redraw;         /* 全量重绘标志 */
} game_renderer_t;

/* ==================== API ==================== */

/**
 * @brief 初始化渲染器，创建Canvas
 * @param r      渲染器指针
 * @param parent 父LVGL对象（通常为活动屏幕）
 * @param cfg    渲染配置（NULL则使用默认配置）
 */
void render_init(game_renderer_t *r, lv_obj_t *parent, const render_config_t *cfg);

/**
 * @brief 设置默认渲染配置
 */
void render_config_default(render_config_t *cfg);

/**
 * @brief 渲染整个游戏画面
 * @param r     渲染器指针
 * @param world 游戏世界指针
 */
void render_game(game_renderer_t *r, const game_world_t *world);

/**
 * @brief 标记脏矩形（下次render_game时只重绘脏区域）
 * @param r 渲染器指针
 * @param x,y 网格坐标
 */
void render_mark_dirty(game_renderer_t *r, int x, int y);

/**
 * @brief 强制全量重绘
 */
void render_force_full_redraw(game_renderer_t *r);

/**
 * @brief 获取Canvas对象
 */
lv_obj_t *render_get_canvas(const game_renderer_t *r);

/**
 * @brief 销毁渲染器
 */
void render_deinit(game_renderer_t *r);

#endif /* GAME_RENDER_H */
