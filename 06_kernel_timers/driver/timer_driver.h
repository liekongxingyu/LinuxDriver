#ifndef TIMER_DRIVER_H
#define TIMER_DRIVER_H

#ifdef __KERNEL__
#include <linux/ioctl.h>
#include <linux/types.h>
#else
#include <sys/ioctl.h>
#include <linux/types.h>
#endif

#define DEVICE_NAME     "ktimer_dev"
#define CLASS_NAME      "ktimer_dev_class"

/* 定时器选择掩码 */
#define TIMER_SEL_STD   (1U << 0)   /* 标准动态定时器 (timer_list, ms级) */
#define TIMER_SEL_HR    (1U << 1)   /* 高精度定时器 (hrtimer, us/ns级) */
#define TIMER_SEL_BOTH  (TIMER_SEL_STD | TIMER_SEL_HR)

/*
 * 定时器实时运行状态快照（供用户态查询）
 */
struct timer_status {
    __u32 std_running;          /* 标准定时器是否运行中 (1/0) */
    __u32 std_period_ms;        /* 标准定时器当前周期 (毫秒) */
    __u32 led_level;            /* 模拟 LED 定时翻转的当前电平 (0/1) */
    __u64 std_tick_count;       /* 标准定时器累计触发次数 */

    __u32 hr_running;           /* 高精度定时器是否运行中 (1/0) */
    __u32 hr_period_us;         /* 高精度定时器当前周期 (微秒) */
    __u64 hr_tick_count;        /* 高精度定时器累计触发次数 */
    __u64 hr_last_delta_ns;     /* 高精度定时器最近一次实际触发间隔 (纳秒) */
};

/* IOCTL 命令定义 */
#define TIMER_IOC_MAGIC             't'
#define TIMER_IOC_START             _IOW(TIMER_IOC_MAGIC, 1, __u32)
#define TIMER_IOC_STOP              _IOW(TIMER_IOC_MAGIC, 2, __u32)
#define TIMER_IOC_SET_STD_PERIOD    _IOW(TIMER_IOC_MAGIC, 3, __u32)
#define TIMER_IOC_SET_HR_PERIOD     _IOW(TIMER_IOC_MAGIC, 4, __u32)
#define TIMER_IOC_GET_STATUS        _IOR(TIMER_IOC_MAGIC, 5, struct timer_status)
#define TIMER_IOC_RESET_COUNTS      _IO(TIMER_IOC_MAGIC, 6)

#endif /* TIMER_DRIVER_H */
