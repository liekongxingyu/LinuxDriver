#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/of.h>
#include <linux/fs.h>
#include <linux/cdev.h>
#include <linux/device.h>
#include <linux/uaccess.h>
#include <linux/mutex.h>
#include <linux/version.h>
#include <linux/gpio/consumer.h>
#include <linux/pinctrl/consumer.h>

#include "gpiod_switch.h"

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Lekong");
MODULE_DESCRIPTION("Project 04: Pinctrl & GPIOD Consumer Switch Driver (LED + Beeper)");
MODULE_VERSION("1.0");

struct gpiod_switch_dev {
    dev_t dev_num;
    struct cdev cdev;
    struct class *dev_class;
    struct device *dev_device;

    struct pinctrl *pctl;
    struct pinctrl_state *state_default;
    struct pinctrl_state *state_sleep;
    bool pinctrl_active;

    struct gpio_desc *led_gpio;
    struct gpio_desc *beep_gpio;
    struct mutex lock;
};

static struct gpiod_switch_dev *g_sw;

static int gpiod_switch_open(struct inode *inode, struct file *file)
{
    file->private_data = g_sw;
    return 0;
}

static int gpiod_switch_release(struct inode *inode, struct file *file)
{
    file->private_data = NULL;
    return 0;
}

static ssize_t gpiod_switch_read(struct file *file, char __user *user_buf,
                                 size_t count, loff_t *ppos)
{
    struct gpiod_switch_dev *sw = file->private_data;
    char kbuf[128];
    int len;

    if (*ppos > 0)
        return 0;

    mutex_lock(&sw->lock);
    len = scnprintf(kbuf, sizeof(kbuf),
                    "LED(logical): %d | BEEP(logical): %d | Pinctrl: %s\n",
                    gpiod_get_value(sw->led_gpio),
                    gpiod_get_value(sw->beep_gpio),
                    sw->pinctrl_active ? "default" : "sleep");
    mutex_unlock(&sw->lock);

    if (len > count)
        len = count;

    if (copy_to_user(user_buf, kbuf, len))
        return -EFAULT;

    *ppos += len;
    return len;
}

static ssize_t gpiod_switch_write(struct file *file, const char __user *user_buf,
                                  size_t count, loff_t *ppos)
{
    struct gpiod_switch_dev *sw = file->private_data;
    char kbuf[8];
    size_t copy_len = min(count, sizeof(kbuf) - 1);

    if (copy_from_user(kbuf, user_buf, copy_len))
        return -EFAULT;
    kbuf[copy_len] = '\0';

    mutex_lock(&sw->lock);
    if (kbuf[0] == '1') {
        gpiod_set_value(sw->led_gpio, 1);
    } else if (kbuf[0] == '0') {
        gpiod_set_value(sw->led_gpio, 0);
    }
    mutex_unlock(&sw->lock);

    return (ssize_t)count;
}

static long gpiod_switch_ioctl(struct file *file, unsigned int cmd, unsigned long arg)
{
    struct gpiod_switch_dev *sw = file->private_data;
    struct gpiod_switch_ctrl ctrl;
    struct gpiod_switch_status status;
    __u32 sleep_flag;

    switch (cmd) {
    case GPIOD_SW_IOC_SET:
        if (copy_from_user(&ctrl, (void __user *)arg, sizeof(ctrl)))
            return -EFAULT;

        mutex_lock(&sw->lock);
        if (ctrl.target == SWITCH_TARGET_LED) {
            gpiod_set_value(sw->led_gpio, ctrl.state ? 1 : 0);
        } else if (ctrl.target == SWITCH_TARGET_BEEP) {
            gpiod_set_value(sw->beep_gpio, ctrl.state ? 1 : 0);
        } else {
            mutex_unlock(&sw->lock);
            return -EINVAL;
        }
        mutex_unlock(&sw->lock);
        return 0;

    case GPIOD_SW_IOC_GET:
        mutex_lock(&sw->lock);
        status.led_logical = gpiod_get_value(sw->led_gpio);
        status.beep_logical = gpiod_get_value(sw->beep_gpio);
        status.pinctrl_active = sw->pinctrl_active ? 1 : 0;
        mutex_unlock(&sw->lock);

        if (copy_to_user((void __user *)arg, &status, sizeof(status)))
            return -EFAULT;
        return 0;

    case GPIOD_SW_IOC_SLEEP:
        if (copy_from_user(&sleep_flag, (void __user *)arg, sizeof(sleep_flag)))
            return -EFAULT;

        mutex_lock(&sw->lock);
        if (!IS_ERR_OR_NULL(sw->pctl)) {
            if (sleep_flag && !IS_ERR_OR_NULL(sw->state_sleep)) {
                pinctrl_select_state(sw->pctl, sw->state_sleep);
                sw->pinctrl_active = false;
            } else if (!sleep_flag && !IS_ERR_OR_NULL(sw->state_default)) {
                pinctrl_select_state(sw->pctl, sw->state_default);
                sw->pinctrl_active = true;
            }
        } else {
            sw->pinctrl_active = !sleep_flag;
        }
        mutex_unlock(&sw->lock);
        return 0;

    default:
        return -ENOTTY;
    }
}

