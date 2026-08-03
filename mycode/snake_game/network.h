/**
 * @file network.h
 * @brief 网络通信模块 — 公共定义、消息类型、序列化
 *
 * 客户端(Windows/select)和服务端(Linux/epoll)共享此头文件。
 * 二进制协议: 6字节头 + 可变数据体。
 *
 * 消息格式:
 *   Magic[2] | Version[1] | Type[1] | PayloadLen[2] | Data[0..512]
 *   0x53 0x4E ("SN")                 大端序           可变长
 */

#ifndef NETWORK_H
#define NETWORK_H

#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include "game_core.h"

/* ==================== 平台Socket类型 ==================== */
#ifdef _WIN32
    /* Windows: SOCKET is UINT_PTR (64-bit on Win64), use uintptr_t to match */
    #include <stdint.h>
    typedef uintptr_t net_sock_t;
    #define NET_SOCK_INVALID  ((net_sock_t)(~((uintptr_t)0)))
#else
    /* Linux: file descriptor is int */
    typedef int net_sock_t;
    #define NET_SOCK_INVALID  ((net_sock_t)(-1))
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* ==================== 网络常量 ==================== */

#define NET_PORT              8848
/* 2048: 足够容纳4条蛇全量状态 (每条蛇~9+256*4=1033B) 但去除网格(1200B)后足够 */
#define NET_MAX_DATA_SIZE     2048
#define NET_HEADER_SIZE       6       /* magic(2) + version(1) + type(1) + len(2) */
#define NET_MAX_MSG_SIZE      (NET_HEADER_SIZE + NET_MAX_DATA_SIZE)  /* 2054 */
#define NET_HEARTBEAT_MS      5000
#define NET_TIMEOUT_MS        30000
#define NET_MAX_CLIENTS       4

#define NET_MAGIC_0           0x53    /* 'S' */
#define NET_MAGIC_1           0x4E    /* 'N' */
#define NET_PROTO_VERSION     1

/* ==================== 消息类型枚举 ==================== */

typedef enum {
    MSG_LOGIN_REQ       = 0x01,   /* C→S: 登录请求 */
    MSG_LOGIN_RESP      = 0x02,   /* S→C: 登录响应 */
    MSG_REGISTER_REQ    = 0x03,   /* C→S: 注册请求 */
    MSG_REGISTER_RESP   = 0x04,   /* S→C: 注册响应 */
    MSG_GAME_STATE      = 0x05,   /* S→C: 全量游戏状态 */
    MSG_DIRECTION       = 0x06,   /* C→S: 方向变更 */
    MSG_SNAKE_SPAWN     = 0x07,   /* S→C: 新蛇出生 */
    MSG_SNAKE_DEATH     = 0x08,   /* S→C: 蛇死亡 */
    MSG_FOOD_EATEN      = 0x09,   /* S→C: 食物被吃 */
    MSG_SCORE_UPDATE    = 0x0A,   /* S→C: 分数更新 */
    MSG_HEARTBEAT       = 0x0B,   /* 双向: 心跳 */
    MSG_DISCONNECT      = 0x0C,   /* 双向: 断开 */
    MSG_READY           = 0x0D,   /* C→S: 玩家准备就绪 */
    MSG_GAME_START      = 0x0E,   /* S→C: 游戏开始 */
    MSG_JOIN_REQ        = 0x0F,   /* C→S: 请求加入游戏房间 */
    MSG_JOIN_RESP       = 0x10,   /* S→C: 加入响应 */
    MSG_PLAYER_JOINED   = 0x11,   /* S→C: 新玩家加入通知 */
    MSG_PLAYER_LEFT     = 0x12,   /* S→C: 玩家离开通知 */
} net_msg_type_t;

/* ==================== 网络消息结构 ==================== */

/**
 * @brief 网络消息 (不packed，手动序列化以确保跨平台安全)
 */
typedef struct {
    uint8_t  magic[2];          /* 0x53 0x4E */
    uint8_t  version;           /* 协议版本 */
    uint8_t  type;              /* net_msg_type_t */
    uint16_t payload_len;       /* 数据体长度 (网络大端序) */
    uint8_t  data[NET_MAX_DATA_SIZE];
} net_message_t;

/* ==================== 消息数据体结构 ==================== */

