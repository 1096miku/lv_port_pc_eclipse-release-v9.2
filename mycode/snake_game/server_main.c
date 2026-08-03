/**
 * @file server_main.c
 * @brief 贪吃蛇联机游戏服务端 — 独立入口
 *
 * 编译 (Linux):
 *   gcc -O2 -o snake_server server_main.c network_server.c game_core.c \
 *       file_io.c msg_queue.c -I../.. -I.. -lpthread -lm
 *
 * 运行:
 *   ./snake_server [port]
 *
 * 特性:
 *   - epoll边缘触发，单线程事件驱动
 *   - 权威游戏逻辑 (所有碰撞检测在服务端)
 *   - 支持最多4个客户端同时在线
 *   - 心跳检测自动踢出断线玩家
 *   - 不依赖LVGL/SDL2，纯控制台程序
 */

#include <stdio.h>
#include <stdlib.h>
#include <signal.h>
#include <string.h>
#include <unistd.h>
#include "network_server.h"

/* 日志实时输出 (重定向到文件时默认全缓冲, 看不到实时日志) */
static void init_log(void)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    setvbuf(stderr, NULL, _IONBF, 0);
}

/* 全局服务端指针 (用于信号处理) */
static server_t *g_server = NULL;

/* ==================== 信号处理 ==================== */

static void signal_handler(int sig)
{
    printf("\n[SERVER] Received signal %d, shutting down...\n", sig);
    if (g_server) {
        /* 优雅关闭: 关闭监听socket使epoll_wait返回错误 */
        if (g_server->listen_fd >= 0) {
            close(g_server->listen_fd);
            g_server->listen_fd = -1;
        }
    }
    exit(0);
}

/* ==================== 帮助信息 ==================== */

static void print_usage(const char *prog_name)
{
    printf("Usage: %s [port] [options]\n\n", prog_name);
    printf("Options:\n");
    printf("  port         Listening port (default: %u)\n", NET_PORT);
    printf("  -h, --help   Show this help\n");
    printf("\n");
    printf("Example:\n");
    printf("  %s                      # Listen on port %u\n", prog_name, NET_PORT);
    printf("  %s 9000                 # Listen on port 9000\n", prog_name);
    printf("\n");
    printf("Client connects to: <server-ip>:<port>\n");
    printf("Protocol binary, magic 'SN', version %d\n", NET_PROTO_VERSION);
}

/* ==================== 入口 ==================== */

int main(int argc, char *argv[])
{
    init_log();

    uint16_t port = NET_PORT;

    /* 解析命令行参数 */
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            print_usage(argv[0]);
            return 0;
        }
        /* 尝试解析为端口号 */
        char *endptr;
        long p = strtol(argv[i], &endptr, 10);
        if (*endptr == '\0' && p > 0 && p <= 65535) {
            port = (uint16_t)p;
        }
    }

    /* 注册信号处理 */
    signal(SIGINT, signal_handler);   /* Ctrl+C */
    signal(SIGTERM, signal_handler);  /* kill */

    printf("========================================\n");
    printf("  Snake Online Multiplayer Server\n");
    printf("  Protocol v%d, epoll ET, max %d clients\n",
           NET_PROTO_VERSION, NET_MAX_CLIENTS);
    printf("========================================\n\n");

    /* 初始化并运行服务端 */
    server_t s;
    g_server = &s;

    if (!server_init(&s, port)) {
        fprintf(stderr, "Failed to initialize server!\n");
        return 1;
    }

    printf("Server listening on 0.0.0.0:%u\n", (unsigned)port);
    printf("Waiting for clients... (Ctrl+C to stop)\n\n");

    server_run(&s);

    /* server_run正常返回 (通常因为错误) */
    server_close(&s);
    g_server = NULL;

    return 0;
}
