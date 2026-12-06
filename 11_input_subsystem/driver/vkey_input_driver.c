#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/input.h>
#include <linux/kobject.h>
#include <linux/sysfs.h>

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Lekong");
MODULE_DESCRIPTION("Project 11: Standard Linux Input Subsystem Driver (/dev/input/eventX)");
MODULE_VERSION("1.0");

#define INPUT_DEV_NAME  "Lekong Virtual Keypad"

static struct input_dev *g_input_dev;
static struct kobject *g_sim_kobj;

/*
 * 通过 /sys/kernel/vkey_sim/inject 模拟底层硬件按键信号上报
 * 写入格式: "<key_code> <value>" (例如 "28 1" 表示按下 KEY_ENTER, "28 0" 表示松开)
 */
static ssize_t inject_store(struct kobject *kobj, struct kobj_attribute *attr,
                            const char *buf, size_t count)
{
    unsigned int code = 0;
    int value = 0;

    if (sscanf(buf, "%u %d", &code, &value) != 2)
        return -EINVAL;

    if (code != KEY_ESC && code != KEY_ENTER && code != KEY_SPACE)
        return -EINVAL;

    /* 1. 上报按键事件 (EV_KEY) */
    input_report_key(g_input_dev, code, value ? 1 : 0);

    /* 2. 发送同步包 (EV_SYN / SYN_REPORT)，通知 Input 核心层本帧事件上报完毕 */
    input_sync(g_input_dev);

    pr_info("vkey_input: Reported code=%u, value=%d + SYN_REPORT\n", code, value ? 1 : 0);
    return count;
}

static struct kobj_attribute inject_attr = __ATTR_WO(inject);

static int __init vkey_input_init(void)
{
    int ret;

    /* 1. 分配标准输入设备结构体 */
    g_input_dev = input_allocate_device();
    if (!g_input_dev) {
        pr_err("vkey_input: Failed to allocate input_dev\n");
        return -ENOMEM;
    }

    g_input_dev->name = INPUT_DEV_NAME;
    g_input_dev->phys = "lekong/input0";
    g_input_dev->id.bustype = BUS_VIRTUAL;
    g_input_dev->id.vendor  = 0x1234;
    g_input_dev->id.product = 0x5678;
    g_input_dev->id.version = 0x0100;

    /* 2. 声明本设备支持按键事件 (EV_KEY) 以及具体的键值 */
    input_set_capability(g_input_dev, EV_KEY, KEY_ESC);
    input_set_capability(g_input_dev, EV_KEY, KEY_ENTER);
    input_set_capability(g_input_dev, EV_KEY, KEY_SPACE);

    /* 3. 注册至 Linux Input 子系统 -> 自动生成 /dev/input/eventX */
    ret = input_register_device(g_input_dev);
    if (ret) {
        pr_err("vkey_input: Failed to register input_dev: %d\n", ret);
        input_free_device(g_input_dev);
        return ret;
    }

    /* 4. 创建 /sys/kernel/vkey_sim/inject 模拟触发入口 */
    g_sim_kobj = kobject_create_and_add("vkey_sim", kernel_kobj);
    if (!g_sim_kobj) {
        ret = -ENOMEM;
        goto err_unreg;
    }

    ret = sysfs_create_file(g_sim_kobj, &inject_attr.attr);
    if (ret) {
        kobject_put(g_sim_kobj);
        goto err_unreg;
    }

    pr_info("vkey_input: Registered '%s' under Input subsystem\n", INPUT_DEV_NAME);
    return 0;

err_unreg:
    input_unregister_device(g_input_dev);
    return ret;
}

static void __exit vkey_input_exit(void)
{
    sysfs_remove_file(g_sim_kobj, &inject_attr.attr);
    kobject_put(g_sim_kobj);
    input_unregister_device(g_input_dev);
    pr_info("vkey_input: Unregistered cleanly\n");
}

module_init(vkey_input_init);
module_exit(vkey_input_exit);