/* --- 登录请求 (C→S) --- */
typedef struct {
    char     username[32];
    char     password[32];
} msg_login_req_t;

/* --- 登录响应 (S→C) --- */
typedef struct {
    uint8_t  success;           /* 0=失败 1=成功 */
    uint8_t  player_id;         /* 服务端分配的玩家ID */
    char     message[64];       /* 欢迎语或错误信息 */
} msg_login_resp_t;

/* --- 注册请求 (C→S) --- */
typedef struct {
    char     username[32];
    char     password[32];
} msg_register_req_t;

/* --- 注册响应 (S→C) --- */
typedef struct {
    uint8_t  success;
    char     message[64];
} msg_register_resp_t;

/* --- 方向变更 (C→S) --- */
typedef struct {
    uint8_t  direction;         /* direction_t */
    uint8_t  player_id;
} msg_direction_t;

/* --- 蛇出生通知 (S→C) --- */
typedef struct {
    uint8_t  player_id;
    uint8_t  start_x;
    uint8_t  start_y;
    uint8_t  init_dir;
    uint16_t init_length;
} msg_snake_spawn_t;

/* --- 蛇死亡通知 (S→C) --- */
typedef struct {
    uint8_t  player_id;
    uint8_t  reason;            /* 0=撞墙 1=撞蛇 2=断线 */
} msg_snake_death_t;

/* --- 食物被吃 (S→C) --- */
typedef struct {
    uint8_t  player_id;
    uint32_t new_score;
    uint8_t  food_x;
    uint8_t  food_y;
} msg_food_eaten_t;

/* --- 分数更新 (S→C) --- */
typedef struct {
    uint8_t  count;             /* 玩家数 */
    uint32_t scores[4];         /* 各玩家分数 */
} msg_score_update_t;

/* --- 心跳 (双向) --- */
typedef struct {
    uint32_t timestamp;
} msg_heartbeat_t;

/* --- 准备就绪 (C→S) --- */
typedef struct {
    uint8_t  ready;             /* 0=取消 1=准备 */
} msg_ready_t;

/* --- 游戏开始 (S→C) --- */
typedef struct {
    uint8_t  player_count;
    uint8_t  player_ids[4];
    uint8_t  grid_width;
    uint8_t  grid_height;
    uint16_t tick_ms;
} msg_game_start_t;

/* --- 加入请求 (C→S) --- */
typedef struct {
    char     username[32];
} msg_join_req_t;

/* --- 加入响应 (S→C) --- */
typedef struct {
    uint8_t  success;
    uint8_t  assigned_id;
    uint8_t  player_count;
    char     usernames[4][32];   /* 当前房间玩家列表 */
} msg_join_resp_t;

/* --- 玩家加入通知 (S→C) --- */
typedef struct {
    uint8_t  player_id;
    char     username[32];
} msg_player_joined_t;

/* --- 玩家离开通知 (S→C) --- */
typedef struct {
    uint8_t  player_id;
    char     username[32];
} msg_player_left_t;

/* ==================== 大端序读写内联函数 ==================== */

/** 写入大端序 uint16 */
static inline void net_write_u16(uint8_t *buf, uint16_t val)
{
    buf[0] = (uint8_t)((val >> 8) & 0xFF);
    buf[1] = (uint8_t)(val & 0xFF);
}

/** 读取大端序 uint16 */
static inline uint16_t net_read_u16(const uint8_t *buf)
{
    return (uint16_t)(((uint16_t)buf[0] << 8) | (uint16_t)buf[1]);
}

/** 写入大端序 uint32 */
static inline void net_write_u32(uint8_t *buf, uint32_t val)
{
    buf[0] = (uint8_t)((val >> 24) & 0xFF);
    buf[1] = (uint8_t)((val >> 16) & 0xFF);
    buf[2] = (uint8_t)((val >> 8) & 0xFF);
    buf[3] = (uint8_t)(val & 0xFF);
}

/** 读取大端序 uint32 */
static inline uint32_t net_read_u32(const uint8_t *buf)
{
    return ((uint32_t)buf[0] << 24) |
           ((uint32_t)buf[1] << 16) |
           ((uint32_t)buf[2] << 8)  |
           (uint32_t)buf[3];
}

/* ==================== 消息构建与校验 ==================== */

