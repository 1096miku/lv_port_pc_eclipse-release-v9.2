/**
 * @file input_handler.c
 * @brief 输入处理模块实现
 *
 * 直接使用SDL_GetKeyboardState()读取键盘状态。
 * WASD 和 方向键 均可控制蛇的方向。
 *
 * 关键设计：锁存方向（Latched Direction）
 * - input_poll() 每16ms检测"刚按下"的边沿触发，锁存方向
 * - game_tick每150ms读取锁存的方向，保证快速点击不丢失
 * - 这解决了"按下-释放-下一tick才检测"导致的延迟问题
 *
 * 按键映射:
 *   W / ↑  → INPUT_UP
 *   S / ↓  → INPUT_DOWN
 *   A / ←  → INPUT_LEFT
 *   D / →  → INPUT_RIGHT
 *   ESC    → INPUT_PAUSE
 */

#include "input_handler.h"
#include "lvgl/lvgl.h"
#include <string.h>

/* Use LVGL's SDL include mechanism (same as LVGL SDL drivers) */
#if LV_USE_SDL
#include "lvgl/src/drivers/sdl/lv_sdl_private.h"
#endif

/* ==================== 静态变量 ==================== */
static bool curr_state[INPUT_COUNT];     /* 当前帧按键状态 */
static bool prev_state[INPUT_COUNT];     /* 上一帧按键状态 */
static direction_t g_latched_dir;        /* 锁存的方向（保持到被读取） */
static bool g_ever_pressed;              /* 是否曾经按过方向键 */

/* ==================== 公开API实现 ==================== */

void input_init(void)
{
    memset(curr_state, 0, sizeof(curr_state));
    memset(prev_state, 0, sizeof(prev_state));
    g_latched_dir = DIR_NONE;
    g_ever_pressed = false;
}

void input_poll(void)
{
    /* 保存上一帧状态 */
    memcpy(prev_state, curr_state, sizeof(curr_state));

#if LV_USE_SDL
    /* 读取SDL键盘状态快照 (PC 平台) */
    const uint8_t *kb = SDL_GetKeyboardState(NULL);

    /* WASD 和 方向键 的并集 */
    curr_state[INPUT_UP]    = kb[SDL_SCANCODE_W]     || kb[SDL_SCANCODE_UP];
    curr_state[INPUT_DOWN]  = kb[SDL_SCANCODE_S]     || kb[SDL_SCANCODE_DOWN];
    curr_state[INPUT_LEFT]  = kb[SDL_SCANCODE_A]     || kb[SDL_SCANCODE_LEFT];
    curr_state[INPUT_RIGHT] = kb[SDL_SCANCODE_D]     || kb[SDL_SCANCODE_RIGHT];
    curr_state[INPUT_PAUSE] = kb[SDL_SCANCODE_ESCAPE];

    /* ★ 边沿触发锁存方向：只在"刚按下"时更新，防止快速点击丢失 */
    if (input_was_just_pressed(INPUT_UP))    { g_latched_dir = DIR_UP;    g_ever_pressed = true; }
    if (input_was_just_pressed(INPUT_DOWN))  { g_latched_dir = DIR_DOWN;  g_ever_pressed = true; }
    if (input_was_just_pressed(INPUT_LEFT))  { g_latched_dir = DIR_LEFT;  g_ever_pressed = true; }
    if (input_was_just_pressed(INPUT_RIGHT)) { g_latched_dir = DIR_RIGHT; g_ever_pressed = true; }
#else
    /* 无SDL平台 (6818触摸屏): 方向完全由 input_set_direction() 注入 */
#endif
}

void input_set_direction(direction_t dir)
{
    if (dir < DIR_NONE) {
        g_latched_dir = dir;
        g_ever_pressed = true;
    }
}

bool input_is_pressed(input_action_t action)
{
    if (action >= INPUT_COUNT) return false;
    return curr_state[action];
}

bool input_was_just_pressed(input_action_t action)
{
    if (action >= INPUT_COUNT) return false;
    return curr_state[action] && !prev_state[action];
}

direction_t input_get_direction(void)
{
    return g_latched_dir;
}

bool input_has_ever_pressed(void)
{
    return g_ever_pressed;
}

void input_reset_direction(void)
{
    g_latched_dir = DIR_NONE;
}
