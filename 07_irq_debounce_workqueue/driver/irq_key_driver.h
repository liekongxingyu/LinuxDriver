#ifndef IRQ_KEY_DRIVER_H
#define IRQ_KEY_DRIVER_H

#ifdef __KERNEL__
#include <linux/ioctl.h>
#include <linux/types.h>
#else
#include <sys/ioctl.h>
#include <linux/types.h>
#endif

#define DEVICE_NAME     "irq_key"
#define CLASS_NAME      "irq_key_class"

struct irq_key_stats {
    __u32 linux_irq;            /* 设备树映射出来的 Linux 虚拟中断号 */
    __u32 debounce_ms;          /* 消抖窗口时间 (毫秒) */
    __u64 raw_irq_count;        /* 上半部收到的原始硬件中断次数 (含抖动) */
    __u64 valid_press_count;    /* 经消抖并由下半部工作队列处理后的有效按键次数 */
    char last_worker[32];       /* 执行下半部的内核工作线程名称 (如 kworker/...) */
};

#define IRQ_KEY_IOC_MAGIC       'k'
#define IRQ_KEY_IOC_GET_STATS   _IOR(IRQ_KEY_IOC_MAGIC, 1, struct irq_key_stats)
#define IRQ_KEY_IOC_SIM_BOUNCE  _IOW(IRQ_KEY_IOC_MAGIC, 2, __u32)
#define IRQ_KEY_IOC_RESET_STATS _IO(IRQ_KEY_IOC_MAGIC, 3)

#endif /* IRQ_KEY_DRIVER_H */
