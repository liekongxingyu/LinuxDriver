#ifndef MISC_BEEPER_DRIVER_H
#define MISC_BEEPER_DRIVER_H

#ifdef __KERNEL__
#include <linux/ioctl.h>
#include <linux/types.h>
#else
#include <sys/ioctl.h>
#include <linux/types.h>
#endif

#define DEVICE_NAME     "misc_beeper"

struct misc_beeper_status {
    __u32 enabled;      /* 1=鸣响中, 0=静音 */
    __u32 freq_hz;      /* 蜂鸣器频率 (Hz) */
    __u64 toggle_count; /* 累计开关切换次数 */
};

#define MISC_BEEP_IOC_MAGIC     'm'
#define MISC_BEEP_IOC_ON        _IO(MISC_BEEP_IOC_MAGIC, 1)
#define MISC_BEEP_IOC_OFF       _IO(MISC_BEEP_IOC_MAGIC, 2)
#define MISC_BEEP_IOC_SET_FREQ  _IOW(MISC_BEEP_IOC_MAGIC, 3, __u32)
#define MISC_BEEP_IOC_GET_STAT  _IOR(MISC_BEEP_IOC_MAGIC, 4, struct misc_beeper_status)

#endif /* MISC_BEEPER_DRIVER_H */
