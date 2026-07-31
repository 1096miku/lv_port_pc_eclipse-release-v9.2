/**
 * @file network_client.c
 * @brief 客户端网络模块实现 — Windows TCP (select + pthread)
 *
 * 平台: Windows
 * 依赖: winsock2.h, ws2tcpip.h, pthread
 *
 * 网络线程主循环:
 *   while (thread_running) {
 *       select(sock, 50ms超时);
 *       可读 → recv → 组装消息 → push到recv_queue
 *       可写 → 从send_queue取消息 → send
 *       心跳检测 (5s发送, 30s超时)
 *   }
 */

#include "network_client.h"

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#define socklen_t int
#define SOCKET_LAST_ERROR WSAGetLastError()
#define SOCKET_WOULD_BLOCK WSAEWOULDBLOCK
#define SOCKET_CONN_IN_PROGRESS WSAEWOULDBLOCK
#define SOCKET_CLOSE  closesocket
#else
#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#define socklen_t socklen_t
#define SOCKET_LAST_ERROR errno
#define SOCKET_WOULD_BLOCK EWOULDBLOCK
#define SOCKET_CONN_IN_PROGRESS EINPROGRESS
#define SOCKET_CLOSE  close
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

 /* ==================== 平台初始化 (WSA) ==================== */

#ifdef _WIN32
static int g_wsa_refcount = 0;

static bool wsa_startup(void) {
    if (g_wsa_refcount > 0) {
        g_wsa_refcount++;
        return true;
    }
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        fprintf(stderr, "[CLIENT] WSAStartup failed: %d\n", WSAGetLastError());
        return false;
    }
    g_wsa_refcount = 1;
    return true;
}

static void wsa_cleanup(void) {
    g_wsa_refcount--;
    if (g_wsa_refcount <= 0) {
        WSACleanup();
        g_wsa_refcount = 0;
    }
}
#else
static bool wsa_startup(void) { return true; }
static void wsa_cleanup(void) {}
#endif

/* ==================== 工具函数 ==================== */

/**
 * @brief 获取当前时间 (毫秒)
 */
static uint32_t get_time_ms(void) {
#ifdef _WIN32
    return GetTickCount();
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)(ts.tv_sec * 1000 + ts.tv_nsec / 1000000);
#endif
}

/**
 * @brief 将socket设为非阻塞模式
 */
static bool set_nonblocking(net_sock_t sock) {
#ifdef _WIN32
    u_long mode = 1;
    return ioctlsocket(sock, FIONBIO, &mode) == 0;
#else
    int flags = fcntl(sock, F_GETFL, 0);
    if (flags < 0) return false;
    return fcntl(sock, F_SETFL, flags | O_NONBLOCK) >= 0;
#endif
}

/* ==================== 消息发送 (带缓冲，处理部分发送) ==================== */

/**
 * @brief 发送一条完整消息 (可能分多次send)
 * @return true=发送完成, false=错误
 */
static bool send_message(net_sock_t sock, const net_message_t* msg) {
    /* 构建完整消息: 6字节头 + payload */
    uint8_t buf[NET_MAX_MSG_SIZE];
    int total = NET_HEADER_SIZE + (int)msg->payload_len;

    buf[0] = msg->magic[0];
    buf[1] = msg->magic[1];
    buf[2] = msg->version;
    buf[3] = msg->type;
    net_write_u16(&buf[4], msg->payload_len);
    memcpy(&buf[6], msg->data, msg->payload_len);

    int sent = 0;
    while (sent < total) {
        int n = send(sock, (const char*)(buf + sent), total - sent, 0);
        if (n <= 0) {
#ifdef _WIN32
            if (WSAGetLastError() == WSAEWOULDBLOCK) {
#else
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
#endif
                /* 非阻塞socket暂时无法发送，下次再试 */
                return false;  /* 调用方应保留未发送的数据 */
            }
            return false;  /* 真正的错误 */
        }
        sent += n;
    }
    return true;
}

/* ==================== 消息接收 (处理粘包/半包) ==================== */

/**
 * @brief 尝试从接收缓冲区中提取一条完整消息
 *
 * recv_buf 可能包含:
 *   - 半包 (不够6字节头) → 返回false, 继续接收
 *   - 粘包 (一条消息 + 下一条消息的部分) → 只提取一条, 剩余保留
 *
 * @param buf     接收缓冲区 (累积数据)
 * @param pos     [in/out] 缓冲区有效数据长度
 * @param out_msg [out] 解析出的消息
 * @return true=成功提取一条消息, false=数据不够
 */
