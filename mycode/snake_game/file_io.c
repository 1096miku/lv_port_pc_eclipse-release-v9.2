/**
 * @file file_io.c
 * @brief 文件IO模块实现 - 明文密码存储
 *
 * 账户文件 (accounts.dat):
 *   [32字节文件头] [N × 96字节记录] [4字节CRC32]
 *
 * 历史文件 (history.dat):
 *   [32字节文件头] [N × 184字节记录] [4字节CRC32]
 *
 * 配置文件 (config.ini): 文本INI格式
 */

#include "file_io.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <time.h>

/* ==================== CRC32 ==================== */

static uint32_t crc32_compute(const uint8_t *data, size_t len)
{
    static const uint32_t table[256] = {
        0x00000000,0x77073096,0xEE0E612C,0x990951BA,0x076DC419,0x706AF48F,
        0xE963A535,0x9E6495A3,0x0EDB8832,0x79DCB8A4,0xE0D5E91E,0x97D2D988,
        0x09B64C2B,0x7EB17CBD,0xE7B82D07,0x90BF1D91,0x1DB71064,0x6AB020F2,
        0xF3B97148,0x84BE41DE,0x1ADAD47D,0x6DDDE4EB,0xF4D4B551,0x83D385C7,
        0x136C9856,0x646BA8C0,0xFD62F97A,0x8A65C9EC,0x14015C4F,0x63066CD9,
        0xFA0F3D63,0x8D080DF5,0x3B6E20C8,0x4C69105E,0xD56041E4,0xA2677172,
        0x3C03E4D1,0x4B04D447,0xD20D85FD,0xA50AB56B,0x35B5A8FA,0x42B2986C,
        0xDBBBC9D6,0xACBCF940,0x32D86CE3,0x45DF5C75,0xDCD60DCF,0xABD13D59,
        0x26D930AC,0x51DE003A,0xC8D75180,0xBFD06116,0x21B4F4B5,0x56B3C423,
        0xCFBA9599,0xB8BDA50F,0x2802B89E,0x5F058808,0xC60CD9B2,0xB10BE924,
        0x2F6F7C87,0x58684C11,0xC1611DAB,0xB6662D3D,0x76DC4190,0x01DB7106,
        0x98D220BC,0xEFD5102A,0x71B18589,0x06B6B51F,0x9FBFE4A5,0xE8B8D433,
        0x7807C9A2,0x0F00F934,0x9609A88E,0xE10E9818,0x7F6A0DBB,0x086D3D2D,
        0x91646C97,0xE6635C01,0x6B6B51F4,0x1C6C6162,0x856530D8,0xF262004E,
        0x6C0695ED,0x1B01A57B,0x8208F4C1,0xF50FC457,0x65B0D9C6,0x12B7E950,
        0x8BBEB8EA,0xFCB9887C,0x62DD1DDF,0x15DA2D49,0x8CD37CF3,0xFBD44C65,
        0x4DB26158,0x3AB551CE,0xA3BC0074,0xD4BB30E2,0x4ADFA541,0x3DD895D7,
        0xA4D1C46D,0xD3D6F4FB,0x4369E96A,0x346ED9FC,0xAD678846,0xDA60B8D0,
        0x44042D73,0x33031DE5,0xAA0A4C5F,0xDD0D7CC9,0x5005713C,0x270241AA,
        0xBE0B1010,0xC90C2086,0x5768B525,0x206F85B3,0xB966D409,0xCE61E49F,
        0x5EDEF90E,0x29D9C998,0xB0D09822,0xC7D7A8B4,0x59B33D17,0x2EB40D81,
        0xB7BD5C3B,0xC0BA6CAD,0xEDB88320,0x9ABFB3B6,0x03B6E20C,0x74B1D29A,
        0xEAD54739,0x9DD277AF,0x04DB2615,0x73DC1683,0xE3630B12,0x94643B84,
        0x0D6D6A3E,0x7A6A5AA8,0xE40ECF0B,0x9309FF9D,0x0A00AE27,0x7D079EB1,
        0xF00F9344,0x8708A3D2,0x1E01F268,0x6906C2FE,0xF762575D,0x806567CB,
        0x196C3671,0x6E6B06E7,0xFED41B76,0x89D32BE0,0x10DA7A5A,0x67DD4ACC,
        0xF9B9DF6F,0x8EBEEFF9,0x17B7BE43,0x60B08ED5,0xD6D6A3E8,0xA1D1937E,
        0x38D8C2C4,0x4FDFF252,0xD1BB67F1,0xA6BC5767,0x3FB506DD,0x48B2364B,
        0xD80D2BDA,0xAF0A1B4C,0x36034AF6,0x41047A60,0xDF60EFC3,0xA867DF55,
        0x316E8EEF,0x4669BE79,0xCB61B38C,0xBC66831A,0xCC0C7795,0xBB0B4703,
        0x220216B9,0x5505262F,0xC5BA3BBE,0xB2BD0B28,0x2BB45A92,0x5CB30A04,
        0xC2D7FFA7,0xB5D0CF31,0x2CD99E8B,0x5BDEAE1D,0x9B64C2B0,0xEC63F226,
        0x756AA39C,0x026D930A,0x9C0906A9,0xEB0E363F,0x72076785,0x05005713,
        0x95BF4A82,0xE2B87A14,0x7BB12BAE,0x0CB61B38,0x92D28E9B,0xE5D5BE0D,
        0x7CDCEFB7,0x0BDBDF21,0x86D3D2D4,0xF1D4E242,0x68DDB3F8,0x1FDA836E,
        0x81BE16CD,0xF6B9265B,0x6FB077E1,0x18B74777,0x88085AE6,0xFF0F6A70,
        0x66063BCA,0x11010B5C,0x8F659EFF,0xF862AE69,0x616BFFD3,0x166CCF45,
        0xA00AE278,0xD70DD2EE,0x4E048354,0x3903B3C2,0xA7672661,0xD06016F7,
        0x4969474D,0x3E6E77DB,0xAED16A4A,0xD9D65ADC,0x40DF0B66,0x37D83BF0,
        0xA9BCAE53,0xDEBB9EC5,0x47B2CF7F,0x30B5FFE9,0xBDBDF21C,0xCABAC28A,
        0x53B39330,0x24B4A3A6,0xBAD03605,0xCDD70693,0x54DE5729,0x23D967BF,
        0xB3667A2E,0xC4614AB8,0x5D681B02,0x2A6F2B94,0xB40BBE37,0xC30C8EA1,
        0x5A05DF1B,0x2D02EF8D
    };
    uint32_t crc = 0xFFFFFFFF;
    for (size_t i = 0; i < len; i++) {
        crc = table[(crc ^ data[i]) & 0xFF] ^ (crc >> 8);
    }
    return crc ^ 0xFFFFFFFF;
}