static const struct file_operations gpiod_switch_fops = {
    .owner          = THIS_MODULE,
    .open           = gpiod_switch_open,
    .release        = gpiod_switch_release,
    .read           = gpiod_switch_read,
    .write          = gpiod_switch_write,
    .unlocked_ioctl = gpiod_switch_ioctl,
};

static int gpiod_switch_probe(struct platform_device *pdev)
{
    struct gpiod_switch_dev *sw;
    int ret;

    sw = devm_kzalloc(&pdev->dev, sizeof(*sw), GFP_KERNEL);
    if (!sw)
        return -ENOMEM;

    mutex_init(&sw->lock);
    platform_set_drvdata(pdev, sw);

    /*
     * 1. 通过 pinctrl 子系统接管引脚复用与电气属性 (default / sleep 状态)
     */
    sw->pctl = devm_pinctrl_get(&pdev->dev);
    if (IS_ERR(sw->pctl)) {
        dev_warn(&pdev->dev, "pinctrl not available (%ld), continuing\n", PTR_ERR(sw->pctl));
        sw->pctl = NULL;
    } else if (sw->pctl) {
        sw->state_default = pinctrl_lookup_state(sw->pctl, "default");
        sw->state_sleep = pinctrl_lookup_state(sw->pctl, "sleep");
        if (!IS_ERR_OR_NULL(sw->state_default))
            pinctrl_select_state(sw->pctl, sw->state_default);
    }
    sw->pinctrl_active = true;

    /*
     * 2. 通过现代 gpiod 描述符接口从设备树获取 led-gpios 与 beep-gpios
     */
    sw->led_gpio = devm_gpiod_get(&pdev->dev, "led", GPIOD_OUT_LOW);
    if (IS_ERR(sw->led_gpio))
        return dev_err_probe(&pdev->dev, PTR_ERR(sw->led_gpio), "Failed to get led-gpios\n");

    sw->beep_gpio = devm_gpiod_get(&pdev->dev, "beep", GPIOD_OUT_LOW);
    if (IS_ERR(sw->beep_gpio))
        return dev_err_probe(&pdev->dev, PTR_ERR(sw->beep_gpio), "Failed to get beep-gpios\n");

    /* 显式确保输出方向并初始化为逻辑低电平（关闭） */
    gpiod_direction_output(sw->led_gpio, 0);
    gpiod_direction_output(sw->beep_gpio, 0);

    /*
     * 3. 创建字符设备节点 /dev/gpiod_switch
     */
    ret = alloc_chrdev_region(&sw->dev_num, 0, 1, DEVICE_NAME);
    if (ret < 0)
        return ret;

    cdev_init(&sw->cdev, &gpiod_switch_fops);
    sw->cdev.owner = THIS_MODULE;
    ret = cdev_add(&sw->cdev, sw->dev_num, 1);
    if (ret < 0)
        goto err_chrdev;

#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 4, 0)
    sw->dev_class = class_create(CLASS_NAME);
#else
    sw->dev_class = class_create(THIS_MODULE, CLASS_NAME);
#endif
    if (IS_ERR(sw->dev_class)) {
        ret = PTR_ERR(sw->dev_class);
        goto err_cdev;
    }

    sw->dev_device = device_create(sw->dev_class, NULL, sw->dev_num, NULL, DEVICE_NAME);
    if (IS_ERR(sw->dev_device)) {
        ret = PTR_ERR(sw->dev_device);
        goto err_class;
    }

    g_sw = sw;
    dev_info(&pdev->dev, "gpiod_switch probed! /dev/%s ready (LED=ACTIVE_HIGH, BEEP=ACTIVE_LOW)\n",
             DEVICE_NAME);
    return 0;

err_class:
    class_destroy(sw->dev_class);
err_cdev:
    cdev_del(&sw->cdev);
err_chrdev:
    unregister_chrdev_region(sw->dev_num, 1);
    return ret;
}

static int gpiod_switch_remove(struct platform_device *pdev)
{
    struct gpiod_switch_dev *sw = platform_get_drvdata(pdev);

    gpiod_set_value(sw->led_gpio, 0);
    gpiod_set_value(sw->beep_gpio, 0);

    device_destroy(sw->dev_class, sw->dev_num);
    class_destroy(sw->dev_class);
    cdev_del(&sw->cdev);
    unregister_chrdev_region(sw->dev_num, 1);
    g_sw = NULL;

    dev_info(&pdev->dev, "gpiod_switch removed\n");
    return 0;
}

static const struct of_device_id gpiod_switch_of_match[] = {
    { .compatible = "lekong,gpiod-switch" },
    { /* sentinel */ }
};
MODULE_DEVICE_TABLE(of, gpiod_switch_of_match);

static struct platform_driver gpiod_switch_driver = {
    .probe  = gpiod_switch_probe,
    .remove = gpiod_switch_remove,
    .driver = {
        .name           = "gpiod_switch",
        .of_match_table = gpiod_switch_of_match,
    },
};

module_platform_driver(gpiod_switch_driver);
