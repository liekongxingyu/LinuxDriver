#ifndef SYNC_DRIVER_H
#define SYNC_DRIVER_H

#ifdef __KERNEL__
#include <linux/ioctl.h>
#include <linux/types.h>
#else
#include <sys/ioctl.h>
#include <linux/types.h>
#endif

#define DEVICE_NAME         "sync_dev"
#define CLASS_NAME          "sync_dev_class"
#define SYNC_BUF_SIZE       4096

/*
 * 设备统计信息与状态快照结构体（供应用层读取）
 */
struct sync_device_stats {
    __u64 total_opens;          /* 累计打开会话数 (自旋锁保护) */
    __u64 total_closes;         /* 累计关闭会话数 (自旋锁保护) */
    __u64 total_reads;          /* 累计读取次数 (自旋锁保护) */
    __u64 total_writes;         /* 累计写入次数 (自旋锁保护) */
    __u64 spinlock_updates;     /* 自旋锁高频计数累加值 */
    __s32 active_users;         /* 当前活跃会话数 (atomic_t 原生统计) */
    __s32 atomic_counter;       /* 无锁原子计数累加值 (atomic_t) */
    __u32 exclusive_mode;       /* 独占模式标志: 1=启用 (仅允许单进程打开), 0=多进程共享 */
    __u32 buffer_data_len;      /* 共享缓冲区当前有效数据长度 (mutex 保护) */
};

/* IOCTL 幻数与命令宏定义 */
#define SYNC_IOC_MAGIC          'y'

/* 读取设备运行统计数据 */
#define SYNC_IOC_GET_STATS      _IOR(SYNC_IOC_MAGIC, 1, struct sync_device_stats)

/* 清零所有统计计数器 */
#define SYNC_IOC_RESET_STATS    _IO(SYNC_IOC_MAGIC, 2)

/* 切换独占打开模式 (参数: 1=开启独占, 0=允许多开) */
#define SYNC_IOC_SET_EXCLUSIVE  _IOW(SYNC_IOC_MAGIC, 3, __u32)

/* 高并发原子操作压测接口 (参数: 加数 val，由内核使用 atomic_add 累加) */
#define SYNC_IOC_ATOMIC_ADD     _IOW(SYNC_IOC_MAGIC, 4, __s32)

/* 高并发自旋锁操作压测接口 (参数: 加数 val，由内核在 spin_lock_irqsave 下累加) */
#define SYNC_IOC_SPIN_ADD       _IOW(SYNC_IOC_MAGIC, 5, __u64)

#endif /* SYNC_DRIVER_H */
