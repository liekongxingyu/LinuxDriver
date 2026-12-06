#ifndef I2C_SENSOR_DRIVER_H
#define I2C_SENSOR_DRIVER_H

#ifdef __KERNEL__
#include <linux/ioctl.h>
#include <linux/types.h>
#else
#include <sys/ioctl.h>
#include <linux/types.h>
#endif

#define DEVICE_NAME         "i2c_sensor"
#define SENSOR_I2C_ADDR     0x48
#define SENSOR_CHIP_ID_VAL  0xA5

/* 传感器内部寄存器地址表 */
#define REG_CHIP_ID         0x00    /* 只读芯片 ID (0xA5) */
#define REG_CTRL            0x01    /* 控制寄存器: 0x01=正常采集, 0x00=休眠 */
#define REG_TEMP_MSB        0x02    /* 温度高字节 (0.01°C 精度, 如 2550 -> 25.50°C) */
#define REG_TEMP_LSB        0x03    /* 温度低字节 */
#define REG_HUMI_MSB        0x04    /* 湿度高字节 (0.01% 精度, 如 6020 -> 60.20%) */
#define REG_HUMI_LSB        0x05    /* 湿度低字节 */

struct i2c_sensor_data {
    __u32 chip_id;
    __u32 ctrl_mode;
    __s32 temp_centi_c;     /* 温度 * 100 (如 2550 = 25.50°C) */
    __u32 humi_centi_pct;   /* 湿度 * 100 (如 6020 = 60.20%) */
};

#define I2C_SENSOR_IOC_MAGIC    'i'
#define I2C_SENSOR_IOC_READ     _IOR(I2C_SENSOR_IOC_MAGIC, 1, struct i2c_sensor_data)
#define I2C_SENSOR_IOC_SET_CTRL _IOW(I2C_SENSOR_IOC_MAGIC, 2, __u32)

#endif /* I2C_SENSOR_DRIVER_H */