static bool extract_message(uint8_t * buf, int* pos, net_message_t * out_msg) {
    int available = *pos;

    /* 至少需要6字节头 */
    if (available < NET_HEADER_SIZE) return false;

    /* 解析payload长度 */
    uint16_t payload_len = net_read_u16(&buf[4]);
    if (payload_len > NET_MAX_DATA_SIZE) {
        /* 协议错误: payload超长, 丢弃缓冲区 */
        fprintf(stderr, "[CLIENT] Protocol error: payload_len=%u > max=%u\n",
            (unsigned)payload_len, (unsigned)NET_MAX_DATA_SIZE);
        *pos = 0;
        return false;
    }

    int total_len = NET_HEADER_SIZE + (int)payload_len;

    /* 数据不够完整消息 */
    if (available < total_len) return false;

    /* 解析消息 */
    out_msg->magic[0] = buf[0];
    out_msg->magic[1] = buf[1];
    out_msg->version = buf[2];
    out_msg->type = buf[3];
    out_msg->payload_len = payload_len;
    memcpy(out_msg->data, &buf[6], payload_len);

    /* 从缓冲区移除已解析的消息 */
    int remaining = available - total_len;
    if (remaining > 0) {
        memmove(buf, buf + total_len, remaining);
    }
    *pos = remaining;

    return true;
}

/* ==================== 添加消息缓冲 (从socket recv追加到缓冲区) ==================== */

/**
 * @brief 将新接收的数据追加到接收缓冲区
 * @param buf      接收缓冲区
 * @param pos      [in/out] 当前有效数据长度
 * @param new_data 新接收的数据
 * @param new_len  新接收的数据长度
 * @return true=成功, false=缓冲区溢出
 */
static bool append_to_recv_buf(uint8_t * buf, int* pos,
    const uint8_t * new_data, int new_len) {
    if (*pos + new_len > NET_MAX_MSG_SIZE) {
        fprintf(stderr, "[CLIENT] Recv buffer overflow! pos=%d, new=%d\n",
            *pos, new_len);
        return false;
    }
    memcpy(buf + *pos, new_data, new_len);
    *pos += new_len;
    return true;
}

/* ==================== 网络线程主循环 ==================== */

/**
 * @brief 网络线程入口函数
 */
