#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/fs.h>
#include <linux/cdev.h>
#include <linux/device.h>
#include <linux/uaccess.h>
#include <linux/io.h>
#include <linux/of.h>
#include <linux/of_address.h>
#include <linux/ioport.h>
#include <linux/mutex.h>
#include <linux/string.h>
#include <linux/version.h>

#include "dt_of_driver.h"

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Lekong");
MODULE_DESCRIPTION("Project 03: Device Tree Customization & OF Property Parsing Driver");
MODULE_VERSION("1.0");

struct dt_vgpio_dev {
    dev_t dev_num;
    struct cdev cdev;
    struct class *dev_class;
    struct device *dev_device;
    void __iomem *reg_base;
    struct dt_vgpio_info dt_info;
    struct mutex lock;
};

static struct dt_vgpio_dev g_dev;

/*
 * 解析设备树节点的所有 OF 属性，硬件信息完全由 DTS 注入
 */
static int dt_vgpio_parse_of(struct dt_vgpio_dev *dev)
{
    struct device_node *np = NULL;
    struct resource res;
    const char *str_val = NULL;
    int count, i, ret;

    /* 1. 优先通过路径查找节点，找不到再通过 compatible 匹配 */
    np = of_find_node_by_path(DT_NODE_PATH);
    if (!np) {
        np = of_find_compatible_node(NULL, NULL, DT_COMPATIBLE_STR);
    }
    if (!np) {
        pr_err("dt_vgpio: Failed to find OF node (%s or %s)\n",
               DT_NODE_PATH, DT_COMPATIBLE_STR);
        return -ENODEV;
    }

    /* 2. 检查节点状态 (status = "okay") */
    if (!of_device_is_available(np)) {
        pr_err("dt_vgpio: OF node %pOF is disabled\n", np);
        ret = -ENODEV;
        goto out_put_node;
    }

    strscpy(dev->dt_info.node_path, np->full_name ? np->full_name : DT_NODE_PATH,
            MAX_STR_LEN);

    /* 3. 读取字符串属性: compatible 和 label */
    if (of_property_read_string(np, "compatible", &str_val) == 0)
        strscpy(dev->dt_info.compatible, str_val, MAX_STR_LEN);

    if (of_property_read_string(np, "label", &str_val) == 0)
        strscpy(dev->dt_info.label, str_val, MAX_STR_LEN);

    /* 4. 读取单值 u32 整型属性 */
    of_property_read_u32(np, "led-count", &dev->dt_info.led_count);
    of_property_read_u32(np, "blink-interval-ms", &dev->dt_info.blink_interval_ms);

    /* 5. 读取布尔属性: default-enable */
    dev->dt_info.default_enable = of_property_read_bool(np, "default-enable") ? 1 : 0;

    /* 6. 读取 u32 数组属性: pin-map */
    count = of_property_count_u32_elems(np, "pin-map");
    if (count > 0) {
        u32 len = min_t(u32, count, MAX_PIN_MAP_COUNT);

        ret = of_property_read_u32_array(np, "pin-map", dev->dt_info.pin_map, len);
        if (ret == 0)
            dev->dt_info.pin_map_len = len;
    }

    /* 7. 读取字符串列表属性: supported-modes */
    count = of_property_count_strings(np, "supported-modes");
    if (count > 0) {
        u32 modes_len = min_t(u32, count, MAX_MODE_COUNT);

        for (i = 0; i < modes_len; i++) {
            if (of_property_read_string_index(np, "supported-modes", i, &str_val) == 0)
                strscpy(dev->dt_info.modes[i], str_val, MAX_STR_LEN);
        }
        dev->dt_info.mode_count = modes_len;
    }

    /* 8. 解析 reg 物理地址资源并直接完成 ioremap 映射 */
    ret = of_address_to_resource(np, 0, &res);
    if (ret) {
        pr_err("dt_vgpio: Failed to get reg resource from OF node: %d\n", ret);
        goto out_put_node;
    }
    dev->dt_info.phys_addr = (u64)res.start;
    dev->dt_info.reg_size = (u64)resource_size(&res);

    dev->reg_base = of_iomap(np, 0);
    if (!dev->reg_base) {
        pr_err("dt_vgpio: of_iomap failed for 0x%llx\n", dev->dt_info.phys_addr);
        ret = -ENOMEM;
        goto out_put_node;
    }

    /* 根据设备树 default-enable 属性初始化控制寄存器与数据寄存器 */
    writel(dev->dt_info.default_enable ? BIT(0) : 0, dev->reg_base + REG_CTRL_OFFSET);
    writel(0xFFFFFFFF, dev->reg_base + REG_DIR_OFFSET);
    writel(0x00000000, dev->reg_base + REG_DATA_OFFSET);

    pr_info("dt_vgpio: Parsed DT node [%s], label=%s, reg=0x%llx (size 0x%llx) -> virt=%px\n",
            dev->dt_info.node_path, dev->dt_info.label,
            dev->dt_info.phys_addr, dev->dt_info.reg_size, dev->reg_base);
    pr_info("dt_vgpio: led-count=%u, blink-interval=%ums, default-enable=%u, pins=%u, modes=%u\n",
            dev->dt_info.led_count, dev->dt_info.blink_interval_ms,
            dev->dt_info.default_enable, dev->dt_info.pin_map_len, dev->dt_info.mode_count);

    ret = 0;

out_put_node:
    of_node_put(np);
    return ret;
}

