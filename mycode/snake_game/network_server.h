/**
 * @file network_server.h
 * @brief 服务端网络模块 — Linux epoll 边缘触发(ET) 单线程事件驱动
 *
 * 架构:
 *   - 单线程 epoll 事件循环 (无需多线程，4连接场景简单高效)
 *   - 边缘触发(EPOLLET) + 非阻塞socket
 *   - 权威游戏逻辑 (server-side authoritative)
 *   - 壁钟计时控制游戏tick (与epoll超时结合)
 *
 * 依赖:
 *   - game_core.h  (游戏逻辑)
 *   - file_io.h    (账户验证)
 *   - network.h    (协议定义)
 *
 * 平台: Linux (epoll, <sys/epoll.h>)
 */

#ifndef NETWORK_SERVER_H
#define NETWORK_SERVER_H

#include <stdint.h>
#include <stdbool.h>
#include "game_core.h"
#include "network.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ==================== 服务端客户端状态 ==================== */

typedef enum {
    SCL_STATE_CONNECTED  = 0,  /* 刚连接，尚未登录 */
    SCL_STATE_LOGGED_IN  = 1,  /* 已登录，尚未加入房间 */
    SCL_STATE_IN_ROOM    = 2,  /* 已加入房间，未准备 */
    SCL_STATE_READY      = 3,  /* 已准备 (等待游戏开始) */
    SCL_STATE_PLAYING    = 4,  /* 游戏中 */
} server_client_state_t;

/* ==================== 服务端单个客户端记录 ==================== */

typedef struct {
    int                     fd;               /* socket文件描述符 */
    server_client_state_t   state;            /* 当前状态 */
    uint8_t                 player_id;        /* 分配的玩家ID (0-3) */
    char                    username[32];     /* 用户名 */
    uint8_t                 recv_buf[NET_MAX_MSG_SIZE];  /* 接收缓冲 */
    int                     recv_buf_pos;     /* 已累积字节数 */
    uint32_t                last_heartbeat;   /* 上次心跳时间 (ms) */
    bool                    active;           /* 是否活跃 */
} server_client_t;

/* ==================== 服务端主结构 ==================== */

typedef struct {
    int                 listen_fd;           /* 监听socket */
    int                 epoll_fd;            /* epoll实例句柄 */
    server_client_t     clients[NET_MAX_CLIENTS];  /* 客户端数组 (按player_id索引) */
    int                 client_count;        /* 当前连接数 */
    game_world_t        world;               /* 权威游戏状态 */
    bool                game_running;        /* 游戏进行中? */
    uint32_t            last_tick_time;      /* 上次tick时间 (ms) */
    uint16_t            tick_interval_ms;    /* tick间隔 (默认150ms) */
    /* 房间管理 */
    int                 ready_count;         /* 准备就绪的玩家数 */
} server_t;

/* ==================== API ==================== */

/**
 * @brief 初始化服务端
 *
 * 创建socket → bind → listen → epoll实例 → 注册listen_fd。
 *
 * @param s    服务端指针
 * @param port 监听端口 (默认8848)
 * @return true=初始化成功
 */
bool server_init(server_t *s, uint16_t port);

/**
 * @brief 运行服务端主循环 (阻塞)
 *
 * epoll事件循环 + 游戏tick:
 *   epoll_wait(timeout=距下次tick剩余ms)
 *   → 处理网络事件 (新连接/客户端数据)
 *   → 如果到了tick时间: 运行游戏逻辑并广播
 *   → 心跳检查
 *
 * @param s 服务端指针
 */
void server_run(server_t *s);

/**
 * @brief 关闭服务端 (释放所有资源)
 * @param s 服务端指针
 */
void server_close(server_t *s);

#ifdef __cplusplus
}
#endif

#endif /* NETWORK_SERVER_H */
