/**
 * @file network_server.c
 * @brief 服务端网络模块实现 — Linux epoll 边缘触发
 *
 * 核心设计:
 *   1. 单线程 epoll 事件驱动 — 无需多线程，4连接场景简单高效
 *   2. 边缘触发(EPOLLET) — 仅在socket状态变化时通知，减少事件次数
 *   3. 非阻塞socket + 循环recv直到EAGAIN — 确保不丢数据
 *   4. 权威游戏逻辑 — 服务端运行 game_tick()，客户端仅渲染
 *   5. 全量状态广播 — 每150ms向所有玩家发送完整游戏状态
 *
 * 消息处理流程:
 *   客户端发送 → epoll通知 → recv循环读取 → 组装消息 → handle_message()
 *
 * 游戏tick流程 (壁钟驱动):
 *   距上次tick超过150ms → game_tick() → serialize → broadcast all
 */

#include "network_server.h"
#include "file_io.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <fcntl.h>
#include <time.h>
#include <sys/socket.h>
#include <sys/epoll.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>

/* 最多同时监听16个epoll事件 (4客户端 + listen_fd 足够) */
#define MAX_EPOLL_EVENTS  16

/* ==================== 工具函数 ==================== */

/** 获取当前时间 (毫秒) */
static uint32_t get_time_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)(ts.tv_sec * 1000 + ts.tv_nsec / 1000000);
}

/** 将socket设为非阻塞 */
static bool set_nonblocking(int fd)
{
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags < 0) return false;
    return fcntl(fd, F_SETFL, flags | O_NONBLOCK) >= 0;
}

/** 查找client在数组中的索引 (按fd) */
static int find_client_by_fd(server_t *s, int fd)
{
    for (int i = 0; i < NET_MAX_CLIENTS; i++) {
        if (s->clients[i].active && s->clients[i].fd == fd) {
            return i;
        }
    }
    return -1;
}

/** 查找第一个空闲的client槽位 */
static int find_free_slot(server_t *s)
{
    for (int i = 0; i < NET_MAX_CLIENTS; i++) {
        if (!s->clients[i].active) {
            return i;
        }
    }
    return -1;
}

/** 获取活跃客户端数量 */
static int active_client_count(server_t *s)
{
    int count = 0;
    for (int i = 0; i < NET_MAX_CLIENTS; i++) {
        if (s->clients[i].active) count++;
    }
    return count;
}

/** 获取房间内人数 (已加入房间的玩家: IN_ROOM及以上状态) */
static int room_client_count(server_t *s)
{
    int count = 0;
    for (int i = 0; i < NET_MAX_CLIENTS; i++) {
        if (s->clients[i].active && s->clients[i].state >= SCL_STATE_IN_ROOM) {
            count++;
        }
    }
    return count;
}

/* ==================== epoll 操作 ==================== */

/** 将fd添加到epoll (边缘触发) */
static bool epoll_add(int epfd, int fd)
{
    struct epoll_event ev;
    ev.events = EPOLLIN | EPOLLET;  /* 边缘触发，只监控读 */
    ev.data.fd = fd;
    if (epoll_ctl(epfd, EPOLL_CTL_ADD, fd, &ev) < 0) {
        perror("[SERVER] epoll_ctl ADD");
        return false;
    }
    return true;
}

/** 从epoll移除fd */
static void epoll_remove(int epfd, int fd)
{
    epoll_ctl(epfd, EPOLL_CTL_DEL, fd, NULL);
}

/* ==================== 消息接收辅助 ==================== */

/**
 * @brief 追加数据到接收缓冲区
 * @return true=成功, false=溢出
 */
static bool append_to_recv_buf(uint8_t *buf, int *pos,
                                const uint8_t *data, int len)
{
    if (*pos + len > NET_MAX_MSG_SIZE) {
        fprintf(stderr, "[SERVER] Recv buffer overflow\n");
        return false;
    }
    memcpy(buf + *pos, data, len);
    *pos += len;
    return true;
}

/**
 * @brief 从接收缓冲区提取一条完整消息
 * 处理粘包：提取一条后剩余数据保留
 * @return true=提取成功, false=数据不够或协议错误
 */
