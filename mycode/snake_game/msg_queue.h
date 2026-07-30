/**
 * @file msg_queue.h
 * @brief 线程安全消息队列 — 环形缓冲区 + pthread互斥锁 + 条件变量
 *
 * 用于客户端主线程(LVGL)与网络线程之间的通信。
 * 使用原生pthread而非LVGL的lv_mutex_t，原因：
 *   1. 队列是我们自己的数据结构，不是LVGL资源
 *   2. 语义更清晰（不需要lv_lock/lv_unlock全局锁）
 *   3. 服务端也能复用（服务端不依赖LVGL）
 *
 * 缓冲区大小: 256条消息
 * 线程安全: push/pop内部自动加锁
 */

#ifndef MSG_QUEUE_H
#define MSG_QUEUE_H

#include <stdint.h>
#include <stdbool.h>
#include <pthread.h>
#include "network.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ==================== 常量 ==================== */

#define MSG_QUEUE_SIZE  256

/* ==================== 队列结构 ==================== */

typedef struct {
    net_message_t buffer[MSG_QUEUE_SIZE];  /* 环形缓冲区 */
    int           head;                     /* 写入位置 (生产者) */
    int           tail;                     /* 读取位置 (消费者) */
    int           count;                    /* 当前消息数量 */
    pthread_mutex_t mutex;                 /* 互斥锁 */
    pthread_cond_t  cond;                  /* 条件变量: 数据就绪 / 空间可用 */
    bool          shutdown;                /* 关闭标志: 唤醒所有等待线程 */
} msg_queue_t;

/* ==================== API ==================== */

/**
 * @brief 初始化消息队列
 * @param q 队列指针
 */
void msg_queue_init(msg_queue_t *q);

/**
 * @brief 销毁消息队列 (释放互斥锁和条件变量)
 * @param q 队列指针
 */
void msg_queue_destroy(msg_queue_t *q);

/**
 * @brief 阻塞写入一条消息 (队列满时等待)
 * @param q   队列指针
 * @param msg 要写入的消息
 * @return true=成功, false=队列已关闭
 */
bool msg_queue_push(msg_queue_t *q, const net_message_t *msg);

/**
 * @brief 非阻塞写入一条消息 (队列满时立即返回)
 * @param q   队列指针
 * @param msg 要写入的消息
 * @return true=成功写入, false=队列满或已关闭
 */
bool msg_queue_try_push(msg_queue_t *q, const net_message_t *msg);

/**
 * @brief 阻塞读取一条消息 (队列空时等待)
 * @param q   队列指针
 * @param out [out] 读取的消息
 * @return true=成功, false=队列已关闭且为空
 */
bool msg_queue_pop(msg_queue_t *q, net_message_t *out);

/**
 * @brief 非阻塞读取一条消息 (队列空时立即返回)
 * @param q   队列指针
 * @param out [out] 读取的消息
 * @return true=成功读取, false=队列空
 */
bool msg_queue_try_pop(msg_queue_t *q, net_message_t *out);

/**
 * @brief 关闭消息队列 (唤醒所有阻塞的push/pop线程)
 *
 * 调用此函数后，所有阻塞在push/pop上的线程将被唤醒并收到false。
 * 队列关闭后不能再使用。
 *
 * @param q 队列指针
 */
void msg_queue_shutdown(msg_queue_t *q);

#ifdef __cplusplus
}
#endif

#endif /* MSG_QUEUE_H */