static void* network_thread_func(void* arg) {
    network_client_t* cli = (network_client_t*)arg;
    net_sock_t sock = cli->socket;

    printf("[CLIENT] Network thread started\n");

    cli->thread_running = true;
    cli->last_heartbeat_sent = get_time_ms();
    cli->last_data_received = get_time_ms();

    while (cli->thread_running) {
        fd_set readfds, writefds;
        FD_ZERO(&readfds);
        FD_ZERO(&writefds);

        FD_SET(sock, &readfds);   /* 始终监控可读 */

        /* 仅当发送队列有数据时才监控可写 */
        if (cli->send_queue.count > 0) {
            FD_SET(sock, &writefds);
        }

        /* 50ms超时 — 足够快以保持心跳，足够慢不占CPU */
        struct timeval tv;
        tv.tv_sec = 0;
        tv.tv_usec = 50000;

        int ret = select((int)(sock + 1), &readfds, &writefds, NULL, &tv);

        if (ret < 0) {
#ifdef _WIN32
            int err = WSAGetLastError();
            if (err == WSAEINTR) continue;  /* 被信号中断，重试 */
            fprintf(stderr, "[CLIENT] select error: %d\n", err);
#else
            if (errno == EINTR) continue;
            fprintf(stderr, "[CLIENT] select error: %d\n", errno);
#endif
            break;  /* 致命错误，退出 */
        }

        uint32_t now = get_time_ms();

        /* ========== 可读: 接收数据 ========== */
        if (ret > 0 && FD_ISSET(sock, &readfds)) {
            uint8_t tmp[NET_MAX_MSG_SIZE];
            int n = recv(sock, (char*)tmp, sizeof(tmp), 0);

            if (n > 0) {
                cli->last_data_received = now;

                if (!append_to_recv_buf(cli->recv_buf, &cli->recv_buf_pos, tmp, n)) {
                    /* 缓冲区溢出 — 断开 */
                    fprintf(stderr, "[CLIENT] Recv buffer error, disconnecting\n");
                    break;
                }

                /* 从缓冲区提取完整消息 */
                net_message_t msg;
                while (extract_message(cli->recv_buf, &cli->recv_buf_pos, &msg)) {
                    if (!msg_queue_try_push(&cli->recv_queue, &msg)) {
                        fprintf(stderr, "[CLIENT] recv_queue full, dropping msg type=0x%02X\n",
                            msg.type);
                    }
                }
            } else if (n == 0) {
                /* 对端关闭连接 */
                printf("[CLIENT] Server closed connection\n");
                break;
            } else {
#ifdef _WIN32
                int err = WSAGetLastError();
                if (err != WSAEWOULDBLOCK)
#else
                int err = errno;
                if (err != EAGAIN && err != EWOULDBLOCK)
#endif
                {
                    fprintf(stderr, "[CLIENT] recv error: %d\n", err);
                    break;
                }
                /* EAGAIN/EWOULDBLOCK: 正常，非阻塞socket暂无数据 */
            }
        }

        /* ========== 可写: 发送数据 ========== */
        if (ret > 0 && FD_ISSET(sock, &writefds)) {
            /* 从发送队列取消息并发送 */
            net_message_t msg;
            if (msg_queue_try_pop(&cli->send_queue, &msg)) {
                if (!send_message(sock, &msg)) {
                    /* 发送失败 (可能是EWOULDBLOCK以外的错误)，重新放回队列 */
                    fprintf(stderr, "[CLIENT] send failed, msg type=0x%02X\n", msg.type);
                    msg_queue_try_push(&cli->send_queue, &msg);
                }
            }
        }

        /* ========== 心跳发送 ========== */
        if (now - cli->last_heartbeat_sent >= NET_HEARTBEAT_MS) {
            net_message_t hb;
            msg_heartbeat_t hb_data;
            hb_data.timestamp = now;
            net_msg_build(&hb, MSG_HEARTBEAT, &hb_data, sizeof(hb_data));

            if (send_message(sock, &hb)) {
                cli->last_heartbeat_sent = now;
            }
        }

        /* ========== 心跳超时检测 ========== */
        if (now - cli->last_data_received > NET_TIMEOUT_MS) {
            fprintf(stderr, "[CLIENT] Heartbeat timeout (%ums no data), disconnecting\n",
                NET_TIMEOUT_MS);
            break;
        }
    }

    /* ========== 线程退出清理 ========== */
    printf("[CLIENT] Network thread exiting\n");

    /* 通知主线程断开 */
    cli->state = CLIENT_DISCONNECTED;
    cli->thread_running = false;

    /* 关闭socket */
    SOCKET_CLOSE(sock);
    cli->socket = (net_sock_t)NET_SOCK_INVALID;

    /* 关闭消息队列 (唤醒所有等待者) */
    msg_queue_shutdown(&cli->recv_queue);
    msg_queue_shutdown(&cli->send_queue);

    return NULL;
}

/* ==================== 公开API ==================== */

void client_init(network_client_t * cli) {
    if (!cli) return;
    memset(cli, 0, sizeof(*cli));
    cli->socket = (net_sock_t)NET_SOCK_INVALID;
    cli->state = CLIENT_DISCONNECTED;
    msg_queue_init(&cli->recv_queue);
    msg_queue_init(&cli->send_queue);
}