static bool extract_message(uint8_t *buf, int *pos, net_message_t *out)
{
    int available = *pos;
    if (available < NET_HEADER_SIZE) return false;

    uint16_t payload_len = net_read_u16(&buf[4]);
    if (payload_len > NET_MAX_DATA_SIZE) {
        fprintf(stderr, "[SERVER] Bad payload_len=%u, resetting buffer\n",
                (unsigned)payload_len);
        *pos = 0;
        return false;
    }

    int total = NET_HEADER_SIZE + (int)payload_len;
    if (available < total) return false;

    out->magic[0]    = buf[0];
    out->magic[1]    = buf[1];
    out->version     = buf[2];
    out->type        = buf[3];
    out->payload_len = payload_len;
    memcpy(out->data, &buf[6], payload_len);

    /* 移除已解析的消息 */
    int remaining = available - total;
    if (remaining > 0) {
        memmove(buf, buf + total, remaining);
    }
    *pos = remaining;
    return true;
}

/* ==================== 消息发送 ==================== */

/**
 * @brief 发送一条消息给指定客户端
 * @return true=完全发送成功, false=错误
 */
static bool send_to_client(int fd, const net_message_t *msg)
{
    uint8_t buf[NET_MAX_MSG_SIZE];
    buf[0] = msg->magic[0];
    buf[1] = msg->magic[1];
    buf[2] = msg->version;
    buf[3] = msg->type;
    net_write_u16(&buf[4], msg->payload_len);
    memcpy(&buf[6], msg->data, msg->payload_len);

    int total = NET_HEADER_SIZE + (int)msg->payload_len;
    int sent = 0;
    while (sent < total) {
        int n = send(fd, buf + sent, total - sent, MSG_NOSIGNAL);
        if (n <= 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                /* 非阻塞socket暂时无法发送 — 简化处理，丢弃此消息 */
                fprintf(stderr, "[SERVER] send EAGAIN for fd=%d\n", fd);
                return false;
            }
            return false;  /* 真正的错误 */
        }
        sent += n;
    }
    return true;
}

/** 广播消息给所有活跃客户端 */
static void broadcast(server_t *s, const net_message_t *msg)
{
    for (int i = 0; i < NET_MAX_CLIENTS; i++) {
        if (s->clients[i].active && s->clients[i].fd >= 0) {
            send_to_client(s->clients[i].fd, msg);
        }
    }
}

/** 广播消息但跳过指定客户端 (仅发给已加入房间的玩家) */
static void broadcast_except(server_t *s, const net_message_t *msg, int except_idx)
{
    for (int i = 0; i < NET_MAX_CLIENTS; i++) {
        if (i == except_idx) continue;
        if (s->clients[i].active && s->clients[i].fd >= 0 &&
            s->clients[i].state >= SCL_STATE_IN_ROOM) {
            send_to_client(s->clients[i].fd, msg);
        }
    }
}

/* ==================== 客户端管理 ==================== */

/** 断开并清理客户端 */
static void disconnect_client(server_t *s, int idx)
{
    server_client_t *cli = &s->clients[idx];
    if (!cli->active) return;

    printf("[SERVER] Client %d (player %u, '%s') disconnected\n",
           cli->fd, (unsigned)cli->player_id, cli->username);

    /* 从epoll移除 */
    epoll_remove(s->epoll_fd, cli->fd);

    /* 通知其他玩家 */
    if (cli->state >= SCL_STATE_LOGGED_IN) {
        msg_player_left_t leave_data;
        memset(&leave_data, 0, sizeof(leave_data));
        leave_data.player_id = cli->player_id;
        snprintf(leave_data.username, sizeof(leave_data.username),
                 "%s", cli->username);

        net_message_t msg;
        net_msg_build(&msg, MSG_PLAYER_LEFT, &leave_data, sizeof(leave_data));
        broadcast_except(s, &msg, idx);
    }

    /* 如果正在游戏中，标记对应蛇死亡 */
    if (s->game_running && cli->state == SCL_STATE_PLAYING) {
        s->world.snakes[cli->player_id].alive = false;
        msg_snake_death_t death;
        memset(&death, 0, sizeof(death));
        death.player_id = cli->player_id;
        death.reason = 2;  /* 断线 */

        net_message_t msg;
        net_msg_build(&msg, MSG_SNAKE_DEATH, &death, sizeof(death));
        broadcast(s, &msg);
    }

    /* 更新准备计数 */
    if (cli->state == SCL_STATE_READY) {
        s->ready_count--;
    }

    /* 关闭socket */
    close(cli->fd);

    /* 清空槽位 */
    memset(cli, 0, sizeof(*cli));
    cli->fd = -1;
}

