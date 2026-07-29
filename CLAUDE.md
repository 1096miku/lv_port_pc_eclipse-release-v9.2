# 贪吃蛇联机多人游戏 — 产品设计文档

> **项目名称**: Snake Online Multiplayer (贪吃蛇联机多人版)
> **创建日期**: 2026-07-29
> **技术栈**: C99 + LVGL v9.2 + SDL2 + pthread + TCP Socket
> **运行平台**: Windows (客户端) / Linux (阿里云服务器)
> **目标**: 实现一个基于C/S架构的联机多人贪吃蛇游戏，综合运用文件IO、并发编程、网络编程技术

---

## 目录

1. [项目概述](#1-项目概述)
2. [现有工程分析](#2-现有工程分析)
3. [三种架构方案对比](#3-三种架构方案对比)
4. [推荐方案详细设计](#4-推荐方案详细设计)
5. [模块设计](#5-模块设计)
6. [线程模型](#6-线程模型)
7. [数据流设计](#7-数据流设计)
8. [网络协议设计](#8-网络协议设计)
9. [文件格式设计](#9-文件格式设计)
10. [文件目录结构](#10-文件目录结构)
11. [关键技术决策](#11-关键技术决策)
12. [实施路线图](#12-实施路线图)

---

## 1. 项目概述

### 1.1 游戏玩法

经典的贪吃蛇游戏，支持多人在线对战：
- 玩家通过 WASD 或方向键控制蛇的移动方向
- 吃到食物后蛇身增长，得分增加
- 撞墙或撞到其他蛇（包括自己）则游戏结束
- 支持单人练习模式和多人对战模式

### 1.2 核心需求

| 需求 | 描述 |
|------|------|
| C语言 + LVGL | 使用C99标准，LVGL v9.2作为UI框架 |
| Windows运行 | 客户端在Windows下编译运行 |
| 双控制方案 | WASD + 上下左右箭头键均可控制 |
| 文件IO | 用户账户、密码、历史记录等使用文件存储 |
| 并发编程 | 多线程处理网络通信与游戏逻辑 |
| 网络编程 | TCP Socket实现客户端-服务器通信 |

### 1.3 非功能性需求

- 帧率：游戏画面 ≥ 20 FPS
- 网络延迟容忍：≤ 200ms
- 最大同时在线：支持 4 人对战（4台设备联机）
- 用户数据持久化：本地文件存储

---

## 2. 现有工程分析

### 2.1 基础工程

| 项目 | 值 |
|------|-----|
| 工程路径 | `lv_port_pc_eclipse-release-v9.2/` |
| LVGL版本 | v9.2.3-dev |
| 构建系统 | CMake (最低3.10) |
| C标准 | C99 |
| 窗口尺寸 | 默认 800×480，可缩放 |
| 刷新率 | ~30 FPS (`LV_DEF_REFR_PERIOD = 33ms`) |
| 主循环 | `while(1) { lv_timer_handler(); usleep(10ms); }` |
| 色深 | 32位 ARGB8888 |
| 内存池 | 1 MB |

### 2.2 现有输入设备

| 设备 | 类型 | 说明 |
|------|------|------|
| 鼠标 | `LV_INDEV_TYPE_POINTER` | SDL鼠标事件 → LVGL指针 |
| 键盘 | `LV_INDEV_TYPE_KEYPAD` | 方向键 → LV_KEY_UP/DOWN/LEFT/RIGHT |
| 滚轮 | `LV_INDEV_TYPE_ENCODER` | 鼠标滚轮 → 编码器 |

**关键发现**：现有键盘驱动 (`lv_sdl_keyboard.c`) 的 `keycode_to_ctrl_key()` 函数**只映射了方向键，未映射WASD**。WASD按键会进入 `default: return '\0'` 被忽略。需要扩展此函数或添加独立的输入处理。

### 2.3 自定义代码机制

- 所有 `.c` 文件放入 `mycode/` 目录即可自动编译
- `CMakeLists.txt` 使用 `file(GLOB_RECURSE MY_SRC ${PROJECT_SOURCE_DIR}/mycode/*c)`
- `mycode/` 也被添加为 include 路径

### 2.4 LVGL线程安全性

**LVGL v9 不是线程安全的**。`lv_timer_handler()` 必须在主线程中调用，所有LVGL API调用必须来自主线程。这决定了我们的并发模型设计。

### 2.5 关键配置变更

需要修改 `lv_conf.h` 中的一项关键配置：

```c
// 修改前 (lv_conf.h line ~92):
#define LV_USE_OS   LV_OS_NONE

// 修改后:
#define LV_USE_OS   LV_OS_PTHREAD
```

启用 `LV_OS_PTHREAD` 后，LVGL的OS抽象层提供的 `lv_lock()`、`lv_unlock()`、`lv_mutex_lock()`、`lv_thread_sync_t` 将变为真正的pthread互斥锁/条件变量。这使得：
- 网络线程在推送消息到队列时可以调用 `lv_lock()` 获取LVGL全局锁
- `lv_timer_handler()` 内部自动管理锁的获取/释放
- UI回调（在 `lv_timer_handler()` 上下文中）无需手动加锁

**不需要修改LVGL源码**，只需修改这一个配置宏。

---

## 3. 三种架构方案对比

### 3.1 方案A：轻量简洁型

```
┌─────────────────────────────────────────────┐
│                  客户端                      │
│  ┌──────────┐  ┌──────────┐  ┌───────────┐ │
│  │ LVGL UI  │  │ 游戏核心  │  │ 网络模块   │ │
│  │ (Canvas) │  │ (纯C逻辑) │  │ (阻塞TCP) │ │
│  └──────────┘  └──────────┘  └───────────┘ │
│       ↑              ↑              ↑       │
│       └──────────────┴──────────────┘       │
│           主线程 (mutex保护)                 │
│                                              │
│  ┌──────────────────────┐                   │
│  │ 网络接收线程          │                   │
│  │ (阻塞recv → 队列)     │                   │
│  └──────────────────────┘                   │
└─────────────────────────────────────────────┘
```

**技术选型**:
- 渲染：LVGL Canvas 直接绘制像素
- 网络：阻塞TCP Socket，单独线程
- 同步：pthread mutex + 简单环形缓冲区
- 存储：二进制文件 (.dat)

**代码量估算**: ~8 源文件, ~2000 LOC

**优势**:
- 代码量最少，开发周期短（约3-4天）
- 架构简单，易于理解和调试
- 阻塞IO模型直观，网络编程入门友好
- 适合快速验证游戏玩法

**劣势**:
- 网络模块扩展性差（阻塞模型不支持多连接处理）
- Canvas像素绘制性能一般
- 二进制文件格式不直观，调试困难
- 缺少模块化设计，后续功能扩展成本高
- 服务端需要单独开发（不在同一代码库）

**适用场景**: 快速原型验证，单人练习模式为主，简单的双人对战

---

### 3.2 方案B：均衡模块型 （★ 推荐）

```
┌──────────────────────────────────────────────────────┐
│                     客户端                            │
│                                                       │
│  ┌──────────┐  ┌──────────┐  ┌──────────────────┐   │
│  │ LVGL UI  │  │ 游戏核心  │  │   网络模块        │   │
│  │ 屏幕管理 │  │ 蛇逻辑   │  │ epoll非阻塞TCP    │   │
│  │ (Widgets)│  │ 碰撞检测 │  │ 消息序列化/反序列化│   │
│  └────┬─────┘  └────┬─────┘  └────────┬─────────┘   │
│       │              │                 │              │
│       └──────────────┼─────────────────┘              │
│                      │                                │
│            ┌─────────▼──────────┐                    │
│            │  消息队列 (mutex)   │                    │
│            │  线程安全的生产者-   │                    │
│            │  消费者队列         │                    │
│            └─────────┬──────────┘                    │
│                      │                                │
│       ┌──────────────┼──────────────┐                │
│       │              │              │                │
│  ┌────▼─────┐  ┌─────▼────┐  ┌─────▼─────┐         │
│  │ 主线程    │  │ 网络接收 │  │ 游戏逻辑   │         │
│  │ LVGL+UI  │  │ 线程     │  │ 定时器     │         │
│  └──────────┘  └──────────┘  └───────────┘         │
│                                                       │
│  ┌────────────────────────────┐                      │
│  │ 文件IO模块 (文本格式)       │                      │
│  │ accounts.txt / history.txt │                      │
│  └────────────────────────────┘                      │
└──────────────────────────────────────────────────────┘
```

**技术选型**:
- 渲染：LVGL Widgets（UI界面）+ LVGL Canvas（游戏画面）
- 网络：非阻塞TCP + epoll（服务端）/ select（客户端），自定义二进制协议
- 同步：线程安全消息队列（pthread mutex + cond）
- 存储：结构化二进制文件（带CRC32校验）

**代码量估算**: ~12 源文件, ~3500 LOC

**优势**:
- 模块化设计清晰，各模块独立可测试
- epoll（服务端）性能优于select，无FD数量限制，支持水平触发+边缘触发
- 消息队列解耦网络层和游戏层，线程安全优雅
- 文本/二进制混合文件格式可读性好又保证数据完整性
- LVGL Widgets做UI + Canvas做游戏，职责分明
- 客户端和服务端可共享网络协议和游戏逻辑代码
- 适合作为教学项目展示各种编程技术

**劣势**:
- 代码量中等，开发周期约5-7天
- 消息队列设计和线程同步需要仔细处理
- Canvas渲染在复杂场景下可能需要优化（已通过脏矩形优化解决）
- 客户端使用select()有FD数量限制（但4人场景足够），服务端epoll无此限制

**适用场景**: ⭐ 最适合本项目的需求，完美展示文件IO、并发编程、网络编程三大技术

---

### 3.3 方案C：完整功能型

```
┌──────────────────────────────────────────────────────┐
│                     客户端                            │
│                                                       │
│  ┌──────────┐  ┌──────────┐  ┌──────────────────┐   │
│  │ LVGL UI  │  │ SDL渲染  │  │   网络模块        │   │
│  │ 菜单/UI  │  │ 游戏画面 │  │ IOCP异步TCP      │   │
│  │ (Widgets)│  │ (GPU加速)│  │ 连接池管理       │   │
│  └──────────┘  └──────────┘  └──────────────────┘   │
│                                                       │
│  ┌──────────────────────────────────────────────┐    │
│  │         线程池 (Windows Thread Pool)           │    │
│  │  ┌──────┐ ┌──────┐ ┌──────┐ ┌──────┐        │    │
│  │  │Worker│ │Worker│ │Worker│ │Worker│ ...     │    │
│  │  └──────┘ └──────┘ └──────┘ └──────┘        │    │
│  └──────────────────────────────────────────────┘    │
│                                                       │
│  ┌────────────────────────────────────────────┐      │
│  │ 持久化层 (文件数据库引擎)                     │      │
│  │ B-Tree索引 / 事务支持 / 数据加密             │      │
│  └────────────────────────────────────────────┘      │
└──────────────────────────────────────────────────────┘
```

**技术选型**:
- 渲染：SDL直接渲染游戏画面（硬件加速）+ LVGL管理UI
- 网络：IOCP (Windows) / epoll (Linux) 异步模型
- 同步：线程池 + 无锁队列 + 原子操作
- 存储：自定义文件数据库引擎（B-Tree索引）

**代码量估算**: ~18 源文件, ~5000+ LOC

**优势**:
- 最高性能（SDL硬件加速渲染 + 异步IO）
- 最完善的架构（支持大规模在线）
- 学习价值最高（覆盖高级编程主题）
- 文件数据库引擎展示深度技术能力

**劣势**:
- 代码量最大，开发周期约10-14天
- 架构复杂度高，容易过度设计
- 调试难度大，多线程bug难以复现
- 对于贪吃蛇游戏来说过于重量级
- SDL直接渲染与LVGL渲染需要协调
- 学习曲线陡峭

**适用场景**: 商业化产品，大规模多人在线游戏，对性能有极致要求

---

### 3.4 三方案对比总结

| 维度 | 方案A 轻量简洁 | 方案B 均衡模块 ★ | 方案C 完整功能 |
|------|:---:|:---:|:---:|
| 开发周期 | 3-4天 | 5-7天 | 10-14天 |
| 代码量 | ~2000 LOC | ~3500 LOC | ~5000+ LOC |
| 源文件数 | ~8 | ~12 | ~18 |
| 模块化程度 | ★★☆ | ★★★ | ★★★ |
| 可扩展性 | ★★☆ | ★★★ | ★★★ |
| 性能 | ★★☆ | ★★★ | ★★★ |
| 调试难度 | ★☆☆ (简单) | ★★☆ (中等) | ★★★ (困难) |
| 学习价值 | ★★☆ | ★★★ | ★★★ |
| 过度设计风险 | 无 | 低 | 高 |
| 文件IO技术 | 基础 | 良好 | 深度 |
| 并发编程技术 | 基础 | 良好 | 深度 |
| 网络编程技术 | 基础 | 良好 | 深度 |
| **推荐度** | ★★☆ | ★★★ | ★★☆ |

---

## 4. 推荐方案详细设计

> **推荐方案B（均衡模块型）**，理由如下：
> 1. 完美覆盖三大技术要求（文件IO、并发编程、网络编程）
> 2. 模块化设计清晰，每个模块职责单一
> 3. 线程安全的消息队列设计是并发编程的经典案例
> 4. 客户端/服务端代码共享，减少重复开发
> 5. 代码量适中，不会过度设计也不会过于简陋

---

## 5. 模块设计

### 5.1 模块总览

```
                     ┌──────────────┐
                     │  snake_main  │  ← 入口 & 协调
                     └──────┬───────┘
                            │
        ┌───────┬───────┬───┴───┬───────┬───────┐
        │       │       │       │       │       │
   ┌────▼──┐ ┌──▼──┐ ┌─▼───┐ ┌─▼───┐ ┌─▼────┐┌─▼─────┐
   │game   │ │game │ │input │ │net-  │ │file  ││ui     │
   │_core  │ │_ren-│ │_hand-│ │work  │ │_io   ││_screens│
   │       │ │der  │ │ler   │ │      │ │      ││       │
   └───────┘ └─────┘ └──────┘ └──────┘ └──────┘└───────┘
   蛇逻辑    渲染    按键处理  网络通信  文件存储  UI界面
```

### 5.2 Game Core（游戏核心模块）

**文件**: `game_core.h` / `game_core.c`

**职责**: 纯C逻辑，不依赖LVGL，可在客户端和服务端共享

```c
// 核心数据结构
typedef struct {
    int32_t x, y;          // 网格坐标
} point_t;

typedef struct {
    point_t segments[256]; // 蛇身段（最大256段）
    uint16_t length;       // 当前长度
    uint8_t  dir;          // 当前方向 (0=UP, 1=RIGHT, 2=DOWN, 3=LEFT)
    uint8_t  player_id;    // 玩家ID
    uint32_t score;        // 得分
    bool     alive;        // 是否存活
} snake_t;

typedef struct {
    point_t  food;         // 食物位置
    uint32_t food_value;   // 食物分值
} food_t;

typedef struct {
    uint8_t  width;        // 网格宽度 (如 40)
    uint8_t  height;       // 网格高度 (如 30)
    snake_t  snakes[4];    // 最多4条蛇（4人联机）
    uint8_t  snake_count;
    food_t   food;
    uint32_t tick;         // 游戏回合数
} game_state_t;

// 核心API
void     game_init(game_state_t* state, uint8_t w, uint8_t h);
void     game_spawn_snake(game_state_t* state, uint8_t player_id);
void     game_set_direction(snake_t* snake, uint8_t new_dir);
bool     game_tick(game_state_t* state);       // 返回false表示游戏结束
void     game_spawn_food(game_state_t* state);
bool     game_check_collision(snake_t* snake, game_state_t* state);
void     game_grow_snake(snake_t* snake);
uint32_t game_get_score(const snake_t* snake);
```

**关键技术**:
- 环形缓冲区存储蛇身段，避免频繁内存分配
- 碰撞检测：网格遍历 O(n×m)
- 食物随机生成：排除蛇身占用的格子
- 禁止反向移动（不能从RIGHT直接变LEFT）

### 5.3 Game Render（游戏渲染模块）

**文件**: `game_render.h` / `game_render.c`

**职责**: 将游戏状态渲染到LVGL Canvas

```c
// 渲染配置
typedef struct {
    lv_color_t bg_color;       // 背景色
    lv_color_t snake_colors[4];// 每条蛇的颜色（4人）
    lv_color_t food_color;     // 食物颜色
    lv_color_t grid_color;     // 网格线颜色
    uint16_t    cell_size;     // 每格像素大小 (如 15px)
    bool        show_grid;     // 是否显示网格线
} render_config_t;

// 渲染API
void render_init(lv_obj_t* parent, render_config_t* cfg);
void render_game(lv_obj_t* canvas, const game_state_t* state);
void render_snake(lv_obj_t* canvas, const snake_t* snake, lv_color_t color);
void render_food(lv_obj_t* canvas, const food_t* food, lv_color_t color);
void render_grid(lv_obj_t* canvas, uint8_t w, uint8_t h, lv_color_t color);
```

**Canvas配置**:
- Canvas尺寸: `grid_width × cell_size` × `grid_height × cell_size`
- 例如：40×30网格，cell_size=15 → Canvas 600×450
- 使用 `lv_canvas_set_buffer()` 分配缓冲区

**脏矩形优化（Dirty-Rect）**:
- 维护一个 `dirty_cells[64][64]` 标记数组
- 每个游戏tick只标记变化的格子（蛇头前进+1，蛇尾缩回-1，食物变化）
- 典型蛇速下每tick仅2-4个格子变化
- 使用 `lv_canvas_init_layer()` + `lv_draw_rect()` 批量填充矩形
- 性能对比：全量重绘600格 → 增量只绘4格，渲染负载降低99%

### 5.4 Input Handler（输入处理模块）

**文件**: `input_handler.h` / `input_handler.c`

**职责**: 扩展键盘输入，支持WASD + 方向键双控制

**关键问题**：现有 `keycode_to_ctrl_key()` 不处理WASD

**解决方案**：添加自定义SDL事件处理

```c
// 自定义键盘事件回调
typedef enum {
    KEY_UP    = 0,
    KEY_RIGHT = 1,
    KEY_DOWN  = 2,
    KEY_LEFT  = 3,
    KEY_NONE  = 0xFF
} direction_key_t;

typedef void (*key_callback_t)(direction_key_t key);

// 在SDL事件循环中添加WASD处理
// 方案1: 扩展 lv_sdl_keyboard.c 的 keycode_to_ctrl_key()
//         添加 SDLK_w→LV_KEY_UP, SDLK_a→LV_KEY_LEFT 等
//         ❌ 缺点: 修改LVGL源码，升级困难

// 方案2: 在main.c的while循环中，SDL_PollEvent后额外判断WASD
//         ❌ 缺点: SDL事件已由sdl_event_handler消费

// 方案3: ★ 自定义LVGL indev读取回调，注册第二个键盘设备
//         在mycode中创建snake_keyboard indev
//         ✅ 不修改LVGL源码，干净优雅

// 推荐方案3的实现:
lv_indev_t* snake_input_create(void);
void snake_input_set_callback(key_callback_t cb);
```

**实现细节**:
- 创建独立的LVGL输入设备，类型为 `LV_INDEV_TYPE_KEYPAD`
- 在 `sdl_event_handler` 的定时器中额外检查WASD键状态
- 或者利用SDL的 `SDL_GetKeyboardState()` 主动轮询

### 5.5 Network（网络通信模块）

**文件**: `network.h` / `network_client.c` / `network_server.c`

**职责**: TCP客户端/服务端通信。**服务端使用epoll，客户端使用select**。

**架构差异**:

|  | 客户端 (Windows) | 服务端 (Ubuntu/阿里云) |
|------|------|------|
| IO模型 | `select()` | **`epoll`** (Linux) |
| 最大连接 | 1个（连服务器） | 4个客户端 |
| 最大FD数 | FD_SETSIZE(64) | 无限制 |
| 触发模式 | 水平触发(LT) | 边缘触发(ET) + 非阻塞 |

```c
// ===================== 公共消息结构 =====================
typedef enum {
    MSG_LOGIN_REQ = 0x01,    MSG_LOGIN_RESP,
    MSG_REGISTER_REQ,        MSG_REGISTER_RESP,
    MSG_GAME_STATE,          MSG_DIRECTION,
    MSG_SNAKE_SPAWN,         MSG_SNAKE_DEATH,
    MSG_FOOD_EATEN,          MSG_SCORE_UPDATE,
    MSG_HEARTBEAT,           MSG_DISCONNECT,
} msg_type_t;

typedef struct {
    uint8_t  magic[2];       // 0x53 0x4E ("SN")
    uint8_t  version;        // 协议版本
    uint8_t  type;           // 消息类型
    uint16_t payload_len;    // 数据体长度
    uint8_t  data[512];      // 数据体
} __attribute__((packed)) message_t;

// ===================== 客户端API (Windows) =====================
int  client_connect(const char* server_ip, uint16_t port);
void client_disconnect(int sock);
int  client_send(int sock, const message_t* msg);
int  client_recv(int sock, message_t* msg);          // 非阻塞, select轮询
bool client_is_connected(int sock);

// ===================== 服务端API (Linux + epoll) =====================
typedef struct {
    int                epoll_fd;        // epoll实例句柄
    int                listen_fd;       // 监听socket
    struct epoll_event events[16];      // epoll事件数组
    int                client_fds[4];   // 客户端socket (最多4个)
    int                client_count;
    game_state_t       world;           // 权威游戏状态
} server_t;

int  server_init(server_t* s, uint16_t port);       // 创建socket + epoll + bind + listen
void server_run(server_t* s);                        // epoll_wait事件循环（阻塞运行）
void server_broadcast(server_t* s, const message_t* msg);
void server_send_to(server_t* s, int client_idx, const message_t* msg);
void server_close(server_t* s);
```

**epoll 服务端核心逻辑**:
```c
void server_run(server_t* s) {
    struct epoll_event ev, events[16];
    
    while (1) {
        // epoll_wait: 超时时间 = 距下一个游戏tick的剩余时间
        int nfds = epoll_wait(s->epoll_fd, events, 16, tick_remain_ms);
        
        for (int i = 0; i < nfds; i++) {
            int fd = events[i].data.fd;
            
            if (fd == s->listen_fd) {
                // 新连接
                int client_fd = accept(s->listen_fd, NULL, NULL);
                set_nonblocking(client_fd);     // 必须设为非阻塞 (ET模式)
                
                ev.events = EPOLLIN | EPOLLET;  // 边缘触发
                ev.data.fd = client_fd;
                epoll_ctl(s->epoll_fd, EPOLL_CTL_ADD, client_fd, &ev);
                
                s->client_fds[s->client_count++] = client_fd;
                
            } else if (events[i].events & EPOLLIN) {
                // 客户端数据到达
                handle_client_data(s, fd);
            }
        }
        
        // 定时游戏tick (基于壁钟)
        if (time_for_tick()) {
            game_tick(&s->world);
            broadcast_game_state(s);
        }
    }
}
```

**协议特点**:
- 固定魔数头(0x534E) + 版本号 + 类型 + 可变数据体
- 消息类型明确，便于扩展
- `__attribute__((packed))` 确保结构体紧凑
- 心跳机制检测断线（每5秒）
- 服务端边缘触发(ET)模式，确保高性能事件处理

### 5.6 File IO（文件存储模块）

**文件**: `file_io.h` / `file_io.c`

**职责**: 用户账户、密码、历史记录的持久化

**不使用数据库，全部使用文件存储**

```c
// 用户账户结构
typedef struct {
    char username[32];
    char password_hash[64];  // SHA256哈希
    char salt[16];           // 盐值
    uint32_t register_time;  // Unix时间戳
    uint32_t total_games;
    uint32_t total_score;
    uint32_t highest_score;
} user_account_t;

// 游戏历史记录
typedef struct {
    char username[32];
    uint32_t timestamp;
    uint32_t score;
    uint16_t snake_length;
    uint8_t  player_count;   // 对战人数
    uint16_t duration_sec;   // 游戏时长
} game_record_t;

// API
// 账户管理
bool     file_account_exists(const char* username);
bool     file_account_register(const char* username, const char* password);
bool     file_account_login(const char* username, const char* password);
bool     file_account_update_stats(const char* username, uint32_t score, bool is_win);

// 历史记录
bool     file_history_add(const game_record_t* record);
int      file_history_get_top(uint32_t top_n, game_record_t* out_records);
int      file_history_get_by_user(const char* username, game_record_t* out_records, int max);

// 配置管理
bool     file_config_load(const char* filename);
bool     file_config_save(const char* filename);
const char* file_config_get(const char* key);
void     file_config_set(const char* key, const char* value);

// 密码工具
void     crypto_hash_password(const char* password, const char* salt, char* out_hash);
void     crypto_generate_salt(char* out_salt);
```

### 5.7 UI Screens（界面模块）

**文件**: `ui_screens.h` / `ui_screens.c`

**职责**: LVGL界面管理，包含所有游戏界面

```
屏幕流转:
┌──────────┐    ┌──────────┐    ┌──────────┐    ┌───────────┐
│ 登录界面  │───→│ 大厅界面  │───→│ 游戏界面  │───→│ 结算界面   │
│ (Login)  │    │ (Lobby)  │    │ (Game)   │    │ (GameOver)│
└──────────┘    └──────────┘    └──────────┘    └───────────┘
      │               │                                 │
      └─── 注册界面 ───┘                                 │
          (Register)                                     │
                                                  ┌──────┴──────┐
                                                  ↓             ↓
                                            ┌────────┐   ┌──────────┐
                                            │ 排行榜  │   │ 返回大厅  │
                                            │(Ranking)│   │          │
                                            └────────┘   └──────────┘
```

**各屏幕职责**:

| 屏幕 | LVGL组件 | 功能 |
|------|---------|------|
| Login | Textarea×2, Button×2, Label | 用户名/密码输入，登录/注册 |
| Register | Textarea×3, Button×1 | 注册新账户 |
| Lobby | Button×3, Label×2 | 单人模式/多人模式/排行榜 |
| Game | Canvas, Label×4 | 游戏画面 + 实时分数显示 |
| GameOver | Label×3, Button×2 | 结算信息，重新开始/返回大厅 |
| Ranking | Table/List | Top10排行榜 |

---

## 6. 线程模型

### 6.1 客户端线程架构（Windows）

```
┌─────────────────────────────────────────────────────────┐
│                    客户端进程 (Windows)                   │
│                                                          │
│  ┌──────────────────────────────────────────────────┐   │
│  │              主线程 (Main Thread)                  │   │
│  │                                                    │   │
│  │  while(1) {                                        │   │
│  │    lv_timer_handler();                             │   │
│  │    usleep(10 * 1000);                             │   │
│  │  }                                                 │   │
│  │                                                    │   │
│  │  LVGL内部定时器:                                    │   │
│  │  ├── game_timer (每150ms) : 游戏逻辑tick            │   │
│  │  ├── render_timer (每33ms) : 画面重绘               │   │
│  │  └── network_poll (每50ms) : 轮询消息队列           │   │
│  └───────────────────┬──────────────────────────────┘   │
│                      │                                   │
│           线程安全消息队列                               │
│           (lv_mutex_t + lv_thread_sync_t)               │
│                      │                                   │
│  ┌───────────────────┴──────────────────────────────┐   │
│  │           网络线程 (Network Thread) - select()    │   │
│  │                                                    │   │
│  │  while(connected) {                                │   │
│  │    fd_set readfds;                                 │   │
│  │    select(sock+1, &readfds, NULL, NULL, &tv_50ms);│   │
│  │    // 可读 → recv → 解析消息 → 放入接收队列         │   │
│  │    // 发送队列有数据 → send到服务器                  │   │
│  │  }                                                 │   │
│  └──────────────────────────────────────────────────┘   │
│                                                          │
│  ┌──────────────────────────────────────────────────┐   │
│  │              文件IO (同步，按需调用)                │   │
│  │  - 登录/注册时 在主线程中调用                       │   │
│  │  - 游戏结束时 在主线程中保存记录                     │   │
│  └──────────────────────────────────────────────────┘   │
└─────────────────────────────────────────────────────────┘
```

### 6.1b 服务端架构（Linux/阿里云）

```
┌─────────────────────────────────────────────────────────┐
│                   服务端进程 (Ubuntu)                     │
│                                                          │
│  单线程 epoll 事件循环 (无需多线程):                       │
│                                                          │
│  server_run():                                           │
│  while(1) {                                              │
│    // epoll_wait 监听 listen_fd + 所有 client_fd        │
│    nfds = epoll_wait(epoll_fd, events, 16, tick_remain);│
│                                                          │
│    for each ready fd:                                    │
│      if (fd == listen_fd):                               │
│        accept() → set_nonblocking() → epoll_ctl(ADD,ET) │
│      else:                                               │
│        recv() 循环读取直到 EAGAIN (ET模式)               │
│        → 解析消息 → 处理玩家输入                          │
│                                                          │
│    if (距上次tick > 150ms):                               │
│      game_tick(&world);          // 权威游戏逻辑         │
│      broadcast_game_state();     // 广播到所有客户端     │
│  }                                                        │
│                                                          │
│  优势: 单线程事件驱动，无锁竞争，4连接场景简单高效         │
└─────────────────────────────────────────────────────────┘
```

### 6.2 消息队列设计

使用 LVGL 的 OS 抽象层（`lv_mutex_t` + `lv_thread_sync_t`）实现线程安全队列：

```c
#define MSG_QUEUE_SIZE 256

// 线程安全的环形缓冲区消息队列
typedef struct {
    message_t buffer[MSG_QUEUE_SIZE];
    int       head;              // 写入位置
    int       tail;              // 读取位置
    int       count;             // 当前消息数
    lv_mutex_t mutex;            // LVGL包装的pthread_mutex_t
    lv_thread_sync_t sync;       // LVGL包装的pthread_cond_t (数据就绪信号)
    bool      shutdown;
} msg_queue_t;

// API
void msg_queue_init(msg_queue_t* q);
void msg_queue_push(msg_queue_t* q, const message_t* msg);      // 阻塞直到有空间
bool msg_queue_try_push(msg_queue_t* q, const message_t* msg);  // 非阻塞
bool msg_queue_pop(msg_queue_t* q, message_t* out_msg);         // 阻塞直到有数据
bool msg_queue_try_pop(msg_queue_t* q, message_t* out_msg);     // 非阻塞，用于主线程轮询
void msg_queue_destroy(msg_queue_t* q);
```

**关键线程安全规则**:
- 网络线程调用 `lv_lock()` 保护队列操作 → push消息到incoming队列
- 主线程(LVGL)无需手动加锁 → 在 `lv_timer_handler()` 上下文中pop消息
- 网络线程**禁止**直接调用LVGL widget API（创建对象、修改文本等）
- 所有跨线程数据交换只通过消息队列

### 6.3 主线程处理流程

```c
// LVGL定时器中处理网络消息
static void game_timer_cb(lv_timer_t* timer) {
    game_state_t* state = (game_state_t*)timer->user_data;

    // 1. 处理网络消息队列（非阻塞）
    message_t msg;
    while (msg_queue_try_pop(&recv_queue, &msg)) {
        handle_network_message(state, &msg);
    }

    // 2. 执行游戏逻辑
    game_tick(state);

    // 3. 发送本地状态到网络（如果有变更）
    if (state_changed) {
        message_t out_msg = build_state_message(state);
        msg_queue_try_push(&send_queue, &out_msg);
    }

    // 4. 触发重绘
    lv_obj_invalidate(game_canvas);
}
```

---

## 7. 数据流设计

### 7.1 登录流程

```
用户输入账号密码
      │
      ▼
┌──────────────┐     ┌──────────────┐     ┌──────────────┐
│  UI Screen   │────→│   File IO    │────→│ accounts.dat │
│  读取输入     │     │  验证密码     │     │  查找用户     │
└──────────────┘     └──────┬───────┘     └──────────────┘
                            │
                    ┌───────▼───────┐
                    │  验证结果      │
                    │  成功 / 失败   │
                    └───────┬───────┘
                            │
              ┌─────────────┼─────────────┐
              ▼             │             ▼
        ┌──────────┐        │       ┌──────────┐
        │ 进入大厅  │        │       │ 提示错误  │
        │ 发起联网  │        │       │ 重新输入  │
        └──────────┘        │       └──────────┘
                             │
                   (登录成功时)
                   ┌─────────▼─────────┐
                   │  Network Thread   │
                   │  连接游戏服务器     │
                   └───────────────────┘
```

### 7.2 游戏对战流程（4人联机，服务端epoll模型）

```
┌──────────┐  ┌──────────┐  ┌──────────────────────┐  ┌──────────┐  ┌──────────┐
│ 客户端A   │  │ 客户端B   │  │  服务器 (阿里云Ubuntu) │  │ 客户端C   │  │ 客户端D   │
│ Player1  │  │ Player2  │  │  epoll 单线程事件循环  │  │ Player3  │  │ Player4  │
└────┬─────┘  └────┬─────┘  └──────────┬───────────┘  └────┬─────┘  └────┬─────┘
     │              │                  │                    │              │
     │──DIRECTION──→│                  │                    │              │
     │              │──DIRECTION──────→│                    │              │
     │              │                  │←──DIRECTION────────│──────────────│──→
     │              │                  │                    │              │
     │              │     epoll_wait() 返回, 处理所有输入     │              │
     │              │     运行权威 game_tick()               │              │
     │              │     broadcast_game_state()             │              │
     │              │                  │                    │              │
     │←─GAME_STATE──│←─GAME_STATE─────│────GAME_STATE─────→│──GAME_STATE─→│
     │              │                  │                    │              │
     │              │     每150ms一次tick, 全量状态同步       │              │
      │                       │   碰撞检测、食物生成   │
      │                       │                       │
      │ ←── MSG_GAME_STATE ── │ ── MSG_GAME_STATE ──→│
      │   (全量状态同步)       │   (全量状态同步)       │
      │                       │                       │
      │  客户端渲染            │                       │
      │  本地预测 + 插值       │                       │
      │                       │                       │
      │ ── MSG_FOOD_EATEN ─→ │                       │
      │                       │ ←── MSG_SNAKE_DEATH  │
      │                       │                       │
      │ ←── MSG_SCORE_UPDATE │ ── MSG_SCORE_UPDATE →│
      │                       │                       │
      ▼                       ▼                       ▼
```

**服务端权威模型（epoll单线程）**:
- 服务端维护权威游戏状态（4条蛇 + 1个食物 + 40×30网格）
- 客户端发送方向变更 → 服务端epoll接收 → 累积到下次tick
- 每150ms: game_tick()执行 → broadcast_game_state()全量广播给所有客户端
- 客户端本地乐观预测 + 服务端状态校正
- 心跳包每5秒检测，30秒无心跳则踢出并通知其他玩家
- epoll单线程事件驱动，无锁竞争，4连接场景简单高效

### 7.3 游戏Tick时序

```
时间轴 (150ms per tick):
─────┬───────┬───────┬───────┬───────→
     │ Tick1 │ Tick2 │ Tick3 │ ...
     │       │       │       │
     ▼       ▼       ▼       ▼
  ┌──────┐┌──────┐┌──────┐┌──────┐
  │读取   ││移动   ││碰撞   ││渲染   │
  │方向键 ││所有蛇 ││检测   ││画面   │
  │+网络  ││一格   ││+食物  ││+分数  │
  │消息   ││       ││判断   ││更新   │
  └──────┘└──────┘└──────┘└──────┘
```

---

## 8. 网络协议设计

### 8.1 消息格式

```
┌─────────┬───────────┬───────────┬─────────────────────┐
│  type   │ player_id │  length   │       data          │
│ 1 byte  │  1 byte   │  2 bytes  │   0 ~ 512 bytes     │
├─────────┼───────────┼───────────┼─────────────────────┤
│ 消息类型 │  发送者ID  │ 数据长度   │  可变长数据体        │
└─────────┴───────────┴───────────┴─────────────────────┘

总头部：4 bytes
最大消息：516 bytes
```

### 8.2 消息类型详表

| 类型 | 值 | 方向 | 数据体 | 说明 |
|------|----|------|--------|------|
| MSG_LOGIN_REQ | 0x01 | C→S | username[32] + password_hash[64] | 登录 |
| MSG_LOGIN_RESP | 0x02 | S→C | success[1] + player_id[1] + msg[] | 登录结果 |
| MSG_REGISTER_REQ | 0x03 | C→S | username[32] + password_hash[64] | 注册 |
| MSG_REGISTER_RESP | 0x04 | S→C | success[1] + msg[] | 注册结果 |
| MSG_GAME_STATE | 0x05 | S→C | 序列化的game_state_t | 全量状态 |
| MSG_DIRECTION | 0x06 | C→S | direction[1] | 方向变更 |
| MSG_SNAKE_SPAWN | 0x07 | S→C | player_id[1] + length[2] | 新蛇出现 |
| MSG_SNAKE_DEATH | 0x08 | S→C | player_id[1] + reason[1] | 蛇死亡 |
| MSG_FOOD_EATEN | 0x09 | S→C | player_id[1] + new_score[4] | 食物被吃 |
| MSG_SCORE_UPDATE | 0x0A | S→C | scores[N×8] | 分数更新 |
| MSG_HEARTBEAT | 0x0B | 双向 | timestamp[4] | 心跳 |
| MSG_DISCONNECT | 0x0C | 双向 | reason[1] | 断开 |

### 8.3 服务端端口

- **TCP 8848**: 游戏通信端口（阿里云安全组需开放此端口，服务端监听 `0.0.0.0:8848`）

### 8.4 发送缓冲区策略

```
客户端发送队列:
┌────┬────┬────┬────┬────┐   ← 环形缓冲区(16条消息)
│ M1 │ M2 │ M3 │    │    │
└────┴────┴────┴────┴────┘
  ↑head          ↑tail

网络线程定期(每50ms)检查发送队列:
  while (msg_queue_try_pop(&send_queue, &msg)) {
      send(sock, &msg, sizeof(msg), 0);
  }
```

---

## 9. 文件格式设计

### 9.1 账户文件 (`accounts.dat`)

**格式**: 固定大小二进制记录文件（带CRC32校验）

```
文件布局:
┌──────────────────────────────────────────────────┐
│ Offset 0: 文件头 (32 bytes)                       │
│   [0-1]   Magic: 0x4143 ("AC")                  │
│   [2]     Version: 1                             │
│   [3]     Reserved                               │
│   [4-7]   Record count (uint32_t)                │
│   [8-11]  Next user_id (uint32_t)                │
│   [12-31] Reserved                               │
├──────────────────────────────────────────────────┤
│ Offset 32: Record 0 (80 bytes)                   │
│   username[32], password_hash[32],               │
│   user_id[4], created_at[4], last_login[4],      │
│   total_games[4], total_score[4],                │
│   highest_score[4], flags[1], reserved[15]       │
├──────────────────────────────────────────────────┤
│ Offset 112: Record 1 (80 bytes)                  │
│   ...                                            │
├──────────────────────────────────────────────────┤
│ 文件末尾4字节: CRC32 of entire file (不含自身)     │
└──────────────────────────────────────────────────┘
```

每条记录80字节，使用 `__attribute__((packed))` 确保结构体紧凑且跨平台一致。
文件最大支持约65,000条记录（~5MB），对于学习项目完全足够。

**编译时验证**:
```c
_Static_assert(sizeof(account_record_t) == 80, "account_record_t size mismatch");
```

**密码存储**:
- 使用 SHA256(password + salt) 哈希存储
- 不在文件中存储明文密码
- 盐值随机生成，每用户独立
- SHA256实现：使用公共域 `sha256.c`（约200行纯C代码，无依赖）
- 登录流程：接收密码 → 加盐哈希 → 与存储的hash比对

### 9.2 历史记录文件 (`history.dat`)

**格式**: 追加式二进制日志文件

```
文件布局:
┌──────────────────────────────────────────────────┐
│ Offset 0: 文件头 (32 bytes)                       │
│   [0-1]   Magic: 0x4849 ("HI")                  │
│   [2]     Version: 1                             │
│   [4-7]   Record count (uint32_t)                │
│   [8-11]  Next game_id (uint32_t)                │
├──────────────────────────────────────────────────┤
│ Offset 32: History Record (64 bytes each)         │
│   game_id[4], timestamp[4], player_count[1]      │
│   player_ids[16], scores[16],                    │
│   duration[1], winner[1], map_size[2],           │
│   reserved[14]                                   │
├──────────────────────────────────────────────────┤
│ 文件末尾4字节: CRC32                              │
└──────────────────────────────────────────────────┘
```

每条记录64字节。追加操作：seek到CRC32之前 → 写入记录 → 更新header → 重写CRC32。

### 9.3 配置文件 (`config.ini`)

```ini
[network]
server_ip = 127.0.0.1
server_ip = 47.xx.xx.xx        # 替换为阿里云公网IP
server_port = 8848               # 阿里云安全组需开放此TCP端口

[player]
player_name = Player1
preferred_color = 0

[game]
grid_width = 40
grid_height = 30
tick_interval_ms = 150

[controls]
key_up = W
key_down = S
key_left = A
key_right = D
alt_up = UP
alt_down = DOWN
alt_left = LEFT
alt_right = RIGHT

[render]
show_grid = true
cell_size = 15
fullscreen = false
```

### 9.4 文件操作注意事项

- 所有文件操作使用标准C库 `fopen/fread/fwrite/fclose`
- 登录/注册时读取文件，使用互斥锁防止并发写入
- 文件损坏时自动创建新文件（带备份）
- 文件路径从可执行文件同目录读取（可移植性）

---

## 10. 文件目录结构

```
lv_port_pc_eclipse-release-v9.2/
│
├── mycode/                          ← ★ 所有自定义代码
│   ├── test.c                       ← (已有，保留或删除)
│   └── snake_game/                  ← ★ 贪吃蛇游戏模块
│       ├── snake_main.h             ← 游戏入口，初始化与协调
│       ├── snake_main.c
│       ├── game_core.h              ← 游戏核心逻辑
│       ├── game_core.c
│       ├── game_render.h            ← 游戏渲染 (LVGL Canvas)
│       ├── game_render.c
│       ├── input_handler.h          ← 自定义输入处理 (WASD)
│       ├── input_handler.c
│       ├── network.h                ← 网络通信模块
│       ├── network.c
│       │   ├── snake_server.h       ← (可选) 服务端逻辑
│       │   └── snake_server.c
│       ├── file_io.h                ← 文件IO模块
│       ├── file_io.c
│       ├── ui_screens.h             ← LVGL UI界面管理
│       ├── ui_screens.c
│       ├── msg_queue.h              ← 线程安全消息队列
│       ├── msg_queue.c
│       └── game_config.h            ← 全局配置常量
│
├── main.c                           ← (修改) 添加蛇游戏入口
├── lv_conf.h                        ← (可能修改) 调整配置
├── CMakeLists.txt                   ← (无需修改，自动包含mycode)
│
├── lvgl/                            ← LVGL库 (不修改)
├── build/                           ← 构建输出
└── bin/                             ← 可执行文件
    ├── main.exe
    ├── SDL2.dll
    ├── accounts.dat                 ← (运行时生成) 账户文件
    ├── history.dat                  ← (运行时生成) 历史记录
    └── config.ini                   ← (运行时生成) 配置文件
```

---

## 11. 关键技术决策

### 11.1 WASD按键实现方案

| 方案 | 描述 | 优点 | 缺点 | 选择 |
|------|------|------|------|:---:|
| 修改`lv_sdl_keyboard.c` | 在`keycode_to_ctrl_key()`中添加WASD | 简单直接 | 修改LVGL源码 | ❌ |
| 自定义SDL事件处理 | 在`main.c`的while循环中直接调用`SDL_PollEvent` | 完全控制 | 与现有事件处理冲突 | ❌ |
| **创建独立LVGL indev** | 在`mycode/`中注册新键盘设备，处理WASD | 不修改LVGL源码，干净解耦 | 需要理解LVGL indev机制 | ✅ |

### 11.2 游戏循环集成方案

| 方案 | 描述 | 选择 |
|------|------|:---:|
| 独立游戏线程 | 游戏逻辑在独立线程，互斥锁访问LVGL | ❌ (LVGL非线程安全) |
| **LVGL定时器** | 使用`lv_timer_create()`注册游戏tick回调 | ✅ |
| SDL定时器 | 使用`SDL_AddTimer()`触发游戏tick | ❌ (多线程复杂) |

### 11.3 渲染方案

| 方案 | 描述 | 选择 |
|------|------|:---:|
| LVGL Widgets | 每个蛇段是lv_obj | ❌ (对象过多，性能差) |
| **LVGL Canvas** | 在Canvas上绘制像素 | ✅ (灵活高效) |
| SDL Texture | 直接操作SDL纹理 | ❌ (与LVGL分离复杂) |

### 11.4 网络IO模型

| 方案 | 客户端(Windows) | 服务端(Linux) | 选择 |
|------|--------|--------|:---:|
| 阻塞Socket | 简单但卡线程 | 无法多客户端 | ❌ |
| **select() / epoll** | select()非阻塞 | **epoll**边缘触发 | ✅ |
| IOCP | Windows最优 | 不适用 | ❌ |

**选择理由**:
- 客户端(Windows): 单连接场景，select()足够简单
- 服务端(Ubuntu): epoll专为Linux设计，O(1)事件分发，无FD数量限制
- epoll边缘触发(ET)模式确保高性能：仅在缓冲区状态变化时通知
- 4人联机场景，epoll_wait每150ms返回，轻松的负载

### 11.5 密码存储方案

| 方案 | 安全性 | 复杂度 | 选择 |
|------|--------|--------|:---:|
| 明文存储 | 无 | 最低 | ❌ |
| **SHA256 + Salt** | 中等 | 低 | ✅ |
| bcrypt/scrypt | 高 | 中等 | 备选 |

---

## 12. 实施路线图

### 阶段1: 基础搭建 (1-2天)
- [ ] 搭建 `mycode/snake_game/` 目录结构
- [ ] 实现 `game_core` 模块 (纯C，可单元测试)
- [ ] 实现 `game_render` 模块 (LVGL Canvas渲染)
- [ ] 实现 `input_handler` 模块 (WASD支持)
- [ ] 修改 `main.c` 集成蛇游戏入口
- [ ] **验证**: 单人本地贪吃蛇可玩 (WASD + 箭头键控制)

### 阶段2: 文件IO (1天)
- [ ] 实现 `file_io` 模块 (账户注册/登录/历史记录)
- [ ] 实现密码哈希 (SHA256 + Salt)
- [ ] 实现配置文件读写
- [ ] **验证**: 可注册账号、登录、查看历史记录

### 阶段3: UI界面 (1-2天)
- [ ] 实现 `ui_screens` 模块
- [ ] 登录界面 (Textarea + Button)
- [ ] 注册界面
- [ ] 大厅界面 (单选/多人/排行榜)
- [ ] 游戏界面 (Canvas + 分数Label)
- [ ] 结算界面 (分数 + 返回)
- [ ] 排行榜界面 (历史Top10列表)
- [ ] **验证**: 完整UI流程可走通

### 阶段4: 网络通信 (2-3天)
- [ ] 实现 `msg_queue` 模块 (线程安全队列)
- [ ] 实现 `network` 客户端
- [ ] 实现 `network` 服务端 (snake_server.c)
- [ ] 定义网络协议消息
- [ ] 实现服务端游戏逻辑 (权威服务器)
- [ ] 实现客户端-服务端状态同步
- [ ] 实现心跳机制和断线重连
- [ ] **验证**: 两人局域网对战

### 阶段5: 集成联调 (1天)
- [ ] 全部模块集成测试
- [ ] 多人在线对战测试
- [ ] 异常情况处理 (断线、崩溃恢复)
- [ ] 性能优化 (帧率、网络延迟)
- [ ] 部署服务端到阿里云
- [ ] **验证**: 完整游戏体验，多人在线游玩

### 阶段6: 文档交付 (0.5天)
- [ ] 代码注释完善
- [ ] 编译说明
- [ ] 使用说明
- [ ] 技术总结文档

---

## 附录A: 依赖项

| 依赖 | 版本 | 用途 | 状态 |
|------|------|------|:---:|
| SDL2 | 2.x | 窗口、输入 | ✅ 已集成 |
| LVGL | 9.2.3-dev | UI框架 | ✅ 已集成 |
| pthread | winpthreads | 多线程 | ✅ CMake已链接 |
| m (math) | - | 数学函数 | ✅ CMake已链接 |
| ws2_32 | - | Windows Socket | ⚠️ 需要添加 |

## 附录B: CMakeLists.txt修改

需要添加 `ws2_32` 库（Windows Socket API）:

```cmake
# 在 target_link_libraries 中添加 ws2_32
target_link_libraries(main lvgl lvgl::examples lvgl::demos lvgl::thorvg 
    ${SDL2_LIBRARIES} m pthread ws2_32)
```

同时添加服务端独立构建目标（服务端不依赖LVGL/SDL2，纯控制台程序）：

```cmake
# 独立服务端可执行文件 (Linux/Ubuntu, 无需LVGL/SDL2)
add_executable(snake_server
    mycode/snake_game/server_main.c
    mycode/snake_game/game_core.c
    mycode/snake_game/network_server.c
    mycode/snake_game/file_io.c
    mycode/snake_game/sha256.c
)
target_compile_definitions(snake_server PRIVATE IS_SERVER_BUILD)
target_compile_options(snake_server PRIVATE -Wall -Wextra -O2)
# epoll是Linux内核系统调用，无需额外链接库
# 服务端仅需要 pthread (线程安全) 和 C标准库
target_link_libraries(snake_server pthread)
```

## 附录D: Windows Socket初始化

Windows要求在调用任何socket API之前初始化Winsock：

```c
#ifdef _WIN32
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
#endif
// ... socket操作 ...

#ifdef _WIN32
    WSACleanup();
#endif
```

## 附录E: 阿里云服务器部署（远程联机）

### 服务器要求
- 阿里云ECS实例（1核1GB即可满足4人贪吃蛇）
- OS: **Ubuntu 22.04 LTS** (必须，epoll需要Linux内核2.6+)
- 安全组开放TCP端口 **8848**（入方向，来源 0.0.0.0/0）

### 远程联机原理

```
任何Windows客户端 —→ 公网IP —→ 阿里云ECS(Ubuntu)
(select)           47.xx.xx.xx:8848   (epoll, 监听0.0.0.0:8848)
```

- 服务端监听 `0.0.0.0:8848`（所有网络接口），而非 `127.0.0.1`
- 客户端配置阿里云ECS的**公网IP**连接
- 阿里云安全组必须放行 `8848` 端口的入站TCP流量
- 建议绑定弹性公网IP（EIP），避免重启后IP变化

### 部署步骤
```bash
# === 在阿里云服务器上 (SSH连接) ===

# 1. 安装编译工具
sudo apt update
sudo apt install -y build-essential cmake gcc

# 2. 上传源代码到服务器
scp -r ./snake_server_source user@47.xx.xx.xx:/home/user/snake_server/

# 3. 编译服务端（不依赖LVGL/SDL2）
cd /home/user/snake_server
mkdir build_server && cd build_server
cmake .. -DBUILD_SERVER_ONLY=ON
make -j$(nproc)

# 4. 运行服务端（后台运行）
nohup ./bin/snake_server > server.log 2>&1 &

# 5. 验证监听
ss -tlnp | grep 8848
# 应显示: LISTEN 0.0.0.0:8848

# 6. 查看日志
tail -f server.log
```

### 服务端进程特性
- 纯控制台程序，**不依赖LVGL/SDL2**，仅链接 pthread 和 C 标准库
- 使用 **epoll边缘触发(ET)** 管理最多4个客户端连接
- 所有客户端socket设为非阻塞 + `EPOLLET` 模式
- 壁钟计时确保稳定的游戏tick率（默认150ms）
- `epoll_wait()` 超时动态计算 = `max(距下次tick剩余ms, 1)`
- 文本日志记录连接/断开/游戏事件
- 30秒无心跳自动踢出玩家

### 防火墙配置（阿里云控制台）
1. 登录阿里云控制台 → ECS → 安全组
2. 添加入方向规则:
   - 协议: TCP
   - 端口: 8848
   - 授权对象: 0.0.0.0/0
   - 描述: 贪吃蛇游戏服务端口

### 客户端连接配置
客户端 `config.ini` 中配置：
```ini
[network]
server_ip = 47.xx.xx.xx      # 阿里云ECS公网IP
server_port = 8848
```

## 附录C: 参考资料

- LVGL v9 文档: https://docs.lvgl.io/
- LVGL Canvas API: https://docs.lvgl.io/master/details/widgets/canvas.html
- LVGL Timer API: https://docs.lvgl.io/master/overview/timer.html
- SDL2 文档: https://wiki.libsdl.org/
- Beej's Socket指南: https://beej.us/guide/bgnet/
- epoll 手册: `man 7 epoll` (Linux)
- epoll 边缘触发详解: https://linux.die.net/man/7/epoll
- SHA256 C实现参考: https://github.com/B-Con/crypto-algorithms

---

> **文档版本**: v1.1 (修订)
> **变更记录**:
> - v1.0 (2026-07-29): 初始版本，三种方案对比
> - v1.1 (2026-07-29): 用户选择方案B，修改三个方面：
>   1. 服务端改为epoll（边缘触发ET模式）
>   2. 明确阿里云Ubuntu远程部署方案（公网IP + 安全组配置）
>   3. 最大联机数改为4人
> **下一步**: 开始阶段1实施（基础搭建 → 单人本地贪吃蛇可玩）