static bool crc32_verify(FILE *f)
{
    long pos = ftell(f);
    fseek(f, 0, SEEK_END);
    long file_size = ftell(f);
    fseek(f, 0, SEEK_SET);

    if (file_size < 4) { fseek(f, pos, SEEK_SET); return false; }

    uint8_t *buf = (uint8_t *)malloc((size_t)(file_size - 4));
    if (!buf) { fseek(f, pos, SEEK_SET); return false; }

    if (fread(buf, 1, (size_t)(file_size - 4), f) != (size_t)(file_size - 4)) {
        free(buf); fseek(f, pos, SEEK_SET); return false;
    }

    uint32_t stored_crc;
    if (fread(&stored_crc, sizeof(stored_crc), 1, f) != 1) {
        free(buf); fseek(f, pos, SEEK_SET); return false;
    }

    uint32_t computed = crc32_compute(buf, (size_t)(file_size - 4));
    free(buf);
    fseek(f, pos, SEEK_SET);
    return computed == stored_crc;
}

/**
 * @brief 将CRC写入文件。假设文件尾部4字节为旧CRC（或垃圾），将其覆盖。
 * @param f        已打开的文件
 * @param data_size 有效数据的字节数（不含旧CRC）
 */
static bool crc32_overwrite_tail_crc(FILE *f, long data_size)
{
    if (data_size <= 0) return false;

    uint8_t *buf = (uint8_t *)malloc((size_t)data_size);
    if (!buf) return false;

    fseek(f, 0, SEEK_SET);
    if (fread(buf, 1, (size_t)data_size, f) != (size_t)data_size) {
        free(buf); return false;
    }

    uint32_t crc = crc32_compute(buf, (size_t)data_size);
    free(buf);

    /* 在 data_size 位置写入新CRC（覆盖旧CRC或追加） */
    fseek(f, data_size, SEEK_SET);
    return fwrite(&crc, sizeof(crc), 1, f) == 1;
}

