# 6818 开发板移植文档 — Linux framebuffer + 触摸滑动控制

> **目标平台**: 三星 S5P6818 开发板 (八核 Cortex-A53, Linux, 800×480 电容触摸屏)
> **分支**: `feature/6818-linux-fb`
> **技术方案**: LVGL framebuffer 显示 + evdev 触摸 + 滑动识别 + LVGL 软键盘
> **编译**: WSL 交叉编译 (`arm-linux-gcc`, Buildroot 2016.11 / GCC 5.4.0)
> **创建日期**: 2026-08-03

---

## 目录

1. [移植目标](#1-移植目标)
2. [硬件与软件环境](#2-硬件与软件环境)
3. [架构总览](#3-架构总览)
4. [文件结构](#4-文件结构)
5. [模块设计](#5-模块设计)
6. [实施步骤](#6-实施步骤)
7. [验证方案](#7-验证方案)
8. [板上部署](#8-板上部署)
9. [风险与注意事项](#9-风险与注意事项)

---

## 1. 移植目标

把贪吃蛇客户端从 Windows PC (SDL2 + 键盘) 移植到 6818 开发板：

| 能力 | PC 版 (现状) | 6818 版 (目标) |
|------|-------------|---------------|
| 显示 | SDL2 窗口 | Linux framebuffer `/dev/fb0` |
| 方向控制 | WASD + 方向键 | **触摸滑动** (上/下/左/右) |
| UI 操作 | 鼠标点击 | 触摸点击 |
| 账号输入 | 实体键盘 | **LVGL 软键盘** |
| 网络 | winsock select | Linux BSD socket select |
| 分辨率 | 800×480 | 800×480 (完全匹配, UI 不改) |

**不修改的内容**: 游戏核心 `game_core`、渲染 `game_render`、网络协议/客户端 `network_client`、文件IO `file_io`、服务端 —— 这些模块已是平台无关的 (网络层已有 `_WIN32`/Linux 分支)。

---

## 2. 硬件与软件环境

### 2.1 开发板 (6818)

- CPU: S5P6818 八核 Cortex-A53
- 屏幕: 7寸 800×480 电容触摸屏 (单点触摸, evdev 上报)
- 系统: Ubuntu/Linux (板上), framebuffer 设备 `/dev/fb0`
- 触摸设备: `/dev/input/eventX` (X 需通过 `cat /proc/bus/input/devices` 确认)

### 2.2 交叉编译环境 (WSL Ubuntu)

```bash
# 工具链已安装于 /usr/local/arm/5.4.0/usr/bin/ (PATH 已在 ~/.bashrc 配置)
arm-linux-gcc --version
# arm-linux-gcc.br_real (Buildroot 2016.11) 5.4.0

# 编译命令示例
arm-linux-gcc -v   # 验证可用
```

### 2.3 代码现状 (关键事实)

- SDL 耦合面**只有两处**: `main.c:105-123` (hal_init 创建 SDL 窗口/鼠标/键盘) 和 `input_handler.c:52-59` (`SDL_GetKeyboardState`)
- LVGL 9.2 自带 Linux 驱动:
  - `lv_linux_fbdev` — framebuffer 显示 ([lvgl/src/drivers/display/fb/lv_linux_fbdev.c](lvgl/src/drivers/display/fb/lv_linux_fbdev.c)), 由 `LV_USE_LINUX_FBDEV` 控制
  - `lv_evdev` — evdev 输入, 由 `LV_USE_EVDEV` 控制
- LVGL 支持 `LV_CONF_PATH` 宏指定替代配置头 → **两个平台共用同一份 lvgl 源码树, 不同 lv_conf.h**
- `input_handler` 接口: `input_poll()/input_init()/input_get_direction()/input_reset_direction()`, 方向锁存语义 (边沿触发 → 锁存 → 被游戏 tick 消费), 游戏循环完全通过该接口取方向 → **软件注入方向即可复用全部游戏逻辑**
- `file_io.c` 使用相对路径 (当前工作目录) → 板上运行时在数据目录启动

---

## 3. 架构总览

```
┌──────────────────────────────────────────────────────┐
│                   6818 客户端 (Linux)                  │
│                                                       │
│  ┌───────────┐  ┌────────────┐  ┌─────────────────┐  │
│  │ main_fb.c │  │touch_driver│  │ input_handler   │  │
│  │ 入口/HAL  │  │ evdev触摸  │  │ (加软件注入接口) │  │
│  │ fbdev显示 │  │ +滑动识别  │  │                 │  │
│  └─────┬─────┘  └─────┬──────┘  └────────┬────────┘  │
│        │               │  注入方向         │          │
│        │               └──────────────────▶ 锁存方向  │
│        │                                        │    │
│  ┌─────▼────────────────────────────────────────▼──┐ │
│  │ 复用: game_core / game_render / ui_screens     │ │
│  │       network_client / file_io (平台无关)       │ │
│  └─────────────────────────────────────────────────┘ │
│                                                       │
│  ┌──────────────────────────────────────────────┐    │
│  │ lv_conf_linux.h (LV_USE_SDL=0, FBDEV/EVDEV=1)│    │
│  │ 通过 LV_CONF_PATH 宏覆盖默认配置              │    │
│  └──────────────────────────────────────────────┘    │
└──────────────────────────────────────────────────────┘
```

**核心设计决策**:

| 决策 | 方案 | 理由 |
|------|------|------|
| 显示 | LVGL 官方 `lv_linux_fbdev` | 无需移植代码, 开宏即用, 支持 RGB565/8888 |
| 触摸 | **自定义** evdev indev | 需要同时做滑动识别 + 触摸路径 argv 可配, `lv_evdev` 只喂坐标 |
| 滑动识别 | read_cb 内联实现 | 按下起点 → 移动>30px → 主方向判定 → `input_set_direction()` |
| 配置分离 | `linux_fb/lv_conf.h` + `LV_CONF_PATH` | 两个平台共用 lvgl 源码, 互不干扰 |
| 账号输入 | LVGL `lv_keyboard` 软键盘 | 触摸屏无实体键盘 |
| 构建 | CMake `BUILD_LINUX_FB=ON` 选项 | PC 构建完全不变 |

---

## 4. 文件结构

```
lv_port_pc_eclipse-release-v9.2/
│
├── PORTING-6818.md                       ← 本文档
├── CMakeLists.txt                        ← (修改) 加 BUILD_LINUX_FB 平台选项
│
├── cmake/
│   └── arm-linux.toolchain.cmake         ← (新建) 交叉编译工具链文件
│
├── mycode/snake_game/
│   ├── linux_fb/                         ← ★ 6818 平台代码 (仅此目录与PC共存)
│   │   ├── lv_conf.h                     ← (新建) Linux FB 版配置 (复制主配置改3宏)
│   │   ├── main_fb.c                     ← (新建) 6818 入口: fbdev + 触摸 + UI
│   │   ├── touch_driver.h                ← (新建) 触摸驱动头文件
│   │   └── touch_driver.c                ← (新建) evdev 触摸 + 滑动识别
│   │
│   ├── input_handler.h                   ← (修改) 加 input_set_direction()
│   ├── input_handler.c                   ← (修改) SDL 段包 #if, 无SDL时兼容
│   └── ui_screens.c                      ← (修改) 登录/注册界面绑软键盘
│
├── main.c                                ← 不动 (PC 版入口)
└── lv_conf.h                             ← 不动 (PC 版配置)
```

**注意**: `linux_fb/` 下的 `.c` 会被 `file(GLOB_RECURSE)` 自动收集, 但 `main_fb.c` 含 main() 且 `lv_conf.h` 只是配置头 — 必须在 CMake 中把 `linux_fb/*.c` 排除出 PC 目标 (见第 6 节)。

---

## 5. 模块设计

### 5.1 Linux FB 版 lv_conf (`linux_fb/lv_conf.h`)

从主 [lv_conf.h](lv_conf.h) 复制, 仅改 3 处:

```c
#define LV_USE_SDL              0    /* 原 1 */
#define LV_USE_LINUX_FBDEV      1    /* 原 0 */
#define LV_USE_EVDEV            1    /* 原 0 */
```

其余保持: `LV_COLOR_DEPTH 32`、`LV_USE_OS LV_OS_PTHREAD`、`LV_MEM_SIZE 1MB`。

> 若板屏为 16bpp, 把 `LV_COLOR_DEPTH` 改为 16 (一行改动, 见风险章节)。

### 5.2 触摸驱动 (`touch_driver.c/h`)

**接口**:

```c
lv_indev_t *touch_driver_create(const char *dev_path);  /* 默认 /dev/input/event0 */
```

**evdev 事件解析** (支持单点协议 ABS_X/Y 和多点协议 ABS_MT_POSITION_X/Y):

```
struct input_event { timeval time; uint16_t type; uint16_t code; int32_t value; }
  ABS_MT_TRACKING_ID / ABS_X  → 按下 (value>=0) / 抬起 (value==-1)
  ABS_MT_POSITION_X / ABS_X   → x 坐标
  ABS_MT_POSITION_Y / ABS_Y   → y 坐标
  BTN_TOUCH / BTN_TOUCH (1/0) → 按下状态确认
  SYN_REPORT                  → 一帧结束, 提交给 LVGL + 滑动判定
```

**read_cb 逻辑** (非阻塞 read, 由 LVGL 每 ~10ms 调用):

```
1. read() 读入事件到内部缓冲 (EAGAIN 返回)
2. 解析坐标/状态 → data->point.x/y, data->state = LV_INDEV_STATE_PRESSED/RELEASED
3. 滑动识别 (独立于 LVGL 状态):
   按下时记录 (x0, y0), finger_down = true
   移动时若 !gesture_done && |dx|>30 || |dy|>30:
      主方向判定 (|dx|>|dy| → 左/右, 否则 上/下)
      input_set_direction(dir);  gesture_done = true  (一次手势只注入一次)
   抬起时 finger_down = false, gesture_done = false  (重新识别下一次滑动)
4. 坐标翻转开关 (编译期宏 TOUCH_SWAP_X/Y): 板子坐标方向不对时打开
```

### 5.3 input_handler 软件注入 (修改)

```c
/* input_handler.h 新增 */
void input_set_direction(direction_t dir);  /* 软件注入方向 (触摸滑动/模拟按键) */

/* input_handler.c */
void input_set_direction(direction_t dir) {
    if (dir < DIR_NONE) { g_latched_dir = dir; g_ever_pressed = true; }
}
/* input_poll() 中 SDL 段包 #if LV_USE_SDL */
void input_poll(void) {
    memcpy(prev_state, curr_state, sizeof(curr_state));
#if LV_USE_SDL
    const uint8_t *kb = SDL_GetKeyboardState(NULL);
    ... (现状不变)
#endif
    /* 无 SDL 平台: 方向完全由 input_set_direction() 注入 */
}
```

游戏逻辑零改动: 滑动注入的方向经锁存 → `input_get_direction()` 被 game_tick/input_cb 消费。

### 5.4 6818 入口 (`main_fb.c`)

```c
int main(int argc, char **argv) {
    lv_init();

    /* 显示: framebuffer */
    lv_display_t *disp = lv_linux_fbdev_create();
    lv_linux_fbdev_set_file(disp, "/dev/fb0");
    lv_display_set_default(disp);

    /* 输入: 触摸 (路径 argv 可配, 默认 /dev/input/event0) */
    const char *dev = (argc > 1) ? argv[1] : "/dev/input/event0";
    touch_driver_create(dev);

    /* UI (与 PC 版完全一致) */
    lv_obj_t *scr = lv_screen_active();
    lv_obj_set_style_bg_color(scr, lv_color_black(), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, LV_PART_MAIN);
    ui_init(scr);
    ui_show_login();

    while (1) { lv_timer_handler(); usleep(10 * 1000); }
    lv_deinit();
    return 0;
}
```

### 5.5 软键盘 (修改 `ui_screens.c`)

登录/注册界面的 Textarea 绑定 LVGL 软键盘 (v9 API):

```c
/* 全局: 所有平台可用 (PC 有实体键盘可忽略软键盘) */
static lv_obj_t *g_kb = NULL;

/* 创建软键盘 (登录界面创建时调用) */
g_kb = lv_keyboard_create(lv_screen_active());
lv_keyboard_set_textarea(g_kb, username_ta);   /* 初始绑定 */
lv_obj_set_pos(g_kb, 0, 480 - lv_obj_get_height(g_kb));  /* 屏幕底部 */
lv_obj_add_flag(g_kb, LV_OBJ_FLAG_HIDDEN);     /* 默认隐藏 */

/* Textarea 点击 → 显示键盘并绑定 */
lv_obj_add_event_cb(username_ta, on_ta_clicked, LV_EVENT_CLICKED, NULL);
static void on_ta_clicked(lv_event_t *e) {
    lv_obj_t *ta = lv_event_get_target(e);
    lv_keyboard_set_textarea(g_kb, ta);
    lv_obj_remove_flag(g_kb, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(g_kb);
    if (ta == password_ta) lv_keyboard_set_mode(g_kb, LV_KEYBOARD_MODE_NUMBER);
}

/* 键盘关闭键 → 隐藏 */
lv_obj_add_event_cb(g_kb, on_kb_event, LV_EVENT_READY + LV_EVENT_CANCEL, NULL);
```

> 软键盘高度约 200px, 登录/注册输入框需上移避免遮挡 (ui_screens.c 坐标微调)。

### 5.6 CMake 平台选项 (修改 `CMakeLists.txt`)

```cmake
option(BUILD_LINUX_FB "Build for Linux framebuffer (6818 board)" OFF)

if(BUILD_LINUX_FB)
    set(PLATFORM_MAIN mycode/snake_game/linux_fb/main_fb.c)
    include_directories(BEFORE ${PROJECT_SOURCE_DIR}/mycode/snake_game/linux_fb)  # lv_conf.h 优先取 Linux 版
    add_compile_definitions(LV_CONF_PATH="lv_conf.h")   # 整个 lvgl 库用 Linux 配置
else()
    set(PLATFORM_MAIN main.c mouse_cursor_icon.c)
endif()

# 现有 MY_SRC GLOB 排除规则之后追加:
if(NOT BUILD_LINUX_FB)
    list(FILTER MY_SRC EXCLUDE REGEX ".*/linux_fb/.*\\.c$")   # PC 目标排除 6818 代码
else()
    list(FILTER MY_SRC EXCLUDE REGEX ".*/linux_fb/.*(main_fb|touch_driver)\\.c$")  # 主入口已单独指定
endif()

add_executable(main ${PLATFORM_MAIN} ${MY_SRC})
target_include_directories(main PRIVATE ${PROJECT_SOURCE_DIR}/mycode)

if(BUILD_LINUX_FB)
    target_link_libraries(main lvgl m pthread)      # 无 SDL2 / 无 ws2_32
else()
    target_link_libraries(main lvgl lvgl::examples lvgl::demos lvgl::thorvg
        ${SDL2_LIBRARIES} m pthread ws2_32)         # 现状
endif()
```

> 注意: `find_package(SDL2 REQUIRED)` 在 BUILD_LINUX_FB 时必须跳过。

### 5.7 交叉编译工具链文件 (`cmake/arm-linux.toolchain.cmake`)

```cmake
set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR arm)
set(CMAKE_C_COMPILER /usr/local/arm/5.4.0/usr/bin/arm-linux-gcc)
set(CMAKE_CXX_COMPILER /usr/local/arm/5.4.0/usr/bin/arm-linux-g++)
set(CMAKE_FIND_ROOT_PATH /usr/local/arm/5.4.0)
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
```

---

## 6. 实施步骤

| 步骤 | 内容 | 验证 |
|------|------|------|
| 1 | 创建分支 `feature/6818-linux-fb` | `git branch` |
| 2 | 新建 `linux_fb/lv_conf.h` (复制主配置改3宏) | 宏值检查 |
| 3 | 新建 `touch_driver.h/c` (evdev + 滑动识别) | 交叉编译通过 |
| 4 | 修改 `input_handler.h/c` (加注入接口, SDL 段包 #if) | PC 编译通过 |
| 5 | 新建 `main_fb.c` (fbdev + 触摸 + UI) | 交叉编译通过 |
| 6 | 修改 `ui_screens.c` (软键盘) | 交叉编译通过 |
| 7 | 修改 `CMakeLists.txt` (平台选项) | PC + ARM 双构建通过 |
| 8 | 新建 `cmake/arm-linux.toolchain.cmake` | 交叉编译通过 |
| 9 | 交叉编译 + 上板验证 | 见第 7 节 |
| 10 | 更新本文档 (记录实际环境差异) | 文档与代码一致 |

---

## 7. 验证方案

### 7.1 PC 回归 (不破坏现有平台)

```bash
# Windows (MinGW)
cd build && cmake --build . --target main    # 默认 BUILD_LINUX_FB=OFF, 路径完全不变
```

### 7.2 交叉编译 (WSL)

**方式 A — CMake (推荐, 需 WSL 安装 cmake):**

```bash
cd /mnt/d/AAA_Game_XueXiBan/download/softwares/LVGL_9.2/lv_port_pc_eclipse-release-v9.2
mkdir -p build_arm && cd build_arm
cmake .. -DCMAKE_TOOLCHAIN_FILE=../cmake/arm-linux.toolchain.cmake -DBUILD_LINUX_FB=ON -DCMAKE_BUILD_TYPE=Release
make -j4
file ../bin/main    # 应输出 "ELF 32-bit LSB executable, ARM"
```

**方式 B — 手动编译 (已验证, 无 cmake 环境可用):**

```bash
export PATH=/usr/local/arm/5.4.0/usr/bin:$PATH
cd /mnt/d/AAA_Game_XueXiBan/download/softwares/LVGL_9.2/lv_port_pc_eclipse-release-v9.2
FLAGS="-O2 -w -DLV_CONF_INCLUDE_SIMPLE -Imycode/snake_game/linux_fb -I. -Imycode -Imycode/snake_game -Ilvgl"
mkdir -p build_arm/obj && rm -f build_arm/obj/*.o
N=0
# 1) C 源码 (LVGL + 游戏代码 + linux_fb)
for f in $(find lvgl/src -name "*.c") mycode/snake_game/linux_fb/main_fb.c \
         mycode/snake_game/linux_fb/touch_driver.c \
         $(find mycode/snake_game -maxdepth 1 -name "*.c" ! -name "network_server.c" ! -name "server_main.c"); do
  arm-linux-gcc -c $FLAGS "$f" -o "build_arm/obj/o$N.o" && N=$((N+1))
done
# 2) C++ 源码 (thorvg 矢量渲染库, ★必须 -std=c++14)
for f in $(find lvgl/src/libs/thorvg -name "*.cpp"); do
  arm-linux-g++ -c $FLAGS -std=c++14 -fpermissive "$f" -o "build_arm/obj/o$N.o" && N=$((N+1))
done
# 3) 链接 (★用 g++ 链接, 否则 thorvg 的 C++ 符号缺失)
arm-linux-g++ build_arm/obj/*.o -o bin/main_fb -lm -lpthread
file bin/main_fb   # ELF 32-bit LSB executable, ARM
```

> 已验证: 367 个目标文件 (321 C + 46 C++) 链接成功。
> ⚠️ 三个关键点: thorvg 必须 `-std=c++14` (GCC 5.4 默认 C++98 会报
> `unique_ptr` 未定义); 链接必须用 `arm-linux-g++` (C++ 运行时); 源码在
> /mnt/d (Windows 挂载盘) 编译较慢 (~8 分钟), 可拷到 WSL 本地加速。

### 7.3 板上验证清单 (用户执行)

```bash
# 1. 拷贝到板子
scp ../bin/main root@<板子IP>:/root/snake/
# 2. 查看触摸设备节点
cat /proc/bus/input/devices
# 3. 运行 (root 或 video 组用户)
cd /root/snake && ./main /dev/input/eventX
```

| # | 验证项 | 预期 |
|---|--------|------|
| 1 | 画面显示 | 登录界面正常显示在 LCD |
| 2 | 触摸点击 | 按钮可点 (Textarea 点击弹软键盘) |
| 3 | 软键盘输入 | 账号密码可输入, 关闭键可用 |
| 4 | 滑动控制 | 登录后游戏/大厅, 滑动屏幕控制蛇方向 |
| 5 | 单人游戏 | WASD 逻辑由滑动替代, 完整通关 |
| 6 | 联机游戏 | config.ini 配服务器 IP, 联机对局正常 |

### 7.4 常见问题定位

| 现象 | 处理 |
|------|------|
| 画面花屏/黑屏 | 色深不符 → lv_conf 改 LV_COLOR_DEPTH 16 |
| 触摸无反应 | 设备号不对 → `cat /proc/bus/input/devices` 换 eventX |
| 滑动方向反 | `touch_driver.c` 开 TOUCH_SWAP_X/Y |
| 触摸漂移 | read_cb 加校准 (min/max 映射到 800×480) |
| 登录后无法点按钮 | 软键盘遮挡 → 上移输入框/关闭键盘 |

---

## 8. 板上部署

```bash
# === WSL 交叉编译 (已在第 7 节) ===

# === 板上 ===
mkdir -p /root/snake
# 拷贝: bin/main, config.ini, (可选) accounts.dat / history.dat
# config.ini 配置服务器 IP:
#   [network]
#   server_ip = <服务器IP>
#   server_port = 8848

cd /root/snake
./main /dev/input/event1   # 触摸设备号按实际填写

# 开机自启 (可选)
echo '/root/snake/main /dev/input/event1 &' >> /etc/rc.local
```

---

## 9. 风险与注意事项

1. **色深**: 6818 常见屏为 32bpp (XRGB8888) 或 16bpp (RGB565)。LV_COLOR_DEPTH=32 时若屏 16bpp 会花屏 → 改 linux_fb/lv_conf.h 的 `LV_COLOR_DEPTH 16` (同时确认 lv_linux_fbdev 的颜色格式匹配)
2. **GCC 5.4.0 较老 (实测)**:
   - LVGL C 源码: C99 编译通过 ✓ (321 个文件无错误)
   - thorvg C++ 源码: **必须 `-std=c++14`** (默认 C++98 报 `unique_ptr` 未定义; C++11 报 aggregate init 错误)
   - 链接必须用 `arm-linux-g++` (thorvg 需要 C++ 运行时)
3. **触摸协议**: 6818 电容屏一般是 ABS_MT 多点协议 (单指时同单点协议); touch_driver 同时兼容两种解析
4. **软键盘遮挡**: 登录/注册输入框在屏幕上部, 键盘在底部, 互不重叠; 键盘默认隐藏, 点 Textarea 弹出
5. **file_io 相对路径**: 板上 `cd` 到含 config.ini 的目录运行; 否则文件找不到
6. **LVGL 内存**: 1MB 池在 800×480 软渲染下足够 (PC 同配置已验证)
7. **性能**: 八核 A53 软渲染 800×480 + 30FPS 无压力, 无需优化
8. **lv_conf.h 双份漂移**: linux_fb/lv_conf.h 是主配置的固定快照, 改动主配置时需同步 (文档步骤 10 提醒)
9. **CMake 方式未实测**: WSL 无 cmake, 交叉编译用手动 gcc 命令验证 (方式 B); 若后续安装 cmake 用方式 A, 以实际结果为准

---

> **文档版本**: v1.0
> **变更记录**:
> - v1.0 (2026-08-03): 初始版本, 基于探索结论与已批准计划