/* ==================== 消息分发 ==================== */

/** 前向声明 */
static void broadcast_game_state(server_t *s);

static void handle_message(server_t *s, int idx, const net_message_t *msg)
{
    server_client_t *cli = &s->clients[idx];

    printf("[SERVER] Received MSG_%s from fd=%d (player=%u)\n",
           net_msg_type_name(msg->type), cli->fd, (unsigned)cli->player_id);

    switch (msg->type) {

    /* ===== 登录 ===== */
    case MSG_LOGIN_REQ: {
        if (msg->payload_len < sizeof(msg_login_req_t)) break;
        const msg_login_req_t *req = (const msg_login_req_t *)msg->data;

        /* 验证账号 (本地文件IO) */
        msg_login_resp_t resp;
        memset(&resp, 0, sizeof(resp));

        if (file_account_login(req->username, req->password, NULL)) {
            resp.success = 1;
            resp.player_id = (uint8_t)idx;  /* 用数组索引作为player_id */
            snprintf(resp.message, sizeof(resp.message),
                     "Welcome, %s!", req->username);
            /* 保存用户名 */
            snprintf(cli->username, sizeof(cli->username), "%s", req->username);
            cli->state = SCL_STATE_LOGGED_IN;
            printf("[SERVER] User '%s' logged in (player_id=%u)\n",
                   req->username, (unsigned)resp.player_id);
        } else {
            resp.success = 0;
            snprintf(resp.message, sizeof(resp.message),
                     "Login failed: invalid username or password");
        }

        net_message_t out;
        net_msg_build(&out, MSG_LOGIN_RESP, &resp, sizeof(resp));
        send_to_client(cli->fd, &out);
        break;
    }

    /* ===== 注册 ===== */
    case MSG_REGISTER_REQ: {
        if (msg->payload_len < sizeof(msg_register_req_t)) break;
        const msg_register_req_t *req = (const msg_register_req_t *)msg->data;

        msg_register_resp_t resp;
        memset(&resp, 0, sizeof(resp));

        if (file_account_register(req->username, req->password)) {
            resp.success = 1;
            snprintf(resp.message, sizeof(resp.message),
                     "Registration successful! You can now login.");
        } else {
            resp.success = 0;
            snprintf(resp.message, sizeof(resp.message),
                     "Registration failed. Username may already exist.");
        }

        net_message_t out;
        net_msg_build(&out, MSG_REGISTER_RESP, &resp, sizeof(resp));
        send_to_client(cli->fd, &out);
        break;
    }

    /* ===== 加入游戏 ===== */
    case MSG_JOIN_REQ: {
        if (cli->state < SCL_STATE_LOGGED_IN) break;

        /* 加入房间但未准备 (需显式发MSG_READY才计入ready_count) */
        cli->state = SCL_STATE_IN_ROOM;
        cli->player_id = (uint8_t)idx;

        /* 通知新玩家: 当前房间状态 (统计已加入的玩家) */
        msg_join_resp_t resp;
        memset(&resp, 0, sizeof(resp));
        resp.success = 1;
        resp.assigned_id = cli->player_id;
        uint8_t room_count = 0;
        for (int i = 0; i < NET_MAX_CLIENTS; i++) {
            if (s->clients[i].active && s->clients[i].state >= SCL_STATE_IN_ROOM) {
                snprintf(resp.usernames[i], sizeof(resp.usernames[i]),
                         "%s", s->clients[i].username);
                room_count++;
            }
        }
        resp.player_count = room_count;

        net_message_t out;
        net_msg_build(&out, MSG_JOIN_RESP, &resp, sizeof(resp));
        send_to_client(cli->fd, &out);

        /* 广播给其他玩家 */
        msg_player_joined_t join_data;
        memset(&join_data, 0, sizeof(join_data));
        join_data.player_id = cli->player_id;
        snprintf(join_data.username, sizeof(join_data.username),
                 "%s", cli->username);

        net_msg_build(&out, MSG_PLAYER_JOINED, &join_data, sizeof(join_data));
        broadcast_except(s, &out, idx);

        printf("[SERVER] Player %u ('%s') joined. Ready: %d/%d\n",
               (unsigned)cli->player_id, cli->username,
               s->ready_count, active_client_count(s));
        break;
    }

    /* ===== 准备/取消 ===== */
    case MSG_READY: {
        if (msg->payload_len < sizeof(msg_ready_t)) break;
        const msg_ready_t *req = (const msg_ready_t *)msg->data;

        if (req->ready && cli->state == SCL_STATE_IN_ROOM) {
            cli->state = SCL_STATE_READY;
            s->ready_count++;
        } else if (!req->ready && cli->state == SCL_STATE_READY) {
            cli->state = SCL_STATE_IN_ROOM;
            s->ready_count--;
        }

        printf("[SERVER] Player %u ready=%d. Ready: %d/%d\n",
               (unsigned)cli->player_id, (int)req->ready,
               s->ready_count, active_client_count(s));
        break;
    }

    /* ===== 方向变更 ===== */
    case MSG_DIRECTION: {
        if (msg->payload_len < sizeof(msg_direction_t)) break;
        const msg_direction_t *dir = (const msg_direction_t *)msg->data;

        if (s->game_running && cli->state == SCL_STATE_PLAYING) {
            /* 在下一个tick应用此方向 (服务端权威) */
            snake_t *snake = &s->world.snakes[cli->player_id];
            if (snake->alive) {
                game_set_direction(snake, (direction_t)dir->direction);
            }
        }
        break;
    }

    /* ===== 心跳 ===== */
    case MSG_HEARTBEAT: {
        cli->last_heartbeat = get_time_ms();

        /* 回复心跳 */
        msg_heartbeat_t hb_data;
        hb_data.timestamp = cli->last_heartbeat;

        net_message_t out;
        net_msg_build(&out, MSG_HEARTBEAT, &hb_data, sizeof(hb_data));
        send_to_client(cli->fd, &out);
        break;
    }

    /* ===== 断开 ===== */
    case MSG_DISCONNECT: {
        disconnect_client(s, idx);
        return;  /* cli已失效 */
    }

    default:
        fprintf(stderr, "[SERVER] Unknown message type 0x%02X from fd=%d\n",
                msg->type, cli->fd);
        break;
    }
}