/* ==================== 文件路径 ==================== */

static void get_file_path(const char *filename, char *out, size_t out_size)
{
    snprintf(out, out_size, "%s", filename);
}

/* ==================== 账户文件 ==================== */

bool file_accounts_init(void)
{
    char path[256];
    get_file_path(FILE_ACCOUNTS_FILENAME, path, sizeof(path));

    FILE *f = fopen(path, "rb+");
    if (f != NULL) {
        bool valid = crc32_verify(f);
        fclose(f);
        return valid;
    }

    f = fopen(path, "wb+");
    if (!f) return false;

    accounts_header_t header;
    memset(&header, 0, sizeof(header));
    header.magic[0] = 0x41;
    header.magic[1] = 0x43;
    header.version  = 1;
    header.record_count = 0;
    header.next_user_id = 1;

    fwrite(&header, sizeof(header), 1, f);
    bool ok = crc32_overwrite_tail_crc(f, (long)sizeof(accounts_header_t));
    fclose(f);
    return ok;
}

bool file_account_exists(const char *username)
{
    char path[256];
    get_file_path(FILE_ACCOUNTS_FILENAME, path, sizeof(path));

    FILE *f = fopen(path, "rb");
    if (!f) return false;
    if (!crc32_verify(f)) { fclose(f); return false; }

    accounts_header_t header;
    fseek(f, 0, SEEK_SET);
    fread(&header, sizeof(header), 1, f);

    account_record_t rec;
    for (uint32_t i = 0; i < header.record_count; i++) {
        if (fread(&rec, sizeof(rec), 1, f) != 1) break;
        if (strcmp(rec.username, username) == 0) { fclose(f); return true; }
    }
    fclose(f);
    return false;
}

bool file_account_register(const char *username, const char *password)
{
    if (file_account_exists(username)) return false;

    char path[256];
    get_file_path(FILE_ACCOUNTS_FILENAME, path, sizeof(path));

    FILE *f = fopen(path, "rb+");
    if (!f) {
        if (!file_accounts_init()) return false;
        f = fopen(path, "rb+");
        if (!f) return false;
    }
    if (!crc32_verify(f)) { fclose(f); return false; }

    accounts_header_t header;
    fseek(f, 0, SEEK_SET);
    fread(&header, sizeof(header), 1, f);

    account_record_t rec;
    memset(&rec, 0, sizeof(rec));
    strncpy(rec.username, username, sizeof(rec.username) - 1);
    strncpy(rec.password, password, sizeof(rec.password) - 1);
    rec.user_id    = header.next_user_id++;
    rec.created_at = (uint32_t)time(NULL);
    rec.last_login = rec.created_at;

    /* 跳到CRC32之前写入 */
    fseek(f, 0, SEEK_END);
    fseek(f, -4, SEEK_CUR);
    fwrite(&rec, sizeof(rec), 1, f);

    header.record_count++;
    fseek(f, 0, SEEK_SET);
    fwrite(&header, sizeof(header), 1, f);

    long data_size = (long)(sizeof(accounts_header_t) + header.record_count * sizeof(account_record_t));
    bool ok = crc32_overwrite_tail_crc(f, data_size);
    fclose(f);
    return ok;
}