static int dt_vgpio_open(struct inode *inode, struct file *file)
{
    file->private_data = &g_dev;
    return 0;
}

static int dt_vgpio_release(struct inode *inode, struct file *file)
{
    file->private_data = NULL;
    return 0;
}

static ssize_t dt_vgpio_read(struct file *file, char __user *user_buf,
                             size_t count, loff_t *ppos)
{
    char kbuf[512];
    int pos = 0;
    u32 i, data_val;

    if (*ppos > 0)
        return 0;

    mutex_lock(&g_dev.lock);
    data_val = readl(g_dev.reg_base + REG_DATA_OFFSET);

    pos += scnprintf(kbuf + pos, sizeof(kbuf) - pos,
                     "Node:       %s\n"
                     "Compatible: %s\n"
                     "Label:      %s\n"
                     "PhysAddr:   0x%llx (Size: 0x%llx)\n"
                     "LedCount:   %u\n"
                     "Interval:   %u ms\n"
                     "DefaultEn:  %u\n"
                     "RegData:    0x%08X\n"
                     "PinMap:     ",
                     g_dev.dt_info.node_path,
                     g_dev.dt_info.compatible,
                     g_dev.dt_info.label,
                     g_dev.dt_info.phys_addr,
                     g_dev.dt_info.reg_size,
                     g_dev.dt_info.led_count,
                     g_dev.dt_info.blink_interval_ms,
                     g_dev.dt_info.default_enable,
                     data_val);

    for (i = 0; i < g_dev.dt_info.pin_map_len && pos < sizeof(kbuf) - 16; i++)
        pos += scnprintf(kbuf + pos, sizeof(kbuf) - pos, "%u ", g_dev.dt_info.pin_map[i]);

    pos += scnprintf(kbuf + pos, sizeof(kbuf) - pos, "\nModes:      ");
    for (i = 0; i < g_dev.dt_info.mode_count && pos < sizeof(kbuf) - 32; i++)
        pos += scnprintf(kbuf + pos, sizeof(kbuf) - pos, "%s ", g_dev.dt_info.modes[i]);

    pos += scnprintf(kbuf + pos, sizeof(kbuf) - pos, "\n");
    mutex_unlock(&g_dev.lock);

    if (pos > count)
        pos = count;

    if (copy_to_user(user_buf, kbuf, pos))
        return -EFAULT;

    *ppos += pos;
    return pos;
}

