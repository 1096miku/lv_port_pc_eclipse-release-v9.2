/**
 * @file touch_driver.c
 * @brief 6818 触摸驱动实现 — evdev 触摸屏 + 滑动识别
 *
 * 事件协议 (兼容单点 ABS_X/Y 与多点 ABS_MT_* 单指模式):
 *   EV_ABS  ABS_X/ABS_Y 或 ABS_MT_POSITION_X/Y → 坐标
 *   EV_KEY  BTN_TOUCH / EV_ABS ABS_MT_TRACKING_ID → 按下/抬起
 *   EV_SYN  SYN_REPORT → 一帧结束
 *
 * 滑动识别: 按下记录起点, 移动超过 SWIPE_THRESHOLD_PX 像素
 *   判定主方向 (|dx|>|dy| → 左右, 否则上下) → input_set_direction()
 *   一次手势只注入一次, 抬起后重新识别
 */

#include "touch_driver.h"
#include "input_handler.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <linux/input.h>

/* ==================== 可配置项 ==================== */

/** 滑动识别阈值 (像素) — 手指移动超过该距离才判定为滑动 */
#define SWIPE_THRESHOLD_PX  30

/** 坐标翻转: 板子触摸方向与屏幕不一致时置 1 */
#define TOUCH_SWAP_X        0
#define TOUCH_SWAP_Y        0

/* ==================== 内部状态 ==================== */

typedef struct {
    int     fd;
    int     disp_w, disp_h;     /* 屏幕尺寸 (坐标翻转用) */
    bool    finger_down;        /* 是否按住 */
    bool    gesture_done;       /* 本次手势是否已注入方向 */
    bool    mt_down;            /* 本帧按下状态 (evdev原始) */
    int     start_x, start_y;   /* 按下起点 */
    int     cur_x, cur_y;       /* 当前坐标 */
} touch_ctx_t;

static touch_ctx_t g_ctx = { .fd = -1 };

/* ==================== 滑动识别 ==================== */

/** 一帧事件结束: 更新按下状态 + 滑动判定 */
static void touch_frame_end(void)
{
    bool down = g_ctx.mt_down;

    if (down && !g_ctx.finger_down) {
        /* 刚按下: 记录起点 */
        g_ctx.finger_down = true;
        g_ctx.gesture_done = false;
        g_ctx.start_x = g_ctx.cur_x;
        g_ctx.start_y = g_ctx.cur_y;
    } else if (!down && g_ctx.finger_down) {
        /* 抬起: 允许下一次手势 */
        g_ctx.finger_down = false;
        g_ctx.gesture_done = false;
    } else if (down && g_ctx.finger_down && !g_ctx.gesture_done) {
        /* 按住移动: 滑动识别 */
        int dx = g_ctx.cur_x - g_ctx.start_x;
        int dy = g_ctx.cur_y - g_ctx.start_y;
        if (dx > SWIPE_THRESHOLD_PX || dx < -SWIPE_THRESHOLD_PX ||
            dy > SWIPE_THRESHOLD_PX || dy < -SWIPE_THRESHOLD_PX) {
            direction_t dir;
            if (abs(dx) > abs(dy)) {
                dir = (dx > 0) ? DIR_RIGHT : DIR_LEFT;
            } else {
                dir = (dy > 0) ? DIR_DOWN : DIR_UP;
            }
            input_set_direction(dir);
            g_ctx.gesture_done = true;   /* 一次手势只注入一次 */
        }
    }
}

/** 解析一条 evdev 事件 */
static void touch_parse_event(const struct input_event *ev)
{
    switch (ev->type) {
    case EV_ABS:
        switch (ev->code) {
        case ABS_X:
        case ABS_MT_POSITION_X:
            g_ctx.cur_x = ev->value;
            break;
        case ABS_Y:
        case ABS_MT_POSITION_Y:
            g_ctx.cur_y = ev->value;
            break;
        case ABS_MT_TRACKING_ID:
            g_ctx.mt_down = (ev->value >= 0);   /* -1 = 抬起 */
            break;
        default:
            break;
        }
        break;

    case EV_KEY:
        if (ev->code == BTN_TOUCH) {
            g_ctx.mt_down = (ev->value == 1);
        }
        break;

    case EV_SYN:
        if (ev->code == SYN_REPORT) {
            touch_frame_end();
        }
        break;

    default:
        break;
    }
}

/* ==================== LVGL indev 回调 ==================== */

static void touch_read_cb(lv_indev_t *indev, lv_indev_data_t *data)
{
    (void)indev;

    /* 非阻塞读取所有待处理事件 */
    struct input_event ev;
    while (read(g_ctx.fd, &ev, sizeof(ev)) == (ssize_t)sizeof(ev)) {
        touch_parse_event(&ev);
    }
    /* read 返回 -1 且 errno == EAGAIN 表示读完 */

    /* 提交当前触摸状态给 LVGL (UI 点击) */
    int x = g_ctx.cur_x;
    int y = g_ctx.cur_y;
#if TOUCH_SWAP_X
    x = g_ctx.disp_w - 1 - x;
#endif
#if TOUCH_SWAP_Y
    y = g_ctx.disp_h - 1 - y;
#endif
    data->point.x = x;
    data->point.y = y;
    data->state = g_ctx.finger_down ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

/* ==================== 公开API ==================== */

lv_indev_t *touch_driver_create(const char *dev_path)
{
    if (!dev_path) dev_path = "/dev/input/event0";

    g_ctx.fd = open(dev_path, O_RDWR | O_NONBLOCK);
    if (g_ctx.fd < 0) {
        fprintf(stderr, "[TOUCH] open %s failed: %s\n", dev_path, strerror(errno));
        return NULL;
    }

    /* 屏幕尺寸 (坐标翻转用, 从默认 display 获取) */
    lv_display_t *disp = lv_display_get_default();
    if (disp) {
        g_ctx.disp_w = lv_display_get_horizontal_resolution(disp);
        g_ctx.disp_h = lv_display_get_vertical_resolution(disp);
    } else {
        g_ctx.disp_w = 800;
        g_ctx.disp_h = 480;
    }

    /* 注册 LVGL 指针输入设备 */
    lv_indev_t *indev = lv_indev_create();
    lv_indev_set_type(indev, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(indev, touch_read_cb);
    lv_indev_set_display(indev, disp);

    printf("[TOUCH] opened %s (%dx%d, swipe threshold=%dpx)\n",
           dev_path, g_ctx.disp_w, g_ctx.disp_h, SWIPE_THRESHOLD_PX);
    return indev;
}

void touch_driver_destroy(lv_indev_t *indev)
{
    if (g_ctx.fd >= 0) {
        close(g_ctx.fd);
        g_ctx.fd = -1;
    }
    if (indev) {
        lv_indev_delete(indev);
    }
}
