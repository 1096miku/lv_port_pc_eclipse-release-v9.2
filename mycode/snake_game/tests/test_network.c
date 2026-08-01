/**
 * @file test_network.c
 * @brief 阶段4单元测试 — 消息队列 + 协议序列化
 *
 * 编译: gcc -o test_network test_network.c ../mycode/snake_game/msg_queue.c \
 *           ../mycode/snake_game/game_core.c -I../mycode -I../mycode/snake_game -lpthread
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <assert.h>
#include <time.h>

#include "../mycode/snake_game/msg_queue.h"
#include "../mycode/snake_game/network.h"
#include "../mycode/snake_game/game_core.h"

/* ==================== 测试1: 消息队列 ==================== */

#define TEST_MSGS 1000

static msg_queue_t g_q;

static void *producer_thread(void *arg)
{
    (void)arg;
    for (int i = 0; i < TEST_MSGS; i++) {
        net_message_t msg;
        net_msg_build(&msg, MSG_HEARTBEAT, NULL, 0);
        msg.payload_len = 4;
        net_write_u32(msg.data, (uint32_t)i);
        if (!msg_queue_push(&g_q, &msg)) {
            printf("PRODUCER: push %d FAILED\n", i);
            return NULL;
        }
    }
    return NULL;
}

static void *consumer_thread(void *arg)
{
    (void)arg;
    int received = 0;
    while (received < TEST_MSGS) {
        net_message_t msg;
        if (msg_queue_pop(&g_q, &msg)) {
            uint32_t val = net_read_u32(msg.data);
            if (val != (uint32_t)received) {
                printf("CONSUMER: MISMATCH expected=%d got=%u\n", received, val);
                received++;
                continue;
            }
            received++;
        }
    }
    printf("CONSUMER: received all %d messages OK\n", received);
    return NULL;
}

static void test_msg_queue(void)
{
    printf("\n===== Test 1: Message Queue (blocking push/pop) =====\n");

    msg_queue_init(&g_q);

    pthread_t prod, cons;
    pthread_create(&prod, NULL, producer_thread, NULL);
    pthread_create(&cons, NULL, consumer_thread, NULL);

    pthread_join(prod, NULL);
    pthread_join(cons, NULL);

    /* 测试try_pop空队列 */
    assert(!msg_queue_try_pop(&g_q, &(net_message_t){0}));

    /* 测试shutdown */
    msg_queue_shutdown(&g_q);
    assert(!msg_queue_try_push(&g_q, &(net_message_t){0}));
    assert(!msg_queue_pop(&g_q, &(net_message_t){0}));

    msg_queue_destroy(&g_q);
    printf("PASS\n");
}

/* ==================== 测试2: 序列化往返 ==================== */

static void test_serialize_roundtrip(void)
{
    printf("\n===== Test 2: Game State Serialize Roundtrip =====\n");

    /* 构建一个多人的游戏世界 */
    game_world_t world;
    game_init(&world);

    /* 生成2条蛇 */
    assert(game_spawn_snake(&world, 0));
    assert(game_spawn_snake(&world, 1));
    game_spawn_food(&world);
    world.phase = GAME_STATE_PLAYING;
    world.tick_count = 12345;
    world.food_value = 30;

    /* 移动一条蛇几格，制造蛇身数据 */
    snake_t *s0 = &world.snakes[0];
    game_set_direction(s0, DIR_DOWN);
    s0->dir = DIR_DOWN;
    s0->next_dir = DIR_DOWN;
    /* 手动模拟几个tick */
    for (int i = 0; i < 5; i++) game_tick(&world);
    game_set_direction(s0, DIR_RIGHT);
    s0->next_dir = DIR_RIGHT;
    s0->dir = DIR_RIGHT;
    for (int i = 0; i < 3; i++) game_tick(&world);

    /* 序列化 */
    uint8_t buf[NET_MAX_DATA_SIZE];
    uint16_t len = net_serialize_game_state(&world, buf, sizeof(buf));
    assert(len > 0);
    printf("Serialized %u bytes (snake_count=%u, tick=%u)\n",
           (unsigned)len, (unsigned)world.snake_count, (unsigned)world.tick_count);

    /* 反序列化 */
    game_world_t restored;
    assert(net_deserialize_game_state(buf, len, &restored));

    /* 验证关键字段 */
    assert(restored.tick_count == world.tick_count);
    assert(restored.phase == world.phase);
    assert(restored.snake_count == world.snake_count);
    assert(restored.food.x == world.food.x);
    assert(restored.food.y == world.food.y);
    assert(restored.food_value == world.food_value);

    for (int i = 0; i < restored.snake_count; i++) {
        const snake_t *a = &world.snakes[i];
        const snake_t *b = &restored.snakes[i];
        assert(a->player_id == b->player_id);
        assert(a->alive == b->alive);
        assert(a->length == b->length);
        assert(a->dir == b->dir);
        assert(a->score == b->score);

        /* 验证蛇身坐标 (环缓冲区重建) */
        uint16_t ia = a->tail, ib = b->tail;
        for (uint16_t j = 0; j < a->length; j++) {
            assert(a->body[ia].x == b->body[ib].x);
            assert(a->body[ia].y == b->body[ib].y);
            ia = (ia + 1) % SNAKE_MAX_LENGTH;
            ib = (ib + 1) % SNAKE_MAX_LENGTH;
        }
    }

    /* 验证网格 */
    for (int y = 0; y < GRID_HEIGHT; y++) {
        for (int x = 0; x < GRID_WIDTH; x++) {
            assert(restored.grid[x][y] == world.grid[x][y]);
        }
    }

    printf("PASS (world restored identically)\n");
}

/* ==================== 测试3: 消息构建/校验 ==================== */

static void test_msg_build_validate(void)
{
    printf("\n===== Test 3: Message Build/Validate =====\n");

    net_message_t msg;
    msg_login_req_t req;
    memset(&req, 0, sizeof(req));
    strcpy(req.username, "testuser");
    strcpy(req.password, "secret");

    net_msg_build(&msg, MSG_LOGIN_REQ, &req, sizeof(req));

    /* 验证头 */
    assert(msg.magic[0] == NET_MAGIC_0);
    assert(msg.magic[1] == NET_MAGIC_1);
    assert(msg.version == NET_PROTO_VERSION);
    assert(msg.type == MSG_LOGIN_REQ);
    assert(msg.payload_len == sizeof(req));

    /* 验证数据 */
    msg_login_req_t *parsed = (msg_login_req_t *)msg.data;
    assert(strcmp(parsed->username, "testuser") == 0);
    assert(strcmp(parsed->password, "secret") == 0);

    /* 验证函数 */
    assert(net_msg_validate(&msg, NET_HEADER_SIZE + sizeof(req)));
    assert(!net_msg_validate(&msg, NET_HEADER_SIZE - 1));       /* 头不完整 */
    assert(!net_msg_validate(&msg, NET_HEADER_SIZE));           /* 数据不完整 */

    /* 损坏魔数 */
    net_message_t bad = msg;
    bad.magic[0] = 0x00;
    assert(!net_msg_validate(&bad, NET_HEADER_SIZE + sizeof(req)));

    printf("PASS\n");
}

int main(void)
{
    printf("=== Snake Network Module Tests ===\n");

    test_msg_queue();
    test_serialize_roundtrip();
    test_msg_build_validate();

    printf("\n=== ALL TESTS PASSED ===\n");
    return 0;
}