bool file_account_login(const char *username, const char *password,
                        account_record_t *out_record)
{
    char path[256];
    get_file_path(FILE_ACCOUNTS_FILENAME, path, sizeof(path));

    FILE *f = fopen(path, "rb+");
    if (!f) return false;
    if (!crc32_verify(f)) { fclose(f); return false; }

    accounts_header_t header;
    fseek(f, 0, SEEK_SET);
    fread(&header, sizeof(header), 1, f);

    account_record_t rec;
    for (uint32_t i = 0; i < header.record_count; i++) {
        long rec_offset = (long)(sizeof(header) + i * sizeof(rec));
        fseek(f, rec_offset, SEEK_SET);
        if (fread(&rec, sizeof(rec), 1, f) != 1) break;

        if (strcmp(rec.username, username) == 0 &&
            strcmp(rec.password, password) == 0) {

            /* 更新最后登录时间 */
            rec.last_login = (uint32_t)time(NULL);
            fseek(f, rec_offset, SEEK_SET);
            fwrite(&rec, sizeof(rec), 1, f);

            /* CRC: 文件尾4字节为旧CRC，需用新CRC覆盖 */
            fseek(f, 0, SEEK_END);
            long file_sz = ftell(f);
            crc32_overwrite_tail_crc(f, file_sz - 4);

            if (out_record) memcpy(out_record, &rec, sizeof(rec));
            fclose(f);
            return true;
        }
    }
    fclose(f);
    return false;
}

bool file_account_update_stats(const char *username, uint32_t score, bool is_win)
{
    (void)is_win;

    char path[256];
    get_file_path(FILE_ACCOUNTS_FILENAME, path, sizeof(path));

    FILE *f = fopen(path, "rb+");
    if (!f) return false;
    if (!crc32_verify(f)) { fclose(f); return false; }

    accounts_header_t header;
    fseek(f, 0, SEEK_SET);
    fread(&header, sizeof(header), 1, f);

    account_record_t rec;
    for (uint32_t i = 0; i < header.record_count; i++) {
        long rec_offset = (long)(sizeof(header) + i * sizeof(rec));
        fseek(f, rec_offset, SEEK_SET);
        if (fread(&rec, sizeof(rec), 1, f) != 1) break;

        if (strcmp(rec.username, username) == 0) {
            rec.total_games++;
            rec.total_score += score;
            if (score > rec.highest_score) rec.highest_score = score;

            fseek(f, rec_offset, SEEK_SET);
            fwrite(&rec, sizeof(rec), 1, f);

            /* CRC: 文件尾4字节为旧CRC，需用新CRC覆盖 */
            fseek(f, 0, SEEK_END);
            long file_sz = ftell(f);
            crc32_overwrite_tail_crc(f, file_sz - 4);
            fclose(f);
            return true;
        }
    }
    fclose(f);
    return false;
}

int file_account_get_ranking(ranking_entry_t *out_entries, int max_entries)
{
    char path[256];
    get_file_path(FILE_ACCOUNTS_FILENAME, path, sizeof(path));

    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    if (!crc32_verify(f)) { fclose(f); return 0; }

    accounts_header_t header;
    fseek(f, 0, SEEK_SET);
    fread(&header, sizeof(header), 1, f);

    int total = (int)header.record_count;
    if (total <= 0) { fclose(f); return 0; }

    account_record_t *all = (account_record_t *)malloc(
        (size_t)total * sizeof(account_record_t));
    if (!all) { fclose(f); return 0; }
    fread(all, sizeof(account_record_t), (size_t)total, f);
    fclose(f);

    /* 填充排名 */
    int count = 0;
    for (int i = 0; i < total && count < max_entries; i++) {
        strncpy(out_entries[count].username, all[i].username, 31);
        out_entries[count].username[31] = '\0';
        out_entries[count].highest_score = all[i].highest_score;
        out_entries[count].total_score   = all[i].total_score;
        out_entries[count].total_games   = all[i].total_games;
        out_entries[count].last_login    = all[i].last_login;
        count++;
    }

    /* 冒泡排序：按最高分降序 */
    for (int i = 0; i < count - 1; i++) {
        for (int j = i + 1; j < count; j++) {
            if (out_entries[j].highest_score > out_entries[i].highest_score) {
                ranking_entry_t tmp = out_entries[i];
                out_entries[i] = out_entries[j];
                out_entries[j] = tmp;
            }
        }
    }

    free(all);
    return count;
}

