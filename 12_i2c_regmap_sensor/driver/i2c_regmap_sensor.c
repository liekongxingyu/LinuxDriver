#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/i2c.h>
#include <linux/regmap.h>
#include <linux/miscdevice.h>
#include <linux/fs.h>
#include <linux/uaccess.h>

#include "i2c_sensor_driver.h"

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Lekong");
MODULE_DESCRIPTION("Project 12: I2C Sensor Driver with Regmap & Cache Management");
MODULE_VERSION("1.0");

/*
 * 传感器设备私有管理结构体
 */
struct sensor_priv {
    struct i2c_client *client;  /* I2C 从设备对象指针（由 I2C 核心层在 probe 时传入） */
    struct regmap *regmap;      /* 内核统一寄存器映射句柄（屏蔽底层 i2c_transfer 细节） */
    struct miscdevice miscdev;  /* 杂项字符设备对象，用于在 /dev 下生成 /dev/i2c_sensor */
};

static struct sensor_priv *g_sensor;

/*
 * regmap 易变寄存器判断回调：
 * 返回 true  -> 告诉 regmap 该寄存器每次读取都可能变化（如实时采集的温湿度），必须发真实 I2C 读请求，绝不能用缓存；
 * 返回 false -> 允许 regmap 使用红黑树缓存，读过一次后直接从内存缓存返回，减少冗余 I2C 总线通信。
 */
static bool sensor_volatile_reg(struct device *dev, unsigned int reg)
{
    switch (reg) {
    case REG_TEMP_MSB:
    case REG_TEMP_LSB:
    case REG_HUMI_MSB:
    case REG_HUMI_LSB:
        return true;
    default:
        return false;
    }
}

/*
 * regmap 可写寄存器判断回调：
 * REG_CHIP_ID (0x00) 是芯片出厂只读 ID，返回 false 阻止意外写入
 */
static bool sensor_writeable_reg(struct device *dev, unsigned int reg)
{
    return reg != REG_CHIP_ID;
}

/*
 * regmap 配置表：描述芯片寄存器位宽、范围及缓存策略
 */
static const struct regmap_config sensor_regmap_config = {
    .reg_bits      = 8,                 /* 寄存器地址宽度为 8 bit */
    .val_bits      = 8,                 /* 每个寄存器数值宽度为 8 bit */
    .max_register  = 0x05,              /* 最大合法寄存器偏移地址 */
    .volatile_reg  = sensor_volatile_reg,
    .writeable_reg = sensor_writeable_reg,
    .cache_type    = REGCACHE_RBTREE,   /* 启用红黑树寄存器缓存 */
};

/*
 * 采集一次完整的芯片状态与温湿度数据
 * 内部通过 regmap_read 和 regmap_bulk_read 读取硬件（或缓存）
 */
static int sensor_read_sample(struct sensor_priv *priv, struct i2c_sensor_data *out)
{
    u8 raw[4];
    unsigned int val = 0;
    int ret;

    /* 读芯片 ID（非易变寄存器，首次读总线，后续直接命中缓存） */
    ret = regmap_read(priv->regmap, REG_CHIP_ID, &val);
    if (ret)
        return ret;
    out->chip_id = val;

    /* 读控制寄存器状态 */
    ret = regmap_read(priv->regmap, REG_CTRL, &val);
    if (ret)
        return ret;
    out->ctrl_mode = val;

    /*
     * 通过 regmap_bulk_read 从 REG_TEMP_MSB (0x02) 开始一次性连续突发读取 4 字节
     * （对应 0x02 温度高字节, 0x03 温度低字节, 0x04 湿度高字节, 0x05 湿度低字节）
     */
    ret = regmap_bulk_read(priv->regmap, REG_TEMP_MSB, raw, sizeof(raw));
    if (ret)
        return ret;

    /* 将大端序的高低 2 字节拼接为 16 位整型数值 */
    out->temp_centi_c   = (s16)((raw[0] << 8) | raw[1]);
    out->humi_centi_pct = (u16)((raw[2] << 8) | raw[3]);
    return 0;
}

/*
 * 打开 /dev/i2c_sensor 时把设备上下文放入 file->private_data
 */
static int sensor_open(struct inode *inode, struct file *file)
{
    file->private_data = g_sensor;
    return 0;
}

/*
 * 支持终端 cat /dev/i2c_sensor 查看实时温湿度文本
 */
static ssize_t sensor_read(struct file *file, char __user *user_buf,
                           size_t count, loff_t *ppos)
{
    struct sensor_priv *priv = file->private_data;
    struct i2c_sensor_data data;
    char kbuf[128];
    int len, ret;

    /* 防止 cat 命令无限循环读取 */
    if (*ppos > 0)
        return 0;

    ret = sensor_read_sample(priv, &data);
    if (ret)
        return ret;

    len = scnprintf(kbuf, sizeof(kbuf),
                    "ChipID=0x%02X | Ctrl=0x%02X | Temp=%d.%02d C | Humi=%u.%02u %%\n",
                    data.chip_id, data.ctrl_mode,
                    data.temp_centi_c / 100, data.temp_centi_c % 100,
                    data.humi_centi_pct / 100, data.humi_centi_pct % 100);

    if (len > count)
        len = count;

    if (copy_to_user(user_buf, kbuf, len))
        return -EFAULT;

    *ppos += len;
    return len;
}

