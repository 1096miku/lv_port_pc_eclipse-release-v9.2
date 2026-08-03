# 6818 开发板客户端 — 编译与使用说明

> **适用**: S5P6818 开发板 (Linux, 800×480 电容触摸屏) 上运行贪吃蛇联机客户端
> **分支**: `feature/6818-linux-fb`
> **版本**: v1.0 (2026-08-03)
> **关联文档**: [PORTING-6818.md](PORTING-6818.md)（移植过程/设计）/ [TECH-SUMMARY.md](TECH-SUMMARY.md)（技术总结）/[CLAUDE.md](CLAUDE.md)（产品设计）

---

## 目录

1. [文件清单](#1-文件清单)
2. [编译说明](#2-编译说明)
3. [部署到开发板](#3-部署到开发板)
4. [运行](#4-运行)
5. [操作说明](#5-操作说明)
6. [联机配置](#6-联机配置)
7. [验证清单](#7-验证清单)
8. [常见问题 FAQ](#8-常见问题-faq)

---

## 1. 文件清单

开发板上完整运行需要以下文件：

| 文件 | 来源 | 说明 |
|------|------|------|
| `main` (或 `main_fb`) | 交叉编译产物 | ARM ELF 可执行文件 |
| `config.ini` | 复制 bin/ 下 | 服务器IP/端口、玩家名等配置 |
| `accounts.dat` | 首次运行自动生成 | 账户数据文件 |
| `history.dat` | 首次运行自动生成 | 游戏历史记录 |

> 二进制名建议直接命名为 `main`（源码默认入口 `main_fb`，拷贝时可改名）。

---

## 2. 编译说明

### 2.1 PC 版（Windows，回归用）

```bash
# 默认构建路径完全不变，BUILD_LINUX_FB=OFF
cd build && cmake --build . --target main
# 产物: bin/main.exe（需要 bin/SDL2.dll）
```

### 2.2 6818 交叉编译（WSL Ubuntu）

**环境**: WSL 中已安装 Buildroot 2016.11 / GCC 5.4.0 工具链
（`/usr/local/arm/5.4.0/usr/bin/arm-linux-gcc`）

**方式 A — CMake**（推荐，需 WSL 装有 cmake）：

```bash
cd /mnt/d/AAA_Game_XueXiBan/download/softwares/LVGL_9.2/lv_port_pc_eclipse-release-v9.2
mkdir -p build_arm && cd build_arm
cmake .. -DCMAKE_TOOLCHAIN_FILE=../cmake/arm-linux.toolchain.cmake \
         -DBUILD_LINUX_FB=ON -DCMAKE_BUILD_TYPE=Release
make -j4
file ../bin/main    # 应输出 "ELF 32-bit LSB executable, ARM"
```

**方式 B — 手动编译**（无 cmake 环境，已实际验证）：

```bash
export PATH=/usr/local/arm/5.4.0/usr/bin:$PATH
cd /mnt/d/AAA_Game_XueXiBan/download/softwares/LVGL_9.2/lv_port_pc_eclipse-release-v9.2
FLAGS="-O2 -w -DLV_CONF_INCLUDE_SIMPLE -Imycode/snake_game/linux_fb -I. -Imycode -Imycode/snake_game -Ilvgl"
mkdir -p build_arm/obj && rm -f build_arm/obj/*.o
N=0
# 1) C 源码 (LVGL + 游戏代码 + linux_fb 平台代码)
for f in $(find lvgl/src -name "*.c") \
         mycode/snake_game/linux_fb/main_fb.c \
         mycode/snake_game/linux_fb/touch_driver.c \
         $(find mycode/snake_game -maxdepth 1 -name "*.c" \
             ! -name "network_server.c" ! -name "server_main.c"); do
  arm-linux-gcc -c $FLAGS "$f" -o "build_arm/obj/o$N.o" && N=$((N+1))
done
# 2) C++ 源码 (thorvg 矢量渲染库, ★必须 -std=c++14)
for f in $(find lvgl/src/libs/thorvg -name "*.cpp"); do
  arm-linux-g++ -c $FLAGS -std=c++14 -fpermissive "$f" -o "build_arm/obj/o$N.o" && N=$((N+1))
done
# 3) 链接 (★必须用 g++, 否则 thorvg 的 C++ 符号缺失)
arm-linux-g++ build_arm/obj/*.o -o bin/main_fb -lm -lpthread
file bin/main_fb    # ELF 32-bit LSB executable, ARM
```

⚠️ **三个关键点**（GCC 5.4.0 实测）:
1. thorvg 是 C++ 库，必须 `-std=c++14`（默认 C++98 报 `unique_ptr` 未定义）
2. 链接必须用 `arm-linux-g++`（需要 C++ 运行时）
3. 源码在 `/mnt/d`（Windows 挂载盘）全量编译约 8 分钟，可拷到 WSL 本地加速

### 2.3 增量编译（只改了几个文件时）

只重编译改动的 `.c` 再重链接，约 1 分钟：

```bash
# 定位改动的文件对应的 .o（按全局符号查找，如 ui_init）
arm-linux-nm build_arm/obj/*.o 2>/dev/null | grep -l "T ui_init" || \
for o in build_arm/obj/*.o; do arm-linux-nm "$o" | grep -q " T ui_init$" && echo "$o"; done

# 重编译该文件（把 o320.o 换成实际查到的 .o）
arm-linux-gcc -c $FLAGS mycode/snake_game/ui_screens.c -o build_arm/obj/o320.o

# 重链接
arm-linux-g++ build_arm/obj/*.o -o bin/main_fb -lm -lpthread
```

> 注意: 改 `.h` 文件时所有依赖该头的 .o 都要重编，此时直接全量编译更快。

---

## 3. 部署到开发板

```bash
# WSL 或 PC 上执行
scp bin/main_fb root@<板子IP>:/root/snake/main
scp bin/config.ini root@<板子IP>:/root/snake/

# 板上确认触摸设备节点
cat /proc/bus/input/devices
# 找到触摸屏对应的 eventX（如 event1），记下路径
```

---

## 4. 运行

```bash
cd /root/snake

# 触摸设备号按第 3 节查到的填写（默认 /dev/input/event0）
./main /dev/input/event1

# 需要 root 权限或 video 组用户（访问 /dev/fb0 和 /dev/input/eventX）
```

**开机自启**（可选）:
```bash
echo '/root/snake/main /dev/input/event1 &' >> /etc/rc.local
```

**退出程序**: 触摸屏上无退出按钮时，按板子 Ctrl+C（SSH 会话）或直接断电。

---

## 5. 操作说明

| 操作 | 方式 | 说明 |
|------|------|------|
| 点击按钮 | 触摸点按 | 登录/注册/进入游戏/排行榜等 UI 按钮 |
| 输入账号密码 | 点击输入框 → 弹出软键盘 | 键盘在屏幕底部，关闭键(Ctrl)收起 |
| **控制蛇方向** | **触摸滑动** | 上下左右滑动屏幕 ≥30px 切换方向 |
| 开始游戏 | 滑动无反应时点击"开始/准备"按钮 | 单机直接开始，联机需点击"准备" |

**滑动控制规则**:
- 滑动距离超过 30px 才生效（防误触）
- 水平/垂直主方向判定：`|dx| > |dy|` → 左右，否则 → 上下
- 一次手势只注入一次方向，抬起手指后才能进行下一次滑动
- 蛇只能转 90°（不能直接掉头），与 PC 版 WASD 逻辑完全一致

---

## 6. 联机配置

编辑板上的 `config.ini`:

```ini
[network]
server_ip = 47.xx.xx.xx    # 服务器地址（局域网用内网IP，公网用阿里云公网IP）
server_port = 8848          # 端口（阿里云安全组需放行 8848/TCP）

[player]
player_name = Player1       # 默认玩家名（登录界面可输入任意账号，无账号自动注册）
preferred_color = 0         # 蛇颜色
```

**服务器**:
- 局域网测试: 任一台 Linux/Windows 机器运行服务端 `snake_server`，客户端填其 IP
- 公网联机: 阿里云 Ubuntu 服务器运行 `snake_server`（见 [CLAUDE.md 附录E](CLAUDE.md)），客户端填公网 IP

**服务端构建**（Linux，不依赖 LVGL/SDL2）:
```bash
cd <项目根目录>
mkdir -p build_server && cd build_server
cmake .. -DCMAKE_BUILD_TYPE=Release   # 或 BUILD_SERVER_ONLY
make snake_server
./snake_server                        # 监听 0.0.0.0:8848
```

---

## 7. 验证清单

| # | 验证项 | 预期 |
|---|--------|------|
| 1 | 画面显示 | 登录界面正常显示在 LCD（黑底） |
| 2 | 触摸点击 | 按钮可点按，Textarea 点击弹出软键盘 |
| 3 | 软键盘输入 | 账号密码可输入，关闭键可用 |
| 4 | 注册/登录 | 无账号时自动注册，登录进入大厅 |
| 5 | 滑动控制 | 游戏中滑动屏幕，蛇方向随之改变 |
| 6 | 单人游戏 | 吃食物增长、撞墙/撞自己死亡、结算界面可返回 |
| 7 | 联机游戏 | config.ini 配置服务器 IP 后，多机可同时进入同一房间 |
| 8 | 全员准备 | 房间内所有玩家点"准备"后自动开局（2-4人） |
| 9 | 窗口固定 | 上下滑动控制方向时，整个窗口不跟着滚动 |

---

## 8. 常见问题 FAQ

| 现象 | 原因 | 处理 |
|------|------|------|
| 画面黑屏/花屏 | 色深不匹配 | 改 `mycode/snake_game/linux_fb/lv_conf.h` 的 `LV_COLOR_DEPTH` 为 16，重编译 |
| 触摸无反应 | 设备号不对 | `cat /proc/bus/input/devices` 确认触摸屏的 eventX，作为 argv[1] 传入 |
| 滑动方向反 | 坐标轴方向反 | 改 `touch_driver.c` 打开 `TOUCH_SWAP_X` / `TOUCH_SWAP_Y` 宏，重编译 |
| 滑动时窗口跟着滚动 | 屏幕可滚动（旧版本 bug） | 已修复（`set_active_screen` 移除 SCROLLABLE）；确认使用最新 main |
| 连不上服务器 | IP/端口配置错或安全组未放行 | 检查 config.ini；阿里云安全组放行 8848/TCP；服务端 `ss -tlnp \| grep 8848` |
| 找不到 config.ini/数据文件 | 工作目录不对 | 必须在含 config.ini 的目录下运行（file_io 用相对路径） |
| 编译报 unique_ptr 错误 | thorvg 需要 C++14 | 编译 .cpp 时加 `-std=c++14 -fpermissive` |
| 链接报 undefined C++ 符号 | 用 gcc 链接了 | 用 `arm-linux-g++` 链接 |
| 软键盘挡住按钮 | 键盘弹出遮挡输入框下方 | 键盘默认在屏幕底部，输入框已上移；用关闭键收起键盘 |

---

> **文档版本**: v1.0 (2026-08-03)
> **变更记录**:
> - v1.0: 阶段6 文档交付 — 编译说明 + 使用说明（以 6818 开发板客户端为主线）
