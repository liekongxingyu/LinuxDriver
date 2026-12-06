#ifndef IOREMAP_DRIVER_H
#define IOREMAP_DRIVER_H

#ifdef __KERNEL__
#include <linux/types.h>
#include <linux/ioctl.h>
#include <linux/bits.h>
#else
#include <linux/types.h>
#include <sys/ioctl.h>
#ifndef BIT
#define BIT(nr) (1UL << (nr))
#endif
#ifndef GENMASK
#define GENMASK(h, l) (((~0UL) - (1UL << (l)) + 1) & (~0UL >> (8 * sizeof(unsigned long) - 1 - (h))))
#endif
#endif

#define DEVICE_NAME         "vgpio_reg"
#define CLASS_NAME          "vgpio_class"

/*
 * 虚拟芯片外设寄存器地址映射偏移表 (32-bit 对齐)
 */
#define REG_CTRL_OFFSET     0x00    /* 控制寄存器 (RW): 启停、工作模式配置、软复位 */
#define REG_DIR_OFFSET      0x04    /* 方向寄存器 (RW): 32路引脚输入/输出方向 (1:输出, 0:输入) */
#define REG_DATA_OFFSET     0x08    /* 数据寄存器 (RW): 32路引脚电平输出与输入状态 */
#define REG_SET_OFFSET      0x0C    /* 原子置位寄存器 (WO): 写1对应引脚输出高电平 (硬件自动写REG_DATA) */
#define REG_CLR_OFFSET      0x10    /* 原子清零寄存器 (WO): 写1对应引脚输出低电平 (硬件自动清REG_DATA) */
#define REG_STAT_OFFSET     0x14    /* 状态寄存器 (RO): 外设就绪、忙碌与故障标志 */
#define REG_TOTAL_SIZE      0x20    /* 寄存器空间总字节大小 (32 字节) */

/*
 * 寄存器位级定义 (使用内核标准 BIT 与 GENMASK 规范)
 */

/* REG_CTRL 控制寄存器位定义 */
#define CTRL_ENABLE_BIT     BIT(0)          /* Bit 0: 外设总使能 (1:开启, 0:关闭) */
#define CTRL_MODE_MASK      GENMASK(3, 1)   /* Bit 1~3: 3位工作模式掩码 (000:普通GPIO, 001:PWM, 010:高速) */
#define CTRL_MODE_SHIFT     1
#define CTRL_RESET_BIT      BIT(7)          /* Bit 7: 软件复位触发位 (自清零) */

/* REG_STAT 状态寄存器位定义 */
#define STAT_READY_BIT      BIT(0)          /* Bit 0: 硬件就绪就绪标志 */
#define STAT_BUSY_BIT       BIT(1)          /* Bit 1: 硬件正忙标志 */
#define STAT_ERROR_BIT      BIT(2)          /* Bit 2: 硬件错误标志 */

/*
 * 用户态与内核态交互结构体与 IOCTL 命令协议
 */
struct vgpio_reg_op {
    __u32 offset;   /* 寄存器偏移量 (如 REG_CTRL_OFFSET) */
    __u32 value;    /* 写入或读出的 32 位值 */
};

struct vgpio_pin_op {
    __u32 pin;      /* 引脚编号 (0 ~ 31) */
    __u32 val;      /* 电平状态 (0:低电平, 1:高电平) */
};

#define VGPIO_IOC_MAGIC 'g'

/* IOCTL 命令列表 */
#define VGPIO_IOC_READ_REG   _IOWR(VGPIO_IOC_MAGIC, 1, struct vgpio_reg_op)
#define VGPIO_IOC_WRITE_REG  _IOW(VGPIO_IOC_MAGIC, 2, struct vgpio_reg_op)
#define VGPIO_IOC_SET_PIN    _IOW(VGPIO_IOC_MAGIC, 3, struct vgpio_pin_op)
#define VGPIO_IOC_GET_PIN    _IOWR(VGPIO_IOC_MAGIC, 4, struct vgpio_pin_op)
#define VGPIO_IOC_SET_MODE   _IOW(VGPIO_IOC_MAGIC, 5, __u32)
#define VGPIO_IOC_RESET      _IO(VGPIO_IOC_MAGIC, 6)

#endif /* IOREMAP_DRIVER_H */