/*
 * IOCTL 控制接口：供 C++ 测试程序读取结构体数据或切换传感器工作/休眠模式
 */
static long sensor_ioctl(struct file *file, unsigned int cmd, unsigned long arg)
{
    struct sensor_priv *priv = file->private_data;
    struct i2c_sensor_data data;
    u32 ctrl;
    int ret;

    switch (cmd) {
    case I2C_SENSOR_IOC_READ:
        /* 采样并返回二进制结构体给用户态 */
        ret = sensor_read_sample(priv, &data);
        if (ret)
            return ret;
        if (copy_to_user((void __user *)arg, &data, sizeof(data)))
            return -EFAULT;
        return 0;

    case I2C_SENSOR_IOC_SET_CTRL:
        /* 通过 regmap_write 修改 REG_CTRL（0x01=采集, 0x00=休眠） */
        if (copy_from_user(&ctrl, (void __user *)arg, sizeof(ctrl)))
            return -EFAULT;
        return regmap_write(priv->regmap, REG_CTRL, ctrl & 0xFF);

    default:
        return -ENOTTY;
    }
}

static const struct file_operations sensor_fops = {
    .owner          = THIS_MODULE,
    .open           = sensor_open,
    .read           = sensor_read,
    .unlocked_ioctl = sensor_ioctl,
};

/*
 * I2C 设备匹配成功后的探测初始化入口 (Probe)
 * 当 I2C 总线上出现名字为 "lekong_sensor" 的从设备时由内核自动调用
 */
static int sensor_i2c_probe(struct i2c_client *client)
{
    struct sensor_priv *priv;
    unsigned int chip_id = 0;
    int ret;

    /* 1. 分配设备私有结构体（devm_ 托管，卸载或失败时自动释放） */
    priv = devm_kzalloc(&client->dev, sizeof(*priv), GFP_KERNEL);
    if (!priv)
        return -ENOMEM;

    priv->client = client;

    /* 2. 初始化 regmap_i2c，把 I2C 客户端绑定到寄存器抽象层（自动托管释放） */
    priv->regmap = devm_regmap_init_i2c(client, &sensor_regmap_config);
    if (IS_ERR(priv->regmap))
        return PTR_ERR(priv->regmap);

    /* 3. 读取芯片 ID (0xA5) 校验传感器通信是否正常 */
    ret = regmap_read(priv->regmap, REG_CHIP_ID, &chip_id);
    if (ret || chip_id != SENSOR_CHIP_ID_VAL) {
        dev_err(&client->dev, "Unexpected Chip ID: 0x%02x (err=%d)\n", chip_id, ret);
        return ret ? ret : -ENODEV;
    }

    /* 4. 写入控制寄存器，启动传感器连续采集模式 */
    ret = regmap_write(priv->regmap, REG_CTRL, 0x01);
    if (ret)
        return ret;

    /* 5. 注册为杂项字符设备 /dev/i2c_sensor */
    priv->miscdev.minor = MISC_DYNAMIC_MINOR;
    priv->miscdev.name  = DEVICE_NAME;
    priv->miscdev.fops  = &sensor_fops;

    ret = misc_register(&priv->miscdev);
    if (ret)
        return ret;

    /* 保存私有数据到 client，方便 remove 时取回 */
    i2c_set_clientdata(client, priv);
    g_sensor = priv;

    dev_info(&client->dev, "Probed! ChipID=0x%02X via regmap_i2c -> /dev/%s\n",
             chip_id, DEVICE_NAME);
    return 0;
}

/*
 * I2C 设备移除或驱动卸载时的清理函数
 */
static void sensor_i2c_remove(struct i2c_client *client)
{
    struct sensor_priv *priv = i2c_get_clientdata(client);

    /* 让传感器进入休眠状态并注销 /dev/i2c_sensor */
    regmap_write(priv->regmap, REG_CTRL, 0x00);
    misc_deregister(&priv->miscdev);
    g_sensor = NULL;
    dev_info(&client->dev, "I2C sensor driver removed cleanly\n");
}

/* 传统 I2C 设备名匹配表（与 vi2c_bus.c 中 i2c_board_info 的 "lekong_sensor" 对应） */
static const struct i2c_device_id sensor_id_table[] = {
    { "lekong_sensor", 0 },
    { /* sentinel */ }
};
MODULE_DEVICE_TABLE(i2c, sensor_id_table);

/* 标准 I2C 驱动结构体 */
static struct i2c_driver sensor_i2c_driver = {
    .driver = {
        .name = "lekong_i2c_sensor",
    },
    .probe    = sensor_i2c_probe,
    .remove   = sensor_i2c_remove,
    .id_table = sensor_id_table,
};

/* 自动展开为 module_init / module_exit，向 I2C 总线注册与注销本驱动 */
module_i2c_driver(sensor_i2c_driver);
