/**
 * @file file_io.h
 * @brief 文件IO模块 - 账户管理、历史记录、配置文件
 *
 * 使用二进制记录文件 + CRC32校验存储用户数据和游戏记录。
 * 文本INI格式存储配置。密码明文存储（学习项目）。
 *
 * 文件格式:
 *   accounts.dat  - 账户文件 (固定80字节记录 + CRC32)
 *   history.dat   - 历史记录文件 (固定184字节记录 + CRC32)
 *   config.ini    - 配置文件 (文本INI)
 */

#ifndef FILE_IO_H
#define FILE_IO_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <time.h>

/* ==================== 常量 ==================== */

#define FILE_ACCOUNTS_FILENAME  "accounts.dat"
#define FILE_HISTORY_FILENAME   "history.dat"
#define FILE_CONFIG_FILENAME    "config.ini"

#define FILE_MAX_USERNAME_LEN   31
#define FILE_MAX_PASSWORD_LEN   31
#define FILE_MAX_RECORDS        10000

/* ==================== 用户账户 ==================== */

/**
 * @brief 用户账户记录 (磁盘格式, 80字节)
 */
typedef struct __attribute__((packed)) {
    char     username[32];              /* 用户名 (31+null) */
    char     password[32];              /* 明文密码 (31+null) */
    uint32_t user_id;
    uint32_t created_at;                /* Unix时间戳 */
    uint32_t last_login;
    uint32_t total_games;
    uint32_t total_score;
    uint32_t highest_score;
    uint8_t  flags;                     /* bit0: online, bit1: banned */
    uint8_t  reserved[7];
} account_record_t;
_Static_assert(sizeof(account_record_t) == 96, "account_record_t size mismatch");

/* 账户文件头 (32字节) */
typedef struct __attribute__((packed)) {
    uint8_t  magic[2];                  /* 0x41 0x43 ("AC") */
    uint8_t  version;
    uint8_t  reserved1;
    uint32_t record_count;
    uint32_t next_user_id;
    uint8_t  reserved2[20];
} accounts_header_t;
_Static_assert(sizeof(accounts_header_t) == 32, "accounts_header_t size mismatch");

/* ==================== 历史记录 ==================== */

/**
 * @brief 游戏历史记录 (磁盘格式, 184字节)
 */
typedef struct __attribute__((packed)) {
    uint32_t game_id;
    uint32_t timestamp;                 /* Unix时间戳 */
    uint8_t  player_count;
    char     usernames[4][32];          /* 4个玩家名 */
    uint32_t scores[4];                 /* 4个玩家分数 */
    uint32_t snake_lengths[4];          /* 蛇最终长度 */
    uint16_t duration_sec;              /* 游戏时长 */
    uint8_t  winner_idx;                /* 胜利者索引 (0-3) */
    uint8_t  reserved[12];
} history_record_t;
_Static_assert(sizeof(history_record_t) == 184, "history_record_t size mismatch");

/* 历史文件头 (32字节) */
typedef struct __attribute__((packed)) {
    uint8_t  magic[2];                  /* 0x48 0x49 ("HI") */
    uint8_t  version;
    uint8_t  reserved1;
    uint32_t record_count;
    uint32_t next_game_id;
    uint8_t  reserved2[20];
} history_header_t;
_Static_assert(sizeof(history_header_t) == 32, "history_header_t size mismatch");

/* ==================== 排行榜条目 (运行时) ==================== */

typedef struct {
    char     username[32];
    uint32_t highest_score;
    uint32_t total_score;
    uint32_t total_games;
    uint32_t last_login;
} ranking_entry_t;

#define RANKING_TOP_N  10

/* ==================== 配置文件 ==================== */

typedef struct {
    char     server_ip[64];
    uint16_t server_port;
    char     player_name[32];
    uint8_t  preferred_color;
    uint8_t  grid_width;
    uint8_t  grid_height;
    uint16_t tick_interval_ms;
    bool     show_grid;
    uint8_t  cell_size;
} app_config_t;

/* ==================== 账户管理 API ==================== */

bool file_accounts_init(void);
bool file_account_exists(const char *username);
bool file_account_register(const char *username, const char *password);
bool file_account_login(const char *username, const char *password,
                        account_record_t *out_record);
bool file_account_update_stats(const char *username, uint32_t score, bool is_win);
int  file_account_get_ranking(ranking_entry_t *out_entries, int max_entries);

/* ==================== 历史记录 API ==================== */

bool     file_history_init(void);
bool     file_history_add(const history_record_t *record);
int      file_history_get(const char *username,
                          history_record_t *out_records, int max_records);
uint32_t file_history_count(void);

/* ==================== 配置文件 API ==================== */

bool file_config_load(app_config_t *cfg);
bool file_config_save(const app_config_t *cfg);
void file_config_default(app_config_t *cfg);

#endif /* FILE_IO_H */