/* ==================== 游戏状态广播 ==================== */

static void broadcast_game_state(server_t *s)
{
    uint8_t buf[NET_MAX_DATA_SIZE];
    uint16_t len = net_serialize_game_state(&s->world, buf, sizeof(buf));
    if (len == 0) {
        fprintf(stderr, "[SERVER] Game state too large to serialize!\n");
        return;
    }

    net_message_t msg;
    net_msg_build(&msg, MSG_GAME_STATE, buf, len);
    /* 只发给已加入房间的玩家 (except_idx=-1 不跳过任何人) */
    broadcast_except(s, &msg, -1);
}

/* ==================== 游戏管理 ==================== */

/** 开始新游戏 */
static void start_game(server_t *s)
{
    printf("[SERVER] Starting game with %d players!\n", s->ready_count);

    /* 初始化游戏世界 */
    game_init(&s->world);
    s->world.phase = GAME_STATE_PLAYING;  /* game_tick 需要 PLAYING 阶段才会推进 */

    /* 为每个准备就绪的玩家生成蛇 */
    for (int i = 0; i < NET_MAX_CLIENTS; i++) {
        server_client_t *cli = &s->clients[i];
        if (cli->active && cli->state == SCL_STATE_READY) {
            cli->state = SCL_STATE_PLAYING;
            cli->player_id = (uint8_t)i;
            game_spawn_snake(&s->world, cli->player_id);
        }
    }

    /* 生成第一个食物 */
    game_spawn_food(&s->world);

    /* 发送游戏开始通知 (★ 只发给参战的PLAYING玩家, 未ready的人留在房间不打扰) */
    msg_game_start_t start_data;
    memset(&start_data, 0, sizeof(start_data));
    start_data.grid_width   = GRID_WIDTH;
    start_data.grid_height  = GRID_HEIGHT;
    start_data.tick_ms      = s->tick_interval_ms;
    {
        uint8_t j = 0;
        for (int i = 0; i < NET_MAX_CLIENTS; i++) {
            if (s->clients[i].active && s->clients[i].state == SCL_STATE_PLAYING) {
                start_data.player_ids[j++] = (uint8_t)i;
            }
        }
        start_data.player_count = j;
    }

    net_message_t out;
    net_msg_build(&out, MSG_GAME_START, &start_data, sizeof(start_data));
    for (int i = 0; i < NET_MAX_CLIENTS; i++) {
        if (s->clients[i].active && s->clients[i].state == SCL_STATE_PLAYING) {
            send_to_client(s->clients[i].fd, &out);
        }
    }

    /* 每个蛇的出生通知 (只发给参战玩家) */
    for (int i = 0; i < NET_MAX_CLIENTS; i++) {
        server_client_t *cli = &s->clients[i];
        if (cli->active && cli->state == SCL_STATE_PLAYING) {
            const snake_t *snake = &s->world.snakes[i];
            msg_snake_spawn_t spawn;
            memset(&spawn, 0, sizeof(spawn));
            spawn.player_id   = cli->player_id;
            spawn.start_x     = (uint8_t)game_get_snake_head(snake).x;
            spawn.start_y     = (uint8_t)game_get_snake_head(snake).y;
            spawn.init_dir    = (uint8_t)snake->dir;
            spawn.init_length = snake->length;

            net_msg_build(&out, MSG_SNAKE_SPAWN, &spawn, sizeof(spawn));
            for (int j = 0; j < NET_MAX_CLIENTS; j++) {
                if (s->clients[j].active &&
                    s->clients[j].state == SCL_STATE_PLAYING) {
                    send_to_client(s->clients[j].fd, &out);
                }
            }
        }
    }

    s->game_running = true;
    s->last_tick_time = get_time_ms();

    /* ★ 清零准备计数: 本局已开始, 防残留计数影响下一局判定 */
    s->ready_count = 0;

    /* 发送初始状态 */
    broadcast_game_state(s);

    printf("[SERVER] Game started! Tick=%ums, Grid=%dx%d\n",
           (unsigned)s->tick_interval_ms, GRID_WIDTH, GRID_HEIGHT);
}

