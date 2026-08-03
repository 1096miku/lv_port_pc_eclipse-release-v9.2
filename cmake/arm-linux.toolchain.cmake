# ==================== ARM 交叉编译工具链 (6818开发板) ====================
#
# 工具链: Buildroot 2016.11 / GCC 5.4.0, 位于 WSL: /usr/local/arm/5.4.0
# 用法:
#   cmake -B build_arm -DCMAKE_TOOLCHAIN_FILE=cmake/arm-linux.toolchain.cmake -DBUILD_LINUX_FB=ON
#   make -C build_arm -j4

set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR arm)

# 工具链根目录 (WSL 环境; 若 PATH 已配置可直接写命令名)
set(ARM_TOOLCHAIN_ROOT /usr/local/arm/5.4.0/usr)

set(CMAKE_C_COMPILER   ${ARM_TOOLCHAIN_ROOT}/bin/arm-linux-gcc)
set(CMAKE_CXX_COMPILER ${ARM_TOOLCHAIN_ROOT}/bin/arm-linux-g++)

# 交叉编译时只从工具链根目录查找库和头文件
set(CMAKE_FIND_ROOT_PATH ${ARM_TOOLCHAIN_ROOT})
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)

# 6818 平台: Linux framebuffer 客户端 (无 SDL2)
set(BUILD_LINUX_FB ON CACHE BOOL "Build for Linux framebuffer (6818 board)" FORCE)
