#ifndef DT_OF_DRIVER_H
#define DT_OF_DRIVER_H

#ifdef __KERNEL__
#include <linux/ioctl.h>
#include <linux/types.h>
#else
#include <sys/ioctl.h>
#include <linux/types.h>
#endif

#define DEVICE_NAME         "dt_vgpio"
#define CLASS_NAME          "dt_vgpio_class"
#define DT_NODE_PATH        "/custom-vgpio@7e000000"
#define DT_COMPATIBLE_STR   "lekong,dt-vgpio"

#define MAX_PIN_MAP_COUNT   32
#define MAX_MODE_COUNT      8
#define MAX_STR_LEN         64

/* 寄存器偏移定义 (与设备树 reg 映射的基地址配合使用) */
#define REG_CTRL_OFFSET     0x00
#define REG_DIR_OFFSET      0x04
#define REG_DATA_OFFSET     0x08
#define REG_SET_OFFSET      0x0C
#define REG_CLR_OFFSET      0x10

/* 用户态获取设备树解析结果的结构体 */
struct dt_vgpio_info {
    char node_path[MAX_STR_LEN];
    char compatible[MAX_STR_LEN];
    char label[MAX_STR_LEN];
    __u64 phys_addr;
    __u64 reg_size;
    __u32 led_count;
    __u32 blink_interval_ms;
    __u32 default_enable;
    __u32 pin_map_len;
    __u32 pin_map[MAX_PIN_MAP_COUNT];
    __u32 mode_count;
    char modes[MAX_MODE_COUNT][MAX_STR_LEN];
    __u32 current_data;
};

struct dt_vgpio_pin_op {
    __u32 pin;
    __u32 val;
};

#define DT_VGPIO_IOC_MAGIC  'd'
#define DT_VGPIO_IOC_GET_INFO  _IOR(DT_VGPIO_IOC_MAGIC, 1, struct dt_vgpio_info)
#define DT_VGPIO_IOC_SET_PIN   _IOW(DT_VGPIO_IOC_MAGIC, 2, struct dt_vgpio_pin_op)
#define DT_VGPIO_IOC_GET_PIN   _IOWR(DT_VGPIO_IOC_MAGIC, 3, struct dt_vgpio_pin_op)

#endif /* DT_OF_DRIVER_H */
