#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/i2c.h>
#include <linux/mutex.h>

#include "i2c_sensor_driver.h"

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Lekong");
MODULE_DESCRIPTION("Project 12: Virtual I2C Bus Adapter & Emulated 0x48 Sensor Chip");
MODULE_VERSION("1.0");

/*
 * 虚拟 I2C 传感器芯片内部寄存器与模拟采样状态
 */
static struct {
    struct mutex lock;
    u8 regs[16];
    u8 reg_ptr;
    u16 sim_temp;
    u16 sim_humi;
} g_chip;

static struct i2c_client *g_sensor_client;

/*
 * 模拟 I2C 底层总线传输协议 (master_xfer)
 * 支持标准 I2C 写寄存器操作以及“先写偏移地址 + Repeated Start 连续读多字节”
 */
static int vi2c_master_xfer(struct i2c_adapter *adap, struct i2c_msg *msgs, int num)
{
    int i;

    mutex_lock(&g_chip.lock);

    for (i = 0; i < num; i++) {
        struct i2c_msg *m = &msgs[i];

        if (m->addr != SENSOR_I2C_ADDR) {
            mutex_unlock(&g_chip.lock);
            return -ENXIO;
        }

        if (m->flags & I2C_M_RD) {
            /* I2C 读操作：每次读取温度数据时模拟传感器微小数值变化 */
            int j;
            if (g_chip.reg_ptr == REG_TEMP_MSB && g_chip.regs[REG_CTRL] == 0x01) {
                g_chip.sim_temp += 5;   /* +0.05°C */
                g_chip.sim_humi += 10;  /* +0.10% */
                g_chip.regs[REG_TEMP_MSB] = (g_chip.sim_temp >> 8) & 0xFF;
                g_chip.regs[REG_TEMP_LSB] = g_chip.sim_temp & 0xFF;
                g_chip.regs[REG_HUMI_MSB] = (g_chip.sim_humi >> 8) & 0xFF;
                g_chip.regs[REG_HUMI_LSB] = g_chip.sim_humi & 0xFF;
            }

            for (j = 0; j < m->len; j++) {
                u8 idx = (g_chip.reg_ptr + j) & 0x0F;
                m->buf[j] = g_chip.regs[idx];
            }
        } else {
            /* I2C 写操作：第1字节为寄存器地址，后续字节为写入值 */
            if (m->len >= 1) {
                g_chip.reg_ptr = m->buf[0] & 0x0F;
                if (m->len >= 2 && g_chip.reg_ptr != REG_CHIP_ID) {
                    int j;
                    for (j = 1; j < m->len; j++) {
                        u8 idx = (g_chip.reg_ptr + j - 1) & 0x0F;
                        if (idx != REG_CHIP_ID)
                            g_chip.regs[idx] = m->buf[j];
                    }
                }
            }
        }
    }

    mutex_unlock(&g_chip.lock);
    return num;
}

static u32 vi2c_functionality(struct i2c_adapter *adap)
{
    return I2C_FUNC_I2C | I2C_FUNC_SMBUS_EMUL;
}

static const struct i2c_algorithm vi2c_algo = {
    .master_xfer   = vi2c_master_xfer,
    .functionality = vi2c_functionality,
};

static struct i2c_adapter g_vi2c_adapter = {
    .owner = THIS_MODULE,
    .class = I2C_CLASS_HWMON,
    .algo  = &vi2c_algo,
    .name  = "lekong-virtual-i2c-bus",
};

static struct i2c_board_info g_sensor_board_info = {
    I2C_BOARD_INFO("lekong_sensor", SENSOR_I2C_ADDR),
};

static int __init vi2c_bus_init(void)
{
    int ret;

    mutex_init(&g_chip.lock);
    memset(g_chip.regs, 0, sizeof(g_chip.regs));
    g_chip.regs[REG_CHIP_ID] = SENSOR_CHIP_ID_VAL;
    g_chip.regs[REG_CTRL]    = 0x00;
    g_chip.sim_temp = 2545; /* 25.45°C -> 首次读取变为 25.50°C */
    g_chip.sim_humi = 6010; /* 60.10% -> 首次读取变为 60.20% */

    ret = i2c_add_adapter(&g_vi2c_adapter);
    if (ret) {
        pr_err("vi2c_bus: i2c_add_adapter failed: %d\n", ret);
        return ret;
    }

    g_sensor_client = i2c_new_client_device(&g_vi2c_adapter, &g_sensor_board_info);
    if (IS_ERR(g_sensor_client)) {
        ret = PTR_ERR(g_sensor_client);
        i2c_del_adapter(&g_vi2c_adapter);
        return ret;
    }

    pr_info("vi2c_bus: Virtual I2C bus #%d ready with slave 'lekong_sensor' @ 0x%02x\n",
            g_vi2c_adapter.nr, SENSOR_I2C_ADDR);
    return 0;
}

static void __exit vi2c_bus_exit(void)
{
    i2c_unregister_device(g_sensor_client);
    i2c_del_adapter(&g_vi2c_adapter);
    mutex_destroy(&g_chip.lock);
    pr_info("vi2c_bus: Unloaded cleanly\n");
}

module_init(vi2c_bus_init);
module_exit(vi2c_bus_exit);
