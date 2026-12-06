#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/spi/spi.h>
#include <linux/regmap.h>
#include <linux/iio/iio.h>
#include <linux/iio/sysfs.h>

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Lekong");
MODULE_DESCRIPTION("Project 13: SPI 3-Axis IMU Driver with Regmap & IIO Subsystem");
MODULE_VERSION("1.0");

#define IMU_REG_WHO_AM_I    0x00
#define IMU_REG_PWR_CTRL    0x01
#define IMU_REG_ACCEL_X_H   0x02
#define IMU_REG_ACCEL_Y_H   0x04
#define IMU_REG_ACCEL_Z_H   0x06
#define IMU_WHO_AM_I_VAL    0x68

struct imu_priv {
    struct spi_device *spi;
    struct regmap *regmap;
};

static const struct regmap_config imu_regmap_config = {
    .reg_bits       = 8,
    .val_bits       = 8,
    .max_register   = 0x07,
    .read_flag_mask = 0x80, /* SPI 标准读操作：寄存器地址最高位置 1 */
};

#define IMU_ACCEL_CHANNEL(_axis, _reg) { \
    .type = IIO_ACCEL, \
    .modified = 1, \
    .channel2 = IIO_MOD_##_axis, \
    .address = _reg, \
    .info_mask_separate = BIT(IIO_CHAN_INFO_RAW), \
    .info_mask_shared_by_type = BIT(IIO_CHAN_INFO_SCALE), \
}

/* 声明 3 轴加速度 IIO 标准化通道 -> 自动生成 in_accel_{x,y,z}_raw 与 in_accel_scale */
static const struct iio_chan_spec imu_channels[] = {
    IMU_ACCEL_CHANNEL(X, IMU_REG_ACCEL_X_H),
    IMU_ACCEL_CHANNEL(Y, IMU_REG_ACCEL_Y_H),
    IMU_ACCEL_CHANNEL(Z, IMU_REG_ACCEL_Z_H),
};

static int imu_read_raw(struct iio_dev *indio_dev,
                        struct iio_chan_spec const *chan,
                        int *val, int *val2, long mask)
{
    struct imu_priv *priv = iio_priv(indio_dev);
    u8 raw[2];
    int ret;

    switch (mask) {
    case IIO_CHAN_INFO_RAW:
        ret = regmap_bulk_read(priv->regmap, chan->address, raw, sizeof(raw));
        if (ret)
            return ret;
        *val = (s16)((raw[0] << 8) | raw[1]);
        return IIO_VAL_INT;

    case IIO_CHAN_INFO_SCALE:
        /* ±2g 量程: 9.80665 / 16384 ≈ 0.000598 m/s^2 per LSB */
        *val = 0;
        *val2 = 598;
        return IIO_VAL_INT_PLUS_MICRO;

    default:
        return -EINVAL;
    }
}

static const struct iio_info imu_iio_info = {
    .read_raw = imu_read_raw,
};

static int imu_spi_probe(struct spi_device *spi)
{
    struct iio_dev *indio_dev;
    struct imu_priv *priv;
    unsigned int who_am_i = 0;
    int ret;

    /* 1. 分配标准 IIO 设备及其私有数据区 */
    indio_dev = devm_iio_device_alloc(&spi->dev, sizeof(*priv));
    if (!indio_dev)
        return -ENOMEM;

    priv = iio_priv(indio_dev);
    priv->spi = spi;

    /* 2. 初始化 regmap_spi 抽象底层 SPI 传输 */
    priv->regmap = devm_regmap_init_spi(spi, &imu_regmap_config);
    if (IS_ERR(priv->regmap))
        return PTR_ERR(priv->regmap);

    /* 3. 校验芯片 WHO_AM_I 并唤醒芯片 */
    ret = regmap_read(priv->regmap, IMU_REG_WHO_AM_I, &who_am_i);
    if (ret || who_am_i != IMU_WHO_AM_I_VAL) {
        dev_err(&spi->dev, "Unexpected WHO_AM_I: 0x%02x (ret=%d)\n", who_am_i, ret);
        return ret ? ret : -ENODEV;
    }

    ret = regmap_write(priv->regmap, IMU_REG_PWR_CTRL, 0x01);
    if (ret)
        return ret;

    /* 4. 配置并注册 IIO 设备 -> 自动生成 /sys/bus/iio/devices/iio:deviceX/ */
    indio_dev->name = "lekong_imu";
    indio_dev->modes = INDIO_DIRECT_MODE;
    indio_dev->info = &imu_iio_info;
    indio_dev->channels = imu_channels;
    indio_dev->num_channels = ARRAY_SIZE(imu_channels);

    ret = devm_iio_device_register(&spi->dev, indio_dev);
    if (ret)
        return ret;

    dev_info(&spi->dev, "Probed SPI IMU (WHO_AM_I=0x%02X) -> /sys/bus/iio/devices/\n",
             who_am_i);
    return 0;
}

static const struct spi_device_id imu_spi_ids[] = {
    { "lekong_imu", 0 },
    { /* sentinel */ }
};
MODULE_DEVICE_TABLE(spi, imu_spi_ids);

static struct spi_driver imu_spi_driver = {
    .driver = {
        .name = "lekong_spi_imu",
    },
    .probe    = imu_spi_probe,
    .id_table = imu_spi_ids,
};

module_spi_driver(imu_spi_driver);
