cmake_minimum_required(VERSION 3.10)
project(lvgl)

option(LV_USE_DRAW_SDL "Use SDL draw unit" OFF)
option(BUILD_LINUX_FB "Build for Linux framebuffer (6818 board): no SDL2, fbdev display + evdev touch" OFF)
option(LV_USE_LIBPNG "Use libpng to decode PNG" OFF)
option(LV_USE_LIBJPEG_TURBO "Use libjpeg turbo to decode JPEG" OFF)
option(LV_USE_FFMPEG "Use libffmpeg to display video using lv_ffmpeg" OFF)
option(LV_USE_FREETYPE "Use freetype lib" OFF)

set(CMAKE_C_STANDARD 99)#C99 # lvgl officially support C99 and above
set(CMAKE_CXX_STANDARD 17)#C17
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(EXECUTABLE_OUTPUT_PATH ${PROJECT_SOURCE_DIR}/bin)

if(BUILD_LINUX_FB)
    # ===== 6818 平台 (Linux framebuffer): 无 SDL2 =====
    # linux_fb/lv_conf.h 优先于主 lv_conf.h (LV_USE_SDL=0, FBDEV/EVDEV=1)
    include_directories(BEFORE ${PROJECT_SOURCE_DIR}/mycode/snake_game/linux_fb)
    # 整个 lvgl 库统一使用 Linux FB 配置
    add_compile_definitions(LV_CONF_PATH="lv_conf.h")
    set(PLATFORM_MAIN mycode/snake_game/linux_fb/main_fb.c)
    set(PLATFORM_EXTRA_SRC mycode/snake_game/linux_fb/touch_driver.c)
    set(PLATFORM_LIBS lvgl m pthread)
else()
    find_package(SDL2 REQUIRED SDL2)
    set(PLATFORM_MAIN main.c mouse_cursor_icon.c)
    set(PLATFORM_EXTRA_SRC "")
    set(PLATFORM_LIBS lvgl lvgl::examples lvgl::demos lvgl::thorvg ${SDL2_LIBRARIES} m pthread ws2_32)
endif()

add_compile_definitions($<$<BOOL:${LV_USE_DRAW_SDL}>:LV_USE_DRAW_SDL=1>)
add_compile_definitions($<$<BOOL:${LV_USE_LIBPNG}>:LV_USE_LIBPNG=1>)
add_compile_definitions($<$<BOOL:${LV_USE_LIBJPEG_TURBO}>:LV_USE_LIBJPEG_TURBO=1>)
add_compile_definitions($<$<BOOL:${LV_USE_FFMPEG}>:LV_USE_FFMPEG=1>)

add_subdirectory(lvgl)
target_include_directories(lvgl PUBLIC ${PROJECT_SOURCE_DIR} ${SDL2_INCLUDE_DIRS})

# 新增自己的代码
file(GLOB_RECURSE MY_SRC ${PROJECT_SOURCE_DIR}/mycode/*c)

# 排除单元测试 (自带main函数，仅独立编译运行)
list(FILTER MY_SRC EXCLUDE REGEX ".*/tests/.*")
# 排除 Linux 专用服务端文件 (epoll/sys/socket.h)，仅通过 snake_server 目标编译
list(FILTER MY_SRC EXCLUDE REGEX ".*(network_server|server_main)\\.c$")
# 排除 6818 平台代码 (main_fb.c 含main, 由 PLATFORM_MAIN/EXTRA_SRC 显式编译)
list(FILTER MY_SRC EXCLUDE REGEX ".*/linux_fb/.*\\.c$")

add_executable(main ${PLATFORM_MAIN} ${PLATFORM_EXTRA_SRC} ${MY_SRC})

target_include_directories(main PRIVATE ${PROJECT_SOURCE_DIR}/mycode)

target_compile_definitions(main PRIVATE LV_CONF_INCLUDE_SIMPLE)
target_link_libraries(main ${PLATFORM_LIBS})
add_custom_target (run COMMAND ${EXECUTABLE_OUTPUT_PATH}/main DEPENDS main)

if(LV_USE_DRAW_SDL)
    set(CMAKE_MODULE_PATH ${CMAKE_MODULE_PATH} "${CMAKE_SOURCE_DIR}/cmake")
    # Need to install libsdl2-image-dev
    # `sudo apt install libsdl2-image-dev`
    # `brew install sdl2_image`
    find_package(SDL2_image REQUIRED)
    target_include_directories(lvgl PUBLIC ${SDL2_IMAGE_INCLUDE_DIRS})
    target_link_libraries(main ${SDL2_IMAGE_LIBRARIES})
endif(LV_USE_DRAW_SDL)

if(LV_USE_LIBPNG)
    find_package(PNG REQUIRED)
    target_include_directories(lvgl PUBLIC ${PNG_INCLUDE_DIR})
    target_link_libraries(main ${PNG_LIBRARY})
endif(LV_USE_LIBPNG)

if(LV_USE_LIBJPEG_TURBO)
    # Need to install libjpeg-turbo8-dev
    # `sudo apt install libjpeg-turbo8-dev`
    # `brew install libjpeg-turbo`
    find_package(JPEG REQUIRED)
    target_include_directories(lvgl PUBLIC ${JPEG_INCLUDE_DIRS})
    target_link_libraries(main ${JPEG_LIBRARIES})
endif(LV_USE_LIBJPEG_TURBO)

if(LV_USE_FFMPEG)
    target_link_libraries(main avformat avcodec avutil swscale)
endif(LV_USE_FFMPEG)

if(LV_USE_FREETYPE)
    find_package(Freetype REQUIRED)
    target_link_libraries(main ${FREETYPE_LIBRARIES})
    target_include_directories(lvgl PUBLIC ${FREETYPE_INCLUDE_DIRS})
endif(LV_USE_FREETYPE)

if(CMAKE_BUILD_TYPE STREQUAL "Debug")
    target_compile_options(lvgl PRIVATE
        -pedantic-errors
        -Wall
        -Wclobbered
        -Wdeprecated
        -Wdouble-promotion
        -Wempty-body
        -Wextra
        -Wformat-security
        -Wmaybe-uninitialized
        # -Wmissing-prototypes
        -Wpointer-arith
        -Wmultichar
        -Wno-pedantic # ignored for now, we convert functions to pointers for propertis table.
        -Wreturn-type
        -Wshadow
        -Wshift-negative-value
        -Wsizeof-pointer-memaccess
        -Wtype-limits
        -Wundef
        -Wuninitialized
        -Wunreachable-code
        -Wfloat-conversion
        -Wstrict-aliasing
    )

    # target_compile_options(main PRIVATE -fsanitize=address,leak,undefined)
    # target_link_options(main PRIVATE -fsanitize=address,leak,undefined)
endif()

# ==================== 独立服务端 (Linux, 无LVGL/SDL2依赖) ====================
if(UNIX AND NOT APPLE)
    add_executable(snake_server
        mycode/snake_game/server_main.c
        mycode/snake_game/network_server.c
        mycode/snake_game/game_core.c
        mycode/snake_game/file_io.c
        mycode/snake_game/msg_queue.c
    )
    target_include_directories(snake_server PRIVATE
        ${PROJECT_SOURCE_DIR}
        ${PROJECT_SOURCE_DIR}/mycode
        ${PROJECT_SOURCE_DIR}/mycode/snake_game
    )
    target_compile_options(snake_server PRIVATE -Wall -Wextra -O2)
    target_link_libraries(snake_server pthread m)
endif()