bool client_connect(network_client_t * cli, const char* ip, uint16_t port) {
    if (!cli || !ip) return false;
    if (cli->state != CLIENT_DISCONNECTED) {
        fprintf(stderr, "[CLIENT] Already connected or connecting\n");
        return false;
    }

    /* 初始化Winsock (Windows) */
    if (!wsa_startup()) {
        fprintf(stderr, "[CLIENT] WSA startup failed\n");
        return false;
    }

    /* 创建socket */
    net_sock_t sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (sock == NET_SOCK_INVALID) {
        fprintf(stderr, "[CLIENT] socket() failed: %d\n", SOCKET_LAST_ERROR);
        wsa_cleanup();
        return false;
    }

    /* 设置socket选项 */
    int optval = 1;
    setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, (const char*)&optval, sizeof(optval));

    /* 非阻塞模式 (connect会立即返回) */
    set_nonblocking(sock);

    /* 准备连接地址 */
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);

    if (inet_pton(AF_INET, ip, &addr.sin_addr) != 1) {
        fprintf(stderr, "[CLIENT] Invalid IP address: %s\n", ip);
        SOCKET_CLOSE(sock);
        wsa_cleanup();
        return false;
    }

    /* 发起连接 */
    int conn_ret = connect(sock, (struct sockaddr*)&addr, sizeof(addr));
    if (conn_ret < 0) {
#ifdef _WIN32
        int err = WSAGetLastError();
        if (err != WSAEWOULDBLOCK) {
#else
        int err = errno;
        if (err != EINPROGRESS) {
#endif
            fprintf(stderr, "[CLIENT] connect() failed: %d\n", err);
            SOCKET_CLOSE(sock);
            wsa_cleanup();
            return false;
        }
        /* WSAEWOULDBLOCK/EINPROGRESS: 非阻塞connect正在进行中，正常 */
    }

    /* 保存连接信息 */
    cli->socket = sock;
    cli->state = CLIENT_CONNECTING;
    cli->player_id = 0;
    snprintf(cli->server_ip, sizeof(cli->server_ip), "%s", ip);
    cli->server_port = port;

    /* 等待连接完成 (使用select超时) */
    fd_set wfds;
    FD_ZERO(&wfds);
    FD_SET(sock, &wfds);

    struct timeval tv;
    tv.tv_sec = 5;  /* 5秒超时 */
    tv.tv_usec = 0;

    int conn_ret2 = select((int)(sock + 1), NULL, &wfds, NULL, &tv);

    if (conn_ret2 <= 0) {
        fprintf(stderr, "[CLIENT] Connect timeout or error\n");
        SOCKET_CLOSE(sock);
        cli->socket = (net_sock_t)NET_SOCK_INVALID;
        cli->state = CLIENT_DISCONNECTED;
        wsa_cleanup();
        return false;
    }

    /* 检查连接是否成功 */
    int so_error = 0;
    socklen_t so_len = sizeof(so_error);
    getsockopt(sock, SOL_SOCKET, SO_ERROR, (char*)&so_error, &so_len);
    if (so_error != 0) {
        fprintf(stderr, "[CLIENT] Connect failed: SO_ERROR=%d\n", so_error);
        SOCKET_CLOSE(sock);
        cli->socket = (net_sock_t)NET_SOCK_INVALID;
        cli->state = CLIENT_DISCONNECTED;
        wsa_cleanup();
        return false;
    }

    /* 连接成功 */
    cli->state = CLIENT_CONNECTED;
    printf("[CLIENT] Connected to %s:%u\n", ip, (unsigned)port);

    /* 启动网络线程 */
    if (pthread_create(&cli->thread, NULL, network_thread_func, cli) != 0) {
        fprintf(stderr, "[CLIENT] Failed to create network thread\n");
        SOCKET_CLOSE(sock);
        cli->socket = (net_sock_t)NET_SOCK_INVALID;
        cli->state = CLIENT_DISCONNECTED;
        wsa_cleanup();
        return false;
    }

    return true;
}

void client_disconnect(network_client_t * cli) {
    if (!cli) return;
    if (cli->state == CLIENT_DISCONNECTED) return;

    printf("[CLIENT] Disconnecting...\n");

    /* 设置退出标志 */
    cli->thread_running = false;

    /* 关闭消息队列 (唤醒阻塞的线程) */
    msg_queue_shutdown(&cli->recv_queue);
    msg_queue_shutdown(&cli->send_queue);

    /* 关闭socket (这会使select返回错误，线程检测到后退出) */
    if (cli->socket != (net_sock_t)NET_SOCK_INVALID) {
#ifdef _WIN32
        shutdown((SOCKET)cli->socket, SD_BOTH);
#else
        shutdown(cli->socket, SHUT_RDWR);
#endif
        SOCKET_CLOSE(cli->socket);
        cli->socket = (net_sock_t)NET_SOCK_INVALID;
    }

    /* 等待网络线程退出 */
    if (cli->thread) {
        pthread_join(cli->thread, NULL);
        cli->thread = 0;
    }

    /* 重新初始化消息队列 (为下次连接做准备) */
    msg_queue_destroy(&cli->recv_queue);
    msg_queue_destroy(&cli->send_queue);
    msg_queue_init(&cli->recv_queue);
    msg_queue_init(&cli->send_queue);

    cli->state = CLIENT_DISCONNECTED;
    cli->recv_buf_pos = 0;

    wsa_cleanup();

    printf("[CLIENT] Disconnected\n");
}

bool client_send(network_client_t * cli, const net_message_t * msg) {
    if (!cli || !msg) return false;
    if (cli->state == CLIENT_DISCONNECTED) return false;

    return msg_queue_try_push(&cli->send_queue, msg);
}

bool client_is_connected(const network_client_t * cli) {
    if (!cli) return false;
    return (cli->state == CLIENT_CONNECTED ||
        cli->state == CLIENT_LOGGED_IN ||
        cli->state == CLIENT_IN_GAME);
}

client_state_t client_get_state(const network_client_t * cli) {
    if (!cli) return CLIENT_DISCONNECTED;
    return cli->state;
}