/** 结束游戏 */
static void end_game(server_t *s)
{
    printf("[SERVER] Game over!\n");

    /* 发送最终状态 */
    broadcast_game_state(s);

    s->game_running = false;
    s->ready_count = 0;

    /* ★ 所有 PLAYING 和 READY 的玩家退回房间状态:
     * 游戏中加入的人可能处于READY残留 (ready_count已清零但状态未变),
     * 若不重置, 下一局会自动被拉入游戏而客户端毫不知情 */
    for (int i = 0; i < NET_MAX_CLIENTS; i++) {
        if (s->clients[i].active &&
            (s->clients[i].state == SCL_STATE_PLAYING ||
             s->clients[i].state == SCL_STATE_READY)) {
            s->clients[i].state = SCL_STATE_IN_ROOM;
        }
    }
}

/* ==================== 公开API ==================== */

bool server_init(server_t *s, uint16_t port)
{
    if (!s) return false;
    memset(s, 0, sizeof(*s));

    s->listen_fd = -1;
    s->epoll_fd = -1;
    s->tick_interval_ms = GAME_TICK_MS;
    for (int i = 0; i < NET_MAX_CLIENTS; i++) {
        s->clients[i].fd = -1;
    }

    /* 创建监听socket */
    s->listen_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (s->listen_fd < 0) {
        perror("[SERVER] socket()");
        return false;
    }

    /* SO_REUSEADDR: 允许快速重启 (避免TIME_WAIT) */
    int optval = 1;
    setsockopt(s->listen_fd, SOL_SOCKET, SO_REUSEADDR, &optval, sizeof(optval));

    /* 绑定 */
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family      = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;  /* 监听所有网络接口 */
    addr.sin_port        = htons(port);

    if (bind(s->listen_fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("[SERVER] bind()");
        close(s->listen_fd);
        return false;
    }

    /* 监听 */
    if (listen(s->listen_fd, NET_MAX_CLIENTS) < 0) {
        perror("[SERVER] listen()");
        close(s->listen_fd);
        return false;
    }

    /* 设为非阻塞 */
    set_nonblocking(s->listen_fd);

    /* 创建epoll实例 */
    s->epoll_fd = epoll_create1(0);
    if (s->epoll_fd < 0) {
        perror("[SERVER] epoll_create1()");
        close(s->listen_fd);
        return false;
    }

    /* 注册listen_fd到epoll */
    if (!epoll_add(s->epoll_fd, s->listen_fd)) {
        close(s->epoll_fd);
        close(s->listen_fd);
        return false;
    }

    /* 初始化文件IO (用于账户验证) */
    file_accounts_init();

    printf("[SERVER] Initialized on port %u (epoll, max %d clients)\n",
           (unsigned)port, NET_MAX_CLIENTS);
    return true;
}

void server_run(server_t *s)
{
    if (!s) return;

    struct epoll_event events[MAX_EPOLL_EVENTS];

    printf("[SERVER] Main loop started\n");

    while (1) {
        /* 计算epoll超时时间 */
        int timeout_ms;
        if (s->game_running) {
            uint32_t now = get_time_ms();
            uint32_t elapsed = now - s->last_tick_time;
            if (elapsed >= s->tick_interval_ms) {
                timeout_ms = 0;  /* 立即返回，执行tick */
            } else {
                timeout_ms = (int)(s->tick_interval_ms - elapsed);
                if (timeout_ms < 1) timeout_ms = 1;
            }
        } else {
            timeout_ms = 5000;  /* 无游戏时5秒超时 */
        }

        int nfds = epoll_wait(s->epoll_fd, events, MAX_EPOLL_EVENTS, timeout_ms);
        if (nfds < 0) {
            if (errno == EINTR) continue;  /* 被信号中断，继续 */
            perror("[SERVER] epoll_wait()");
            break;
        }

        /* ===== 1. 处理网络事件 ===== */
        for (int i = 0; i < nfds; i++) {
            int fd = events[i].data.fd;

            if (fd == s->listen_fd) {
                /* ----- 新连接 ----- */
                while (1) {
                    struct sockaddr_in client_addr;
                    socklen_t addr_len = sizeof(client_addr);
                    int client_fd = accept(s->listen_fd,
                                           (struct sockaddr *)&client_addr,
                                           &addr_len);
                    if (client_fd < 0) {
                        if (errno == EAGAIN || errno == EWOULDBLOCK) {
                            /* 所有等待的连接已处理完 */
                            break;
                        }
                        perror("[SERVER] accept()");
                        break;
                    }

                    /* 查找空闲槽位 */
                    int slot = find_free_slot(s);
                    if (slot < 0) {
                        printf("[SERVER] Rejected: server full (max %d)\n",
                               NET_MAX_CLIENTS);
                        close(client_fd);
                        continue;
                    }

                    /* 配置新客户端 */
                    set_nonblocking(client_fd);

                    /* 设置TCP_NODELAY (禁用Nagle算法，减少延迟) */
                    int nodelay = 1;
                    setsockopt(client_fd, IPPROTO_TCP, TCP_NODELAY,
                               &nodelay, sizeof(nodelay));

                    /* 加入epoll */
                    if (!epoll_add(s->epoll_fd, client_fd)) {
                        close(client_fd);
                        continue;
                    }

                    /* 初始化客户端记录 */
                    server_client_t *cli = &s->clients[slot];
                    memset(cli, 0, sizeof(*cli));
                    cli->fd             = client_fd;
                    cli->state          = SCL_STATE_CONNECTED;
                    cli->player_id      = (uint8_t)slot;
                    cli->active         = true;
                    cli->last_heartbeat = get_time_ms();
                    cli->recv_buf_pos   = 0;

                    char ip_str[INET_ADDRSTRLEN];
                    inet_ntop(AF_INET, &client_addr.sin_addr,
                              ip_str, sizeof(ip_str));
                    printf("[SERVER] New connection: fd=%d from %s:%u (slot=%d)\n",
                           client_fd, ip_str,
                           (unsigned)ntohs(client_addr.sin_port), slot);
                }
            } else {
                /* ----- 客户端数据 ----- */
                int idx = find_client_by_fd(s, fd);
                if (idx < 0) {
                    /* 未知fd (可能已被清理) */
                    epoll_remove(s->epoll_fd, fd);
                    close(fd);
                    continue;
                }

                server_client_t *cli = &s->clients[idx];

                /* 边缘触发: 循环读取直到EAGAIN */
                while (1) {
                    uint8_t tmp[NET_MAX_MSG_SIZE];
                    int n = recv(fd, tmp, sizeof(tmp), 0);

                    if (n > 0) {
                        cli->last_heartbeat = get_time_ms();

                        if (!append_to_recv_buf(cli->recv_buf,
                                                &cli->recv_buf_pos, tmp, n)) {
                            /* 缓冲区溢出 */
                            disconnect_client(s, idx);
                            break;
                        }

                        /* 提取完整消息 */
                        net_message_t msg;
                        while (extract_message(cli->recv_buf,
                                               &cli->recv_buf_pos, &msg)) {
                            if (!net_msg_validate(&msg,
                                    NET_HEADER_SIZE + (int)msg.payload_len)) {
                                fprintf(stderr,
                                        "[SERVER] Invalid message from fd=%d\n",
                                        fd);
                                continue;
                            }
                            handle_message(s, idx, &msg);
                        }
                    } else if (n == 0) {
                        /* 对端关闭 */
                        disconnect_client(s, idx);
                        break;
                    } else {
                        if (errno == EAGAIN || errno == EWOULDBLOCK) {
                            /* 本轮数据读取完毕 */
                            break;
                        }
                        /* 读取错误 */
                        perror("[SERVER] recv()");
                        disconnect_client(s, idx);
                        break;
                    }
                }
            }
        }

        /* ===== 2. 游戏tick ===== */
        uint32_t now = get_time_ms();
        if (s->game_running &&
            (now - s->last_tick_time >= s->tick_interval_ms)) {

            /* 权威游戏逻辑 */
            game_tick(&s->world);

            /* 广播游戏状态 */
            broadcast_game_state(s);

            s->last_tick_time = now;

            /* 检查游戏结束: 所有蛇都死亡才结束 (最后一条蛇存活时游戏继续) */
            int alive = game_alive_snake_count(&s->world);
            if (alive == 0) {
                end_game(s);
                /* 重新开局统一由下方"自动开始"逻辑处理
                   (end_game已清零ready_count, 玩家重新点Ready后自然触发) */
            }
        }

        /* ===== 3. 尝试自动开始游戏 =====
         * 规则: 房间内所有玩家都必须Ready才能开始 (≥2人),
         * 否则第三个玩家永远无法加入进行中的游戏 */
        if (!s->game_running) {
            int room = room_client_count(s);
            if (s->ready_count >= 2 && s->ready_count >= room) {
                start_game(s);
            }
        }

        /* ===== 4. 心跳超时检查 ===== */
        now = get_time_ms();
        for (int i = 0; i < NET_MAX_CLIENTS; i++) {
            if (s->clients[i].active &&
                now - s->clients[i].last_heartbeat > NET_TIMEOUT_MS) {
                printf("[SERVER] Client %d heartbeat timeout (%ums)\n",
                       s->clients[i].fd, NET_TIMEOUT_MS);
                disconnect_client(s, i);
            }
        }
    }
}

void server_close(server_t *s)
{
    if (!s) return;

    printf("[SERVER] Shutting down...\n");

    /* 断开所有客户端 */
    for (int i = 0; i < NET_MAX_CLIENTS; i++) {
        if (s->clients[i].active) {
            disconnect_client(s, i);
        }
    }

    /* 关闭epoll */
    if (s->epoll_fd >= 0) {
        close(s->epoll_fd);
        s->epoll_fd = -1;
    }

    /* 关闭监听socket */
    if (s->listen_fd >= 0) {
        close(s->listen_fd);
        s->listen_fd = -1;
    }

    printf("[SERVER] Closed\n");
}
