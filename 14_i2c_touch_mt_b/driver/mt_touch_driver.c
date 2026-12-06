#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/i2c.h>
#include <linux/interrupt.h>
#include <linux/input.h>
#include <linux/input/mt.h>
#include <linux/kobject.h>
#include <linux/sysfs.h>
#include <linux/mutex.h>

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Lekong");
MODULE_DESCRIPTION("Project 14: Multi-Touch Capacitive Touchscreen (I2C + Threaded IRQ + Input MT Type-B)");
MODULE_VERSION("1.0");

#define TOUCH_I2C_ADDR      0x38
#define MAX_TOUCH_POINTS    5
#define SCREEN_MAX_X        800
#define SCREEN_MAX_Y        480
#define TOUCH_DEV_NAME      "Lekong Capacitive Touchscreen"

/* 仿真 I2C 触控芯片寄存器：保存 5 根手指的状态与 X/Y 坐标 */
struct touch_point {
    u8 active;
    u16 x;
    u16 y;
};

static struct {
    struct mutex lock;
    struct touch_point pts[MAX_TOUCH_POINTS];
} g_chip;

struct mt_touch_priv {
    struct i2c_client *client;
    struct input_dev *input;
    struct kobject *sim_kobj;
};

static struct mt_touch_priv *g_touch;
static struct i2c_client *g_touch_client;

/* 虚拟 I2C 总线传输：返回当前所有触控点坐标帧 */
static int vtouch_i2c_xfer(struct i2c_adapter *adap, struct i2c_msg *msgs, int num)
{
    int i;

    mutex_lock(&g_chip.lock);
    for (i = 0; i < num; i++) {
        if (msgs[i].addr != TOUCH_I2C_ADDR) {
            mutex_unlock(&g_chip.lock);
            return -ENXIO;
        }
        if ((msgs[i].flags & I2C_M_RD) && msgs[i].len >= sizeof(g_chip.pts)) {
            memcpy(msgs[i].buf, g_chip.pts, sizeof(g_chip.pts));
        }
    }
    mutex_unlock(&g_chip.lock);
    return num;
}

static u32 vtouch_i2c_func(struct i2c_adapter *adap)
{
    return I2C_FUNC_I2C;
}

static const struct i2c_algorithm vtouch_i2c_algo = {
    .master_xfer   = vtouch_i2c_xfer,
    .functionality = vtouch_i2c_func,
};

static struct i2c_adapter g_vtouch_adap = {
    .owner = THIS_MODULE,
    .algo  = &vtouch_i2c_algo,
    .name  = "lekong-virtual-touch-i2c",
};

/*
 * 线程化中断处理函数 (运行在内核线程上下文，可安全执行可能休眠的 I2C 传输)
 */
static irqreturn_t mt_touch_irq_thread(int irq, void *dev_id)
{
    struct mt_touch_priv *priv = dev_id;
    struct touch_point pts[MAX_TOUCH_POINTS];
    struct i2c_msg msg = {
        .addr  = priv->client->addr,
        .flags = I2C_M_RD,
        .len   = sizeof(pts),
        .buf   = (u8 *)pts,
    };
    int ret, slot;

    /* 1. 经 I2C 总线读取最新多指触控坐标帧 */
    ret = i2c_transfer(priv->client->adapter, &msg, 1);
    if (ret != 1)
        return IRQ_HANDLED;

    /* 2. 按 Linux Input Multi-Touch Type-B 协议逐个 Slot 上报 */
    for (slot = 0; slot < MAX_TOUCH_POINTS; slot++) {
        input_mt_slot(priv->input, slot);
        input_mt_report_slot_state(priv->input, MT_TOOL_FINGER, pts[slot].active != 0);
        if (pts[slot].active) {
            input_report_abs(priv->input, ABS_MT_POSITION_X, pts[slot].x);
            input_report_abs(priv->input, ABS_MT_POSITION_Y, pts[slot].y);
        }
    }

    /* 3. 同步单指指针仿真帧 + 发送 SYN_REPORT 结束本帧上报 */
    input_mt_sync_frame(priv->input);
    input_sync(priv->input);
    return IRQ_HANDLED;
}

/*
 * Sysfs 模拟触摸输入: "/sys/kernel/vtouch_sim/touch"
 * 格式: "<slot> <active 1/0> <x> <y>"，写入后模拟触发触控中断线程
 */