/**
 * @brief 构建一条网络消息
 * @param msg  [out] 输出消息
 * @param type 消息类型
 * @param data 数据体指针 (可为NULL)
 * @param len  数据体长度
 */
static inline void net_msg_build(net_message_t *msg, uint8_t type,
                                  const void *data, uint16_t len)
{
    memset(msg, 0, sizeof(*msg));
    msg->magic[0] = NET_MAGIC_0;
    msg->magic[1] = NET_MAGIC_1;
    msg->version  = NET_PROTO_VERSION;
    msg->type     = type;
    if (data && len > 0 && len <= NET_MAX_DATA_SIZE) {
        msg->payload_len = len;
        memcpy(msg->data, data, len);
    } else {
        msg->payload_len = 0;
    }
}

/**
 * @brief 验证收到消息的合法性
 * @param msg      收到的消息
 * @param recv_len 实际接收到的字节数
 * @return true=有效, false=损坏/版本不匹配/不完整
 */
static inline bool net_msg_validate(const net_message_t *msg, int recv_len)
{
    if (recv_len < NET_HEADER_SIZE) return false;
    if (msg->magic[0] != NET_MAGIC_0 || msg->magic[1] != NET_MAGIC_1)
        return false;
    if (msg->version != NET_PROTO_VERSION) return false;
    if (msg->payload_len > NET_MAX_DATA_SIZE) return false;
    if (recv_len < NET_HEADER_SIZE + (int)msg->payload_len) return false;
    return true;
}

/**
 * @brief 获取消息类型名称 (调试用)
 */
static inline const char *net_msg_type_name(uint8_t type)
{
    switch (type) {
        case MSG_LOGIN_REQ:     return "LOGIN_REQ";
        case MSG_LOGIN_RESP:    return "LOGIN_RESP";
        case MSG_REGISTER_REQ:  return "REGISTER_REQ";
        case MSG_REGISTER_RESP: return "REGISTER_RESP";
        case MSG_GAME_STATE:    return "GAME_STATE";
        case MSG_DIRECTION:     return "DIRECTION";
        case MSG_SNAKE_SPAWN:   return "SNAKE_SPAWN";
        case MSG_SNAKE_DEATH:   return "SNAKE_DEATH";
        case MSG_FOOD_EATEN:    return "FOOD_EATEN";
        case MSG_SCORE_UPDATE:  return "SCORE_UPDATE";
        case MSG_HEARTBEAT:     return "HEARTBEAT";
        case MSG_DISCONNECT:    return "DISCONNECT";
        case MSG_READY:         return "READY";
        case MSG_GAME_START:    return "GAME_START";
        case MSG_JOIN_REQ:      return "JOIN_REQ";
        case MSG_JOIN_RESP:     return "JOIN_RESP";
        case MSG_PLAYER_JOINED: return "PLAYER_JOINED";
        case MSG_PLAYER_LEFT:   return "PLAYER_LEFT";
        default:                return "UNKNOWN";
    }
}

/* ==================== 游戏状态序列化/反序列化 ==================== */

/**
 * @brief 将 game_world_t 序列化为紧凑字节流
 *
 * ★ 不包含网格数据 (省1200字节) — 客户端反序列化后调用 game_rebuild_grid() 重建。
 *
 * 格式:
 *   tick_count(4) phase(1) snake_count(1) food_x(1) food_y(1) food_value(4)
 *   For each snake (按player_id槽位遍历, 跳过从未出生的槽位):
 *     player_id(1) alive(1) length(2) dir(1) score(4)
 *     body[length]: x(2) y(2) per segment
 *
 * ★ 重要: snakes[] 是按 player_id 索引的稀疏数组 (槽位可能不连续,
 *   如玩家A未ready、B/C ready 开局时只有槽位1、2有蛇)。
 *   必须遍历固定 MAX_PLAYERS 个槽位而非 snake_count,
 *   否则空洞处会序列化出垃圾蛇、后面的真实蛇被截断。
 *
 * @param world   游戏世界
 * @param data    [out] 输出缓冲区
 * @param max_len 缓冲区最大字节数
 * @return 实际写入字节数, 0=缓冲区不够
 */
