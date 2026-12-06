#ifndef MODERN_CDEV_H
#define MODERN_CDEV_H

#ifdef __KERNEL__
#include <linux/types.h>
#include <linux/ioctl.h>
#else
#include <linux/types.h>
#include <sys/ioctl.h>
#endif

// 设备名
#define DEVICE_NAME         "modern_cdev"
// 设备类名
#define CLASS_NAME          "modern_cdev_class"
// 缓冲区大小
#define DEFAULT_BUFFER_SIZE 4096

/*
 * IOCTL 接口定义
 */
#define MODERN_CDEV_IOC_MAGIC 'c'

/* 获取当前会话的状态信息 */
struct modern_cdev_info {
    __u32 session_id;       /* 驱动分配的唯一会话 ID */
    __u32 buffer_capacity;  /* 环形缓冲区容量 (字节) */
    __u32 buffer_used;      /* 当前已占用的字节数 */
    __u64 bytes_read;       /* 该会话累计读取字节数 */
    __u64 bytes_written;    /* 该会话累计写入字节数 */
};

/* IOCTL 命令列表 */
#define MODERN_CDEV_IOC_RESET    _IO(MODERN_CDEV_IOC_MAGIC, 0)
#define MODERN_CDEV_IOC_GET_INFO _IOR(MODERN_CDEV_IOC_MAGIC, 1, struct modern_cdev_info)

#endif /* MODERN_CDEV_H */