static ssize_t touch_store(struct kobject *kobj, struct kobj_attribute *attr,
                           const char *buf, size_t count)
{
    unsigned int slot = 0, active = 0, x = 0, y = 0;

    if (sscanf(buf, "%u %u %u %u", &slot, &active, &x, &y) != 4)
        return -EINVAL;
    if (slot >= MAX_TOUCH_POINTS || x > SCREEN_MAX_X || y > SCREEN_MAX_Y)
        return -EINVAL;

    mutex_lock(&g_chip.lock);
    g_chip.pts[slot].active = active ? 1 : 0;
    g_chip.pts[slot].x = (u16)x;
    g_chip.pts[slot].y = (u16)y;
    mutex_unlock(&g_chip.lock);

    if (g_touch)
        mt_touch_irq_thread(0, g_touch);

    return count;
}

static struct kobj_attribute touch_attr = __ATTR_WO(touch);

static int mt_touch_probe(struct i2c_client *client)
{
    struct mt_touch_priv *priv;
    int ret;

    priv = devm_kzalloc(&client->dev, sizeof(*priv), GFP_KERNEL);
    if (!priv)
        return -ENOMEM;

    priv->client = client;
    priv->input = devm_input_allocate_device(&client->dev);
    if (!priv->input)
        return -ENOMEM;

    priv->input->name = TOUCH_DEV_NAME;
    priv->input->id.bustype = BUS_I2C;

    /* 配置多点触控 Type-B 绝对坐标范围与 5 指槽位 */
    input_set_abs_params(priv->input, ABS_MT_POSITION_X, 0, SCREEN_MAX_X, 0, 0);
    input_set_abs_params(priv->input, ABS_MT_POSITION_Y, 0, SCREEN_MAX_Y, 0, 0);
    ret = input_mt_init_slots(priv->input, MAX_TOUCH_POINTS, INPUT_MT_DIRECT);
    if (ret)
        return ret;

    ret = input_register_device(priv->input);
    if (ret)
        return ret;

    /* 若真实设备树配置了硬件中断号，直接挂载线程化中断 */
    if (client->irq > 0) {
        ret = devm_request_threaded_irq(&client->dev, client->irq,
                                        NULL, mt_touch_irq_thread,
                                        IRQF_TRIGGER_FALLING | IRQF_ONESHOT,
                                        "lekong_mt_touch", priv);
        if (ret)
            return ret;
    }

    priv->sim_kobj = kobject_create_and_add("vtouch_sim", kernel_kobj);
    if (priv->sim_kobj) {
        if (sysfs_create_file(priv->sim_kobj, &touch_attr.attr))
            dev_warn(&client->dev, "Failed to create vtouch_sim sysfs\n");
    }

    i2c_set_clientdata(client, priv);
    g_touch = priv;
    dev_info(&client->dev, "Probed '%s' (5-slot MT Type-B) @ 0x%02x\n",
             TOUCH_DEV_NAME, client->addr);
    return 0;
}

static void mt_touch_remove(struct i2c_client *client)
{
    struct mt_touch_priv *priv = i2c_get_clientdata(client);

    if (priv->sim_kobj) {
        sysfs_remove_file(priv->sim_kobj, &touch_attr.attr);
        kobject_put(priv->sim_kobj);
    }
    g_touch = NULL;
}

static const struct i2c_device_id mt_touch_ids[] = {
    { "lekong_touch", 0 },
    { /* sentinel */ }
};
MODULE_DEVICE_TABLE(i2c, mt_touch_ids);

static struct i2c_driver mt_touch_driver = {
    .driver   = { .name = "lekong_mt_touch" },
    .probe    = mt_touch_probe,
    .remove   = mt_touch_remove,
    .id_table = mt_touch_ids,
};

static struct i2c_board_info g_touch_board_info = {
    I2C_BOARD_INFO("lekong_touch", TOUCH_I2C_ADDR),
};

static int __init mt_touch_module_init(void)
{
    int ret;

    mutex_init(&g_chip.lock);
    memset(g_chip.pts, 0, sizeof(g_chip.pts));

    ret = i2c_add_adapter(&g_vtouch_adap);
    if (ret)
        return ret;

    ret = i2c_add_driver(&mt_touch_driver);
    if (ret) {
        i2c_del_adapter(&g_vtouch_adap);
        return ret;
    }

    g_touch_client = i2c_new_client_device(&g_vtouch_adap, &g_touch_board_info);
    if (IS_ERR(g_touch_client)) {
        ret = PTR_ERR(g_touch_client);
        i2c_del_driver(&mt_touch_driver);
        i2c_del_adapter(&g_vtouch_adap);
        return ret;
    }
    return 0;
}

static void __exit mt_touch_module_exit(void)
{
    i2c_unregister_device(g_touch_client);
    i2c_del_driver(&mt_touch_driver);
    i2c_del_adapter(&g_vtouch_adap);
    mutex_destroy(&g_chip.lock);
}

module_init(mt_touch_module_init);
module_exit(mt_touch_module_exit);