static long dt_vgpio_ioctl(struct file *file, unsigned int cmd, unsigned long arg)
{
    struct dt_vgpio_info info_copy;
    struct dt_vgpio_pin_op pin_op;
    u32 data_val;

    switch (cmd) {
    case DT_VGPIO_IOC_GET_INFO:
        mutex_lock(&g_dev.lock);
        g_dev.dt_info.current_data = readl(g_dev.reg_base + REG_DATA_OFFSET);
        info_copy = g_dev.dt_info;
        mutex_unlock(&g_dev.lock);

        if (copy_to_user((void __user *)arg, &info_copy, sizeof(info_copy)))
            return -EFAULT;
        return 0;

    case DT_VGPIO_IOC_SET_PIN:
        if (copy_from_user(&pin_op, (void __user *)arg, sizeof(pin_op)))
            return -EFAULT;
        if (pin_op.pin >= 32)
            return -EINVAL;

        mutex_lock(&g_dev.lock);
        data_val = readl(g_dev.reg_base + REG_DATA_OFFSET);
        if (pin_op.val)
            data_val |= BIT(pin_op.pin);
        else
            data_val &= ~BIT(pin_op.pin);
        writel(data_val, g_dev.reg_base + REG_DATA_OFFSET);
        mutex_unlock(&g_dev.lock);
        return 0;

    case DT_VGPIO_IOC_GET_PIN:
        if (copy_from_user(&pin_op, (void __user *)arg, sizeof(pin_op)))
            return -EFAULT;
        if (pin_op.pin >= 32)
            return -EINVAL;

        mutex_lock(&g_dev.lock);
        data_val = readl(g_dev.reg_base + REG_DATA_OFFSET);
        pin_op.val = (data_val & BIT(pin_op.pin)) ? 1 : 0;
        mutex_unlock(&g_dev.lock);

        if (copy_to_user((void __user *)arg, &pin_op, sizeof(pin_op)))
            return -EFAULT;
        return 0;

    default:
        return -ENOTTY;
    }
}

static const struct file_operations dt_vgpio_fops = {
    .owner          = THIS_MODULE,
    .open           = dt_vgpio_open,
    .release        = dt_vgpio_release,
    .read           = dt_vgpio_read,
    .unlocked_ioctl = dt_vgpio_ioctl,
};

static int __init dt_vgpio_init(void)
{
    int ret;

    memset(&g_dev, 0, sizeof(g_dev));
    mutex_init(&g_dev.lock);

    ret = dt_vgpio_parse_of(&g_dev);
    if (ret)
        return ret;

    ret = alloc_chrdev_region(&g_dev.dev_num, 0, 1, DEVICE_NAME);
    if (ret < 0)
        goto err_unmap;

    cdev_init(&g_dev.cdev, &dt_vgpio_fops);
    g_dev.cdev.owner = THIS_MODULE;
    ret = cdev_add(&g_dev.cdev, g_dev.dev_num, 1);
    if (ret < 0)
        goto err_chrdev;

#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 4, 0)
    g_dev.dev_class = class_create(CLASS_NAME);
#else
    g_dev.dev_class = class_create(THIS_MODULE, CLASS_NAME);
#endif
    if (IS_ERR(g_dev.dev_class)) {
        ret = PTR_ERR(g_dev.dev_class);
        goto err_cdev;
    }

    g_dev.dev_device = device_create(g_dev.dev_class, NULL, g_dev.dev_num, NULL, DEVICE_NAME);
    if (IS_ERR(g_dev.dev_device)) {
        ret = PTR_ERR(g_dev.dev_device);
        goto err_class;
    }

    pr_info("dt_vgpio: Driver initialized at /dev/%s\n", DEVICE_NAME);
    return 0;

err_class:
    class_destroy(g_dev.dev_class);
err_cdev:
    cdev_del(&g_dev.cdev);
err_chrdev:
    unregister_chrdev_region(g_dev.dev_num, 1);
err_unmap:
    iounmap(g_dev.reg_base);
    return ret;
}

static void __exit dt_vgpio_exit(void)
{
    device_destroy(g_dev.dev_class, g_dev.dev_num);
    class_destroy(g_dev.dev_class);
    cdev_del(&g_dev.cdev);
    unregister_chrdev_region(g_dev.dev_num, 1);
    iounmap(g_dev.reg_base);
    pr_info("dt_vgpio: Driver unloaded\n");
}

module_init(dt_vgpio_init);
module_exit(dt_vgpio_exit);
