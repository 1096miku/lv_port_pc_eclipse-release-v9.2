/**
 * @file network_client.h
 * @brief 客户端网络模块 — Windows TCP 非阻塞连接 (select)
 *
 * 架构:
 *   主线程(LVGL) ←→ msg_queue ←→ 网络线程(pthread + select)
 *
 * 网络线程负责:
 *   - TCP连接管理 (connect/disconnect)
 *   - select() 轮询可读/可写
 *   - 消息收发 (recv/send)
 *   - 粘包处理 (消息帧组装)
 *   - 心跳检测 (5秒发送, 30秒超时)
 *
 * 主线程负责:
 *   - 从recv_queue读取消息并处理
 *   - 向send_queue写入待发送消息
 */

#ifndef NETWORK_CLIENT_H
#define NETWORK_CLIENT_H

#include <stdint.h>
#include <stdbool.h>
#include <pthread.h>
#include "msg_queue.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ==================== 客户端状态 ==================== */

typedef enum {
    CLIENT_DISCONNECTED  = 0,  /* 未连接 */
    CLIENT_CONNECTING    = 1,  /* 正在连接 (TCP握手进行中) */
    CLIENT_CONNECTED     = 2,  /* 已连接 (TCP握手完成，尚未登录) */
    CLIENT_LOGGED_IN     = 3,  /* 已登录 (认证通过) */
    CLIENT_IN_GAME       = 4,  /* 游戏中 */
} client_state_t;

/* ==================== 客户端结构 ==================== */

typedef struct {
    /* 连接信息 */
    net_sock_t      socket;              /* TCP socket句柄 (NET_SOCK_INVALID表示未连接) */
    client_state_t  state;               /* 当前状态 */
    uint8_t         player_id;           /* 服务端分配的本玩家ID (0-3) */
    char            username[32];        /* 本玩家用户名 */
    char            server_ip[64];       /* 服务端IP */
    uint16_t        server_port;         /* 服务端端口 */

    /* 网络线程 */
    pthread_t       thread;              /* 网络线程句柄 */
    bool            thread_running;      /* 线程运行标志 */

    /* 消息队列 */
    msg_queue_t     recv_queue;          /* 网络线程→主线程 (收到的消息) */
    msg_queue_t     send_queue;          /* 主线程→网络线程 (待发送的消息) */

    /* 接收缓冲 (处理粘包/半包) */
    uint8_t         recv_buf[NET_MAX_MSG_SIZE];  /* 累积接收缓冲区 */
    int             recv_buf_pos;        /* 已累积的字节数 */

    /* 发送缓冲 */
    uint8_t         send_buf[NET_MAX_MSG_SIZE];  /* 单条消息发送缓冲 */
    int             send_buf_total;      /* 待发送总字节数 */
    int             send_buf_sent;       /* 已发送字节数 */

    /* 心跳 */
    uint32_t        last_heartbeat_sent; /* 上次发送心跳时间 (ms) */
    uint32_t        last_data_received;  /* 上次收到数据时间 (ms) */
} network_client_t;

/* ==================== API ==================== */

/**
 * @brief 初始化客户端 (必须在调用其他函数前调用)
 * @param cli 客户端指针
 */
void client_init(network_client_t *cli);

/**
 * @brief 连接到游戏服务器 (异步，在后台线程中连接)
 *
 * 调用后立即返回。连接进度通过 cli->state 跟踪:
 *   CLIENT_CONNECTING → CLIENT_CONNECTED (成功) 或 CLIENT_DISCONNECTED (失败)
 *
 * @param cli  客户端指针
 * @param ip   服务器IP地址 (如 "127.0.0.1" 或 "47.xx.xx.xx")
 * @param port 服务器端口 (默认8848)
 * @return true=连接线程已启动, false=已在连接中
 */
bool client_connect(network_client_t *cli, const char *ip, uint16_t port);

/**
 * @brief 断开与服务器的连接
 *
 * 关闭网络线程，关闭socket，清理队列。
 * 可以在任何状态下调用。
 *
 * @param cli 客户端指针
 */
void client_disconnect(network_client_t *cli);

/**
 * @brief 发送一条消息到服务器 (非阻塞)
 *
 * 将消息放入发送队列，由网络线程择机发送。
 * 主线程调用此函数是安全的。
 *
 * @param cli 客户端指针
 * @param msg 要发送的消息
 * @return true=已放入队列, false=队列满
 */
bool client_send(network_client_t *cli, const net_message_t *msg);

/**
 * @brief 检查是否处于已连接状态 (含已登录和游戏中)
 * @param cli 客户端指针
 * @return true=已连接
 */
bool client_is_connected(const network_client_t *cli);

/**
 * @brief 获取当前连接状态
 * @param cli 客户端指针
 * @return 当前状态枚举值
 */
client_state_t client_get_state(const network_client_t *cli);

#ifdef __cplusplus
}
#endif

#endif /* NETWORK_CLIENT_H */
