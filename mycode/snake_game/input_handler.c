/**
 * @file input_handler.c
 * @brief 输入处理模块实现
 *
 * 直接使用SDL_GetKeyboardState()读取键盘状态。
 * WASD 和 方向键 均可控制蛇的方向。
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
static bool curr_state[INPUT_COUNT];   /* 当前帧按键状态 */
static bool prev_state[INPUT_COUNT];   /* 上一帧按键状态 */

/* ==================== 公开API实现 ==================== */

void input_init(void)
{
    memset(curr_state, 0, sizeof(curr_state));
    memset(prev_state, 0, sizeof(prev_state));
}

void input_poll(void)
{
    /* 保存上一帧状态 */
    memcpy(prev_state, curr_state, sizeof(curr_state));

    /* 读取SDL键盘状态快照 */
    const uint8_t *kb = SDL_GetKeyboardState(NULL);

    /* WASD 和 方向键 的并集 */
    curr_state[INPUT_UP]    = kb[SDL_SCANCODE_W]     || kb[SDL_SCANCODE_UP];
    curr_state[INPUT_DOWN]  = kb[SDL_SCANCODE_S]     || kb[SDL_SCANCODE_DOWN];
    curr_state[INPUT_LEFT]  = kb[SDL_SCANCODE_A]     || kb[SDL_SCANCODE_LEFT];
    curr_state[INPUT_RIGHT] = kb[SDL_SCANCODE_D]     || kb[SDL_SCANCODE_RIGHT];
    curr_state[INPUT_PAUSE] = kb[SDL_SCANCODE_ESCAPE];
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
    /* 优先级: 最后按下的方向优先（通过curr_state直接读取） */
    /* 如果同时按了多个方向: 上 > 下 > 左 > 右（优先级） */
    if (curr_state[INPUT_UP])    return DIR_UP;
    if (curr_state[INPUT_DOWN])  return DIR_DOWN;
    if (curr_state[INPUT_LEFT])  return DIR_LEFT;
    if (curr_state[INPUT_RIGHT]) return DIR_RIGHT;

    return DIR_NONE;
}