static inline uint16_t net_serialize_game_state(const game_world_t *world,
                                                  uint8_t *data, uint16_t max_len)
{
    /* 预估所需大小 */
    uint16_t needed = 4 + 1 + 1 + 1 + 1 + 4; /* header: 12 bytes */
    uint8_t  valid = 0;
    for (int i = 0; i < MAX_PLAYERS; i++) {
        const snake_t *s = &world->snakes[i];
        if (s->length == 0) continue;          /* 从未出生 (槽位空洞) */
        valid++;
        needed += 1 + 1 + 2 + 1 + 4;           /* snake header: 9 bytes */
        needed += (uint16_t)(s->length * 4);   /* body: x(2)+y(2) per segment */
    }

    if (needed > max_len) return 0;

    uint8_t *p = data;

    /* 游戏头部 */
    net_write_u32(p, world->tick_count); p += 4;
    *p++ = (uint8_t)world->phase;
    *p++ = valid;
    *p++ = (uint8_t)world->food.x;
    *p++ = (uint8_t)world->food.y;
    net_write_u32(p, world->food_value); p += 4;

    /* 每条蛇的数据 (固定遍历所有槽位, 显式写player_id) */
    for (int i = 0; i < MAX_PLAYERS; i++) {
        const snake_t *s = &world->snakes[i];
        if (s->length == 0) continue;
        *p++ = s->player_id;
        *p++ = s->alive ? 1 : 0;
        net_write_u16(p, s->length);       p += 2;
        *p++ = (uint8_t)s->dir;
        net_write_u32(p, s->score);        p += 4;

        /* 蛇身坐标: 从tail开始遍历length个段 */
        uint16_t idx = s->tail;
        for (uint16_t j = 0; j < s->length; j++) {
            net_write_u16(p, (uint16_t)s->body[idx].x); p += 2;
            net_write_u16(p, (uint16_t)s->body[idx].y); p += 2;
            idx = (idx + 1) % SNAKE_MAX_LENGTH;
        }
    }

    return (uint16_t)(p - data);
}

/**
 * @brief 反序列化字节流 → game_world_t
 * @param data     输入字节流
 * @param data_len 字节流长度
 * @param world    [out] 输出的游戏世界
 * @return true=成功
 */
static inline bool net_deserialize_game_state(const uint8_t *data, uint16_t data_len,
                                                game_world_t *world)
{
    if (!data || data_len < 12) return false;

    const uint8_t *p = data;
    const uint8_t *end = data + data_len;

    memset(world, 0, sizeof(*world));

    /* 游戏头部 */
    world->tick_count  = net_read_u32(p); p += 4;
    world->phase        = (game_phase_t)*p++;
    world->snake_count  = *p++;
    if (world->snake_count > MAX_PLAYERS) return false;

    world->food.x       = (int32_t)*p++;
    world->food.y       = (int32_t)*p++;
    world->food_value   = net_read_u32(p); p += 4;

    /* 每条蛇 (★ 按读到的player_id索引写入, 保持与服务端槽位语义一致) */
    for (int i = 0; i < world->snake_count; i++) {
        if (p + 9 > end) return false;

        uint8_t pid = *p++;
        if (pid >= MAX_PLAYERS) return false;

        snake_t *s = &world->snakes[pid];
        memset(s, 0, sizeof(*s));

        s->player_id = pid;
        s->alive     = (*p++ != 0);
        s->length    = net_read_u16(p); p += 2;
        if (s->length > SNAKE_MAX_LENGTH) return false;
        s->dir       = (direction_t)*p++;
        s->next_dir  = s->dir;
        s->score     = net_read_u32(p); p += 4;

        /* 蛇身坐标 */
        if (p + (uint16_t)s->length * 4 > end) return false;

        s->head = 0;
        s->tail = 0;
        for (uint16_t j = 0; j < s->length; j++) {
            int32_t x = (int32_t)(int16_t)net_read_u16(p); p += 2;
            int32_t y = (int32_t)(int16_t)net_read_u16(p); p += 2;
            s->body[s->head].x = x;
            s->body[s->head].y = y;
            s->head = (s->head + 1) % SNAKE_MAX_LENGTH;
        }
    }

    /* 网格从蛇身数据重建 (序列化不含网格) */
    game_rebuild_grid(world);

    return true;
}

#ifdef __cplusplus
}
#endif

#endif /* NETWORK_H */