/* ==================== 历史记录文件 ==================== */

bool file_history_init(void)
{
    char path[256];
    get_file_path(FILE_HISTORY_FILENAME, path, sizeof(path));

    FILE *f = fopen(path, "rb+");
    if (f != NULL) {
        bool valid = crc32_verify(f);
        fclose(f);
        return valid;
    }

    f = fopen(path, "wb+");
    if (!f) return false;

    history_header_t header;
    memset(&header, 0, sizeof(header));
    header.magic[0] = 0x48;
    header.magic[1] = 0x49;
    header.version = 1;

    fwrite(&header, sizeof(header), 1, f);
    bool ok = crc32_overwrite_tail_crc(f, (long)sizeof(history_header_t));
    fclose(f);
    return ok;
}

bool file_history_add(const history_record_t *record)
{
    char path[256];
    get_file_path(FILE_HISTORY_FILENAME, path, sizeof(path));

    FILE *f = fopen(path, "rb+");
    if (!f) {
        if (!file_history_init()) return false;
        f = fopen(path, "rb+");
        if (!f) return false;
    }
    if (!crc32_verify(f)) { fclose(f); return false; }

    history_header_t header;
    fseek(f, 0, SEEK_SET);
    fread(&header, sizeof(header), 1, f);

    /* 写入记录 */
    fseek(f, 0, SEEK_END);
    fseek(f, -4, SEEK_CUR);

    history_record_t rec = *record;
    rec.game_id = header.next_game_id++;
    fwrite(&rec, sizeof(rec), 1, f);

    header.record_count++;
    fseek(f, 0, SEEK_SET);
    fwrite(&header, sizeof(header), 1, f);

    long data_size = (long)(sizeof(history_header_t) + header.record_count * sizeof(history_record_t));
    bool ok = crc32_overwrite_tail_crc(f, data_size);
    fclose(f);
    return ok;
}

int file_history_get(const char *username,
                     history_record_t *out_records, int max_records)
{
    char path[256];
    get_file_path(FILE_HISTORY_FILENAME, path, sizeof(path));

    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    if (!crc32_verify(f)) { fclose(f); return 0; }

    history_header_t header;
    fseek(f, 0, SEEK_SET);
    fread(&header, sizeof(header), 1, f);

    int count = 0;
    history_record_t rec;
    for (uint32_t i = 0; i < header.record_count && count < max_records; i++) {
        if (fread(&rec, sizeof(rec), 1, f) != 1) break;

        if (username == NULL) {
            out_records[count++] = rec;
        } else {
            for (int j = 0; j < (int)rec.player_count && j < 4; j++) {
                if (strcmp(rec.usernames[j], username) == 0) {
                    out_records[count++] = rec;
                    break;
                }
            }
        }
    }
    fclose(f);
    return count;
}

uint32_t file_history_count(void)
{
    char path[256];
    get_file_path(FILE_HISTORY_FILENAME, path, sizeof(path));

    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    if (!crc32_verify(f)) { fclose(f); return 0; }

    history_header_t header;
    fseek(f, 0, SEEK_SET);
    fread(&header, sizeof(header), 1, f);
    fclose(f);
    return header.record_count;
}

/* ==================== 配置文件 ==================== */

void file_config_default(app_config_t *cfg)
{
    memset(cfg, 0, sizeof(*cfg));
    strcpy(cfg->server_ip, "127.0.0.1");
    cfg->server_port      = 8848;
    strcpy(cfg->player_name, "Player");
    cfg->preferred_color  = 0;
    cfg->grid_width       = 40;
    cfg->grid_height      = 30;
    cfg->tick_interval_ms = 150;
    cfg->show_grid        = true;
    cfg->cell_size        = 15;
}

