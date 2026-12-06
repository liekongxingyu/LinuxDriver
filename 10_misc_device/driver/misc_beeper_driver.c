#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/fs.h>
#include <linux/miscdevice.h>
#include <linux/uaccess.h>
#include <linux/mutex.h>

#include "misc_beeper_driver.h"

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Lekong");
MODULE_DESCRIPTION("Project 10: Lightweight Misc Device Driver (Major 10)");
MODULE_VERSION("1.0");

struct beeper_dev {
    struct mutex lock;
    struct misc_beeper_status status;
};

static struct beeper_dev g_beeper;

static int beeper_open(struct inode *inode, struct file *file)
{
    file->private_data = &g_beeper;
    return 0;
}

static int beeper_release(struct inode *inode, struct file *file)
{
    file->private_data = NULL;
    return 0;
}

static ssize_t beeper_read(struct file *file, char __user *user_buf,
                           size_t count, loff_t *ppos)
{
    struct beeper_dev *dev = file->private_data;
    char kbuf[128];
    int len;

    if (*ppos > 0)
        return 0;

    mutex_lock(&dev->lock);
    len = scnprintf(kbuf, sizeof(kbuf),
                    "BEEPER=%s | FREQ=%uHz | TOGGLES=%llu\n",
                    dev->status.enabled ? "ON" : "OFF",
                    dev->status.freq_hz,
                    dev->status.toggle_count);
    mutex_unlock(&dev->lock);

    if (len > count)
        len = count;

    if (copy_to_user(user_buf, kbuf, len))
        return -EFAULT;

    *ppos += len;
    return len;
}

static ssize_t beeper_write(struct file *file, const char __user *user_buf,
                            size_t count, loff_t *ppos)
{
    struct beeper_dev *dev = file->private_data;
    char kbuf[8];
    size_t copy_len = min(count, sizeof(kbuf) - 1);

    if (copy_from_user(kbuf, user_buf, copy_len))
        return -EFAULT;
    kbuf[copy_len] = '\0';

    mutex_lock(&dev->lock);
    if (kbuf[0] == '1') {
        dev->status.enabled = 1;
        dev->status.toggle_count++;
    } else if (kbuf[0] == '0') {
        dev->status.enabled = 0;
        dev->status.toggle_count++;
    }
    mutex_unlock(&dev->lock);

    return (ssize_t)count;
}

static long beeper_ioctl(struct file *file, unsigned int cmd, unsigned long arg)
{
    struct beeper_dev *dev = file->private_data;
    struct misc_beeper_status st_copy;
    u32 freq;

    switch (cmd) {
    case MISC_BEEP_IOC_ON:
        mutex_lock(&dev->lock);
        dev->status.enabled = 1;
        dev->status.toggle_count++;
        mutex_unlock(&dev->lock);
        return 0;

    case MISC_BEEP_IOC_OFF:
        mutex_lock(&dev->lock);
        dev->status.enabled = 0;
        dev->status.toggle_count++;
        mutex_unlock(&dev->lock);
        return 0;

    case MISC_BEEP_IOC_SET_FREQ:
        if (copy_from_user(&freq, (void __user *)arg, sizeof(freq)))
            return -EFAULT;
        if (freq < 20 || freq > 20000)
            return -EINVAL;

        mutex_lock(&dev->lock);
        dev->status.freq_hz = freq;
        mutex_unlock(&dev->lock);
        return 0;

    case MISC_BEEP_IOC_GET_STAT:
        mutex_lock(&dev->lock);
        st_copy = dev->status;
        mutex_unlock(&dev->lock);

        if (copy_to_user((void __user *)arg, &st_copy, sizeof(st_copy)))
            return -EFAULT;
        return 0;

    default:
        return -ENOTTY;
    }
}

static const struct file_operations beeper_fops = {
    .owner          = THIS_MODULE,
    .open           = beeper_open,
    .release        = beeper_release,
    .read           = beeper_read,
    .write          = beeper_write,
    .unlocked_ioctl = beeper_ioctl,
};

/*
 * miscdevice 核心定义：
 * 无需 alloc_chrdev_region / cdev_add / class_create / device_create，
 * 由内核杂项设备核心统一分配主设备号 10 + 动态次设备号，并自动生成 /dev/misc_beeper
 */
static struct miscdevice g_misc_beeper = {
    .minor = MISC_DYNAMIC_MINOR,
    .name  = DEVICE_NAME,
    .fops  = &beeper_fops,
};

static int __init misc_beeper_init(void)
{
    int ret;

    mutex_init(&g_beeper.lock);
    g_beeper.status.enabled = 0;
    g_beeper.status.freq_hz = 2000;
    g_beeper.status.toggle_count = 0;

    ret = misc_register(&g_misc_beeper);
    if (ret) {
        pr_err("misc_beeper: misc_register failed: %d\n", ret);
        return ret;
    }

    pr_info("misc_beeper: Registered /dev/%s (major=10, minor=%d)\n",
            g_misc_beeper.name, g_misc_beeper.minor);
    return 0;
}

static void __exit misc_beeper_exit(void)
{
    misc_deregister(&g_misc_beeper);
    mutex_destroy(&g_beeper.lock);
    pr_info("misc_beeper: Unregistered cleanly\n");
}

module_init(misc_beeper_init);
module_exit(misc_beeper_exit);
