#ifndef GPIOD_SWITCH_H
#define GPIOD_SWITCH_H

#ifdef __KERNEL__
#include <linux/ioctl.h>
#include <linux/types.h>
#else
#include <sys/ioctl.h>
#include <linux/types.h>
#endif

#define DEVICE_NAME     "gpiod_switch"
#define CLASS_NAME      "gpiod_switch_class"

enum gpiod_switch_target {
    SWITCH_TARGET_LED  = 0,
    SWITCH_TARGET_BEEP = 1,
};

struct gpiod_switch_ctrl {
    //控制哪个设备
    __u32 target;   /* SWITCH_TARGET_LED 或 SWITCH_TARGET_BEEP */
    __u32 state;    /* 逻辑状态: 1=开启, 0=关闭 */
};

//驱动给用户汇报“当前状态”的回执单
struct gpiod_switch_status {
    __u32 led_logical;
    __u32 beep_logical;
    __u32 pinctrl_active;
};

#define GPIOD_SW_IOC_MAGIC   's'
#define GPIOD_SW_IOC_SET     _IOW(GPIOD_SW_IOC_MAGIC, 1, struct gpiod_switch_ctrl)
#define GPIOD_SW_IOC_GET     _IOR(GPIOD_SW_IOC_MAGIC, 2, struct gpiod_switch_status)
#define GPIOD_SW_IOC_SLEEP   _IOW(GPIOD_SW_IOC_MAGIC, 3, __u32)

#endif /* GPIOD_SWITCH_H */