static char *ini_get_value(const char *content, const char *section, const char *key)
{
    char section_tag[128];
    snprintf(section_tag, sizeof(section_tag), "[%s]", section);

    const char *sec_start = strstr(content, section_tag);
    if (!sec_start) return NULL;

    const char *key_pos = sec_start;
    char key_pattern[128];
    snprintf(key_pattern, sizeof(key_pattern), "\n%s", key);

    while ((key_pos = strstr(key_pos, key_pattern)) != NULL) {
        const char *next_sec = strstr(sec_start + 1, "\n[");
        if (next_sec && key_pos > next_sec) break;

        key_pos += strlen(key_pattern);
        while (*key_pos == ' ' || *key_pos == '=') key_pos++;

        const char *val_end = strchr(key_pos, '\n');
        if (!val_end) val_end = key_pos + strlen(key_pos);

        size_t len = (size_t)(val_end - key_pos);
        char *value = (char *)malloc(len + 1);
        if (!value) return NULL;

        /* trim trailing \r and spaces */
        while (len > 0 && (key_pos[len - 1] == '\r' || key_pos[len - 1] == ' ')) len--;
        memcpy(value, key_pos, len);
        value[len] = '\0';
        return value;
    }
    return NULL;
}

bool file_config_load(app_config_t *cfg)
{
    char path[256];
    get_file_path(FILE_CONFIG_FILENAME, path, sizeof(path));

    file_config_default(cfg);

    FILE *f = fopen(path, "r");
    if (!f) return file_config_save(cfg);  /* 创建默认配置 */

    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);

    if (size <= 0 || size > 8192) { fclose(f); return file_config_save(cfg); }

    char *content = (char *)malloc((size_t)size + 1);
    if (!content) { fclose(f); return false; }

    fread(content, 1, (size_t)size, f);
    content[size] = '\0';
    fclose(f);

    char *val;
    val = ini_get_value(content, "network", "server_ip");
    if (val) { strncpy(cfg->server_ip, val, 63); free(val); }
    val = ini_get_value(content, "network", "server_port");
    if (val) { cfg->server_port = (uint16_t)atoi(val); free(val); }
    val = ini_get_value(content, "player", "player_name");
    if (val) { strncpy(cfg->player_name, val, 31); free(val); }
    val = ini_get_value(content, "player", "preferred_color");
    if (val) { cfg->preferred_color = (uint8_t)atoi(val); free(val); }
    val = ini_get_value(content, "game", "grid_width");
    if (val) { cfg->grid_width = (uint8_t)atoi(val); free(val); }
    val = ini_get_value(content, "game", "grid_height");
    if (val) { cfg->grid_height = (uint8_t)atoi(val); free(val); }
    val = ini_get_value(content, "game", "tick_interval_ms");
    if (val) { cfg->tick_interval_ms = (uint16_t)atoi(val); free(val); }
    val = ini_get_value(content, "render", "show_grid");
    if (val) { cfg->show_grid = (strcmp(val, "true") == 0 || strcmp(val, "1") == 0); free(val); }
    val = ini_get_value(content, "render", "cell_size");
    if (val) { cfg->cell_size = (uint8_t)atoi(val); free(val); }

    free(content);
    return true;
}

bool file_config_save(const app_config_t *cfg)
{
    char path[256];
    get_file_path(FILE_CONFIG_FILENAME, path, sizeof(path));

    FILE *f = fopen(path, "w");
    if (!f) return false;

    fprintf(f, "[network]\nserver_ip = %s\nserver_port = %u\n\n", cfg->server_ip, cfg->server_port);
    fprintf(f, "[player]\nplayer_name = %s\npreferred_color = %u\n\n", cfg->player_name, cfg->preferred_color);
    fprintf(f, "[game]\ngrid_width = %u\ngrid_height = %u\ntick_interval_ms = %u\n\n",
            cfg->grid_width, cfg->grid_height, cfg->tick_interval_ms);
    fprintf(f, "[render]\nshow_grid = %s\ncell_size = %u\n\n",
            cfg->show_grid ? "true" : "false", cfg->cell_size);

    fclose(f);
    return true;
}
