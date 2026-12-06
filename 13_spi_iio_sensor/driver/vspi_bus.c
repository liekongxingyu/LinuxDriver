#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/platform_device.h>
#include <linux/spi/spi.h>
#include <linux/mutex.h>

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Lekong");
MODULE_DESCRIPTION("Project 13: Virtual SPI Controller & Emulated 3-Axis IMU Slave");
MODULE_VERSION("1.0");

#define IMU_REG_WHO_AM_I    0x00
#define IMU_REG_PWR_CTRL    0x01
#define IMU_REG_ACCEL_X_H   0x02

static struct platform_device *g_pdev;
static struct spi_controller *g_ctlr;
static struct spi_device *g_spi_dev;

static struct {
    struct mutex lock;
    u8 regs[16];
    s16 sim_x;
    s16 sim_y;
    s16 sim_z;
} g_imu;

/*
 * 模拟 SPI 全双工传输 (支持标准 regmap_spi 协议：地址最高位 Bit7=1 为读，Bit7=0 为写)
 */
static int vspi_transfer_one_message(struct spi_controller *ctlr, struct spi_message *msg)
{
    struct spi_transfer *xfer;
    u8 reg_addr = 0;
    bool is_read = false;
    bool has_addr = false;

    mutex_lock(&g_imu.lock);

    list_for_each_entry(xfer, &msg->transfers, transfer_list) {
        const u8 *tx = xfer->tx_buf;
        u8 *rx = xfer->rx_buf;

        if (tx && !has_addr && xfer->len >= 1) {
            is_read = (tx[0] & 0x80) != 0;
            reg_addr = tx[0] & 0x7F;
            has_addr = true;

            if (!is_read && xfer->len >= 2) {
                unsigned int i;
                for (i = 1; i < xfer->len; i++) {
                    u8 idx = (reg_addr + i - 1) & 0x0F;
                    if (idx != IMU_REG_WHO_AM_I)
                        g_imu.regs[idx] = tx[i];
                }
            } else if (is_read && rx && xfer->len >= 2) {
                unsigned int i;
                for (i = 1; i < xfer->len; i++) {
                    u8 idx = (reg_addr + i - 1) & 0x0F;
                    rx[i] = g_imu.regs[idx];
                }
            }
        } else if (has_addr) {
            if (is_read && rx) {
                unsigned int i;
                /* 读取加速度寄存器时更新模拟数据 */
                if (reg_addr == IMU_REG_ACCEL_X_H) {
                    g_imu.sim_x += 10;
                    g_imu.sim_y -= 5;
                    g_imu.regs[2] = (g_imu.sim_x >> 8) & 0xFF;
                    g_imu.regs[3] = g_imu.sim_x & 0xFF;
                    g_imu.regs[4] = (g_imu.sim_y >> 8) & 0xFF;
                    g_imu.regs[5] = g_imu.sim_y & 0xFF;
                    g_imu.regs[6] = (g_imu.sim_z >> 8) & 0xFF;
                    g_imu.regs[7] = g_imu.sim_z & 0xFF;
                }
                for (i = 0; i < xfer->len; i++) {
                    u8 idx = (reg_addr + i) & 0x0F;
                    rx[i] = g_imu.regs[idx];
                }
            } else if (!is_read && tx) {
                unsigned int i;
                for (i = 0; i < xfer->len; i++) {
                    u8 idx = (reg_addr + i) & 0x0F;
                    if (idx != IMU_REG_WHO_AM_I)
                        g_imu.regs[idx] = tx[i];
                }
            }
        }
    }

    mutex_unlock(&g_imu.lock);

    msg->status = 0;
    spi_finalize_current_message(ctlr);
    return 0;
}

static struct spi_board_info g_imu_board_info = {
    .modalias      = "lekong_imu",
    .max_speed_hz  = 1000000,
    .chip_select   = 0,
    .mode          = SPI_MODE_0,
};

static int __init vspi_bus_init(void)
{
    int ret;

    mutex_init(&g_imu.lock);
    memset(g_imu.regs, 0, sizeof(g_imu.regs));
    g_imu.regs[IMU_REG_WHO_AM_I] = 0x68;
    g_imu.sim_x = 120;
    g_imu.sim_y = -250;
    g_imu.sim_z = 16384; /* ~1g */
    g_imu.regs[2] = (g_imu.sim_x >> 8) & 0xFF;
    g_imu.regs[3] = g_imu.sim_x & 0xFF;
    g_imu.regs[4] = (g_imu.sim_y >> 8) & 0xFF;
    g_imu.regs[5] = g_imu.sim_y & 0xFF;
    g_imu.regs[6] = (g_imu.sim_z >> 8) & 0xFF;
    g_imu.regs[7] = g_imu.sim_z & 0xFF;

    g_pdev = platform_device_register_simple("lekong_vspi_host", -1, NULL, 0);
    if (IS_ERR(g_pdev))
        return PTR_ERR(g_pdev);

    g_ctlr = spi_alloc_master(&g_pdev->dev, 0);
    if (!g_ctlr) {
        ret = -ENOMEM;
        goto err_pdev;
    }

    g_ctlr->bus_num = -1;
    g_ctlr->num_chipselect = 1;
    g_ctlr->mode_bits = SPI_MODE_0;
    g_ctlr->transfer_one_message = vspi_transfer_one_message;

    ret = spi_register_controller(g_ctlr);
    if (ret) {
        spi_controller_put(g_ctlr);
        goto err_pdev;
    }

    g_spi_dev = spi_new_device(g_ctlr, &g_imu_board_info);
    if (!g_spi_dev) {
        ret = -ENODEV;
        goto err_ctlr;
    }

    pr_info("vspi_bus: Virtual SPI bus #%d ready with slave 'lekong_imu' (CS0)\n",
            g_ctlr->bus_num);
    return 0;

err_ctlr:
    spi_unregister_controller(g_ctlr);
err_pdev:
    platform_device_unregister(g_pdev);
    return ret;
}

static void __exit vspi_bus_exit(void)
{
    spi_unregister_device(g_spi_dev);
    spi_unregister_controller(g_ctlr);
    platform_device_unregister(g_pdev);
    mutex_destroy(&g_imu.lock);
    pr_info("vspi_bus: Unloaded cleanly\n");
}

module_init(vspi_bus_init);
module_exit(vspi_bus_exit);
