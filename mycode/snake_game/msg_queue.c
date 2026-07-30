/**
 * @file msg_queue.c
 * @brief 线程安全消息队列实现
 *
 * 标准生产者-消费者模式:
 *   - push = 生产者 (网络线程接收数据 → 写入recv_queue)
 *   - pop  = 消费者 (主线程 → 从recv_queue读取)
 *
 * 阻塞策略:
 *   - push: 队列满时等待cond信号 (消费者取走数据后发信号)
 *   - pop:  队列空时等待cond信号 (生产者放入数据后发信号)
 *   - shutdown: 唤醒所有等待者，之后所有操作返回false
 */

#include "msg_queue.h"
#include <stdio.h>

/* ==================== 初始化与销毁 ==================== */

void msg_queue_init(msg_queue_t *q)
{
    if (!q) return;
    memset(q, 0, sizeof(*q));
    pthread_mutex_init(&q->mutex, NULL);
    pthread_cond_init(&q->cond, NULL);
}

void msg_queue_destroy(msg_queue_t *q)
{
    if (!q) return;
    pthread_mutex_destroy(&q->mutex);
    pthread_cond_destroy(&q->cond);
}

/* ==================== 写入操作 ==================== */

bool msg_queue_push(msg_queue_t *q, const net_message_t *msg)
{
    if (!q || !msg) return false;

    pthread_mutex_lock(&q->mutex);

    /* 队列满时等待 */
    while (q->count >= MSG_QUEUE_SIZE && !q->shutdown) {
        pthread_cond_wait(&q->cond, &q->mutex);
    }

    if (q->shutdown) {
        pthread_mutex_unlock(&q->mutex);
        return false;
    }

    /* 写入数据 */
    q->buffer[q->head] = *msg;
    q->head = (q->head + 1) % MSG_QUEUE_SIZE;
    q->count++;

    /* 通知等待的消费者 */
    pthread_cond_broadcast(&q->cond);
    pthread_mutex_unlock(&q->mutex);

    return true;
}

bool msg_queue_try_push(msg_queue_t *q, const net_message_t *msg)
{
    if (!q || !msg) return false;

    pthread_mutex_lock(&q->mutex);

    if (q->shutdown || q->count >= MSG_QUEUE_SIZE) {
        pthread_mutex_unlock(&q->mutex);
        return false;
    }

    /* 写入数据 */
    q->buffer[q->head] = *msg;
    q->head = (q->head + 1) % MSG_QUEUE_SIZE;
    q->count++;

    /* 通知等待的消费者 */
    pthread_cond_broadcast(&q->cond);
    pthread_mutex_unlock(&q->mutex);

    return true;
}

/* ==================== 读取操作 ==================== */

bool msg_queue_pop(msg_queue_t *q, net_message_t *out)
{
    if (!q || !out) return false;

    pthread_mutex_lock(&q->mutex);

    /* 队列空时等待 */
    while (q->count <= 0 && !q->shutdown) {
        pthread_cond_wait(&q->cond, &q->mutex);
    }

    if (q->shutdown && q->count <= 0) {
        pthread_mutex_unlock(&q->mutex);
        return false;
    }

    /* 读取数据 */
    *out = q->buffer[q->tail];
    q->tail = (q->tail + 1) % MSG_QUEUE_SIZE;
    q->count--;

    /* 通知等待的生产者 (有空位了) */
    pthread_cond_broadcast(&q->cond);
    pthread_mutex_unlock(&q->mutex);

    return true;
}

bool msg_queue_try_pop(msg_queue_t *q, net_message_t *out)
{
    if (!q || !out) return false;

    pthread_mutex_lock(&q->mutex);

    if (q->count <= 0) {
        pthread_mutex_unlock(&q->mutex);
        return false;
    }

    /* 读取数据 */
    *out = q->buffer[q->tail];
    q->tail = (q->tail + 1) % MSG_QUEUE_SIZE;
    q->count--;

    /* 通知等待的生产者 (有空位了) */
    pthread_cond_broadcast(&q->cond);
    pthread_mutex_unlock(&q->mutex);

    return true;
}

/* ==================== 关闭 ==================== */

void msg_queue_shutdown(msg_queue_t *q)
{
    if (!q) return;

    pthread_mutex_lock(&q->mutex);
    q->shutdown = true;
    /* 唤醒所有被阻塞的push/pop */
    pthread_cond_broadcast(&q->cond);
    pthread_mutex_unlock(&q->mutex);
}
