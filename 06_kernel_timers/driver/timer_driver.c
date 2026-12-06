#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/fs.h>
#include <linux/cdev.h>
#include <linux/device.h>
#include <linux/uaccess.h>
#include <linux/timer.h>
#include <linux/hrtimer.h>
#include <linux/jiffies.h>
#include <linux/ktime.h>
#include <linux/spinlock.h>
#include <linux/version.h>

#include "timer_driver.h"

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Lekong");
MODULE_DESCRIPTION("Project 06: Dynamic timer_list & High-Resolution hrtimer Driver");
MODULE_VERSION("1.0");

struct ktimer_dev {
    dev_t dev_num;
    struct cdev cdev;
    struct class *dev_class;
    struct device *dev_device;

    /* 1. 标准动态内核定时器 (基于 jiffies, 适合 ms~s 级轮询/LED翻转) */
    struct timer_list std_timer;
    bool std_running;
    u32 std_period_ms;
    u32 led_level;
    u64 std_tick_count;

    /* 2. 高精度内核定时器 (基于 ktime_t, 适合 us/ns 级精确控制) */
    struct hrtimer hr_timer;
    bool hr_running;
    u32 hr_period_us;
    u64 hr_tick_count;
    u64 hr_last_ts_ns;
    u64 hr_last_delta_ns;

    /* 定时器回调处于软中断(原子)上下文，必须使用 spinlock 保护共享状态 */
    spinlock_t lock;
};

static struct ktimer_dev g_dev;

/*
 * 标准定时器回调函数 (运行在软中断上下文，不可休眠)
 */
static void std_timer_callback(struct timer_list *t)
{
    struct ktimer_dev *dev = from_timer(dev, t, std_timer);
    unsigned long flags;
    bool keep_running;
    u32 period_ms;

    spin_lock_irqsave(&dev->lock, flags);
    dev->std_tick_count++;
    dev->led_level = !dev->led_level; /* 模拟硬件电平周期性翻转 */
    keep_running = dev->std_running;
    period_ms = dev->std_period_ms;
    spin_unlock_irqrestore(&dev->lock, flags);

    /* 若仍处于运行状态，通过 mod_timer 重新装填下一次超时时间 */
    if (keep_running)
        mod_timer(&dev->std_timer, jiffies + msecs_to_jiffies(period_ms));
}

/*
 * 高精度定时器回调函数 (运行在硬/软中断上下文，不可休眠)
 */
static enum hrtimer_restart hr_timer_callback(struct hrtimer *timer)
{
    struct ktimer_dev *dev = container_of(timer, struct ktimer_dev, hr_timer);
    unsigned long flags;
    u64 now_ns = ktime_get_ns();
    bool keep_running;
    u32 period_us;

    spin_lock_irqsave(&dev->lock, flags);
    dev->hr_tick_count++;
    if (dev->hr_last_ts_ns != 0)
        dev->hr_last_delta_ns = now_ns - dev->hr_last_ts_ns;
    dev->hr_last_ts_ns = now_ns;
    keep_running = dev->hr_running;
    period_us = dev->hr_period_us;
    spin_unlock_irqrestore(&dev->lock, flags);

    if (!keep_running)
        return HRTIMER_NORESTART;

    /* 推进下一次到期时间，并返回 HRTIMER_RESTART 实现无漂移周期触发 */
    hrtimer_forward_now(timer, ns_to_ktime((u64)period_us * 1000ULL));
    return HRTIMER_RESTART;
}

static int ktimer_open(struct inode *inode, struct file *file)
{
    file->private_data = &g_dev;
    return 0;
}

static int ktimer_release(struct inode *inode, struct file *file)
{
    file->private_data = NULL;
    return 0;
}

static ssize_t ktimer_read(struct file *file, char __user *user_buf,
                           size_t count, loff_t *ppos)
{
    struct ktimer_dev *dev = file->private_data;
    char kbuf[256];
    unsigned long flags;
    struct timer_status st;
    int len;

    if (*ppos > 0)
        return 0;

    spin_lock_irqsave(&dev->lock, flags);
    st.std_running = dev->std_running ? 1 : 0;
    st.std_period_ms = dev->std_period_ms;
    st.led_level = dev->led_level;
    st.std_tick_count = dev->std_tick_count;
    st.hr_running = dev->hr_running ? 1 : 0;
    st.hr_period_us = dev->hr_period_us;
    st.hr_tick_count = dev->hr_tick_count;
    st.hr_last_delta_ns = dev->hr_last_delta_ns;
    spin_unlock_irqrestore(&dev->lock, flags);

    len = scnprintf(kbuf, sizeof(kbuf),
                    "[timer_list] running=%u, period=%u ms, led_level=%u, ticks=%llu\n"
                    "[hrtimer]    running=%u, period=%u us, last_delta=%llu ns, ticks=%llu\n",
                    st.std_running, st.std_period_ms, st.led_level, st.std_tick_count,
                    st.hr_running, st.hr_period_us, st.hr_last_delta_ns, st.hr_tick_count);

    if (len > count)
        len = count;

    if (copy_to_user(user_buf, kbuf, len))
        return -EFAULT;

    *ppos += len;
    return len;
}

static long ktimer_ioctl(struct file *file, unsigned int cmd, unsigned long arg)
{
    struct ktimer_dev *dev = file->private_data;
    unsigned long flags;
    struct timer_status st;
    u32 val;

    switch (cmd) {
    case TIMER_IOC_START:
        if (copy_from_user(&val, (void __user *)arg, sizeof(val)))
            return -EFAULT;

        if (val & TIMER_SEL_STD) {
            u32 period_ms;
            spin_lock_irqsave(&dev->lock, flags);
            dev->std_running = true;
            period_ms = dev->std_period_ms;
            spin_unlock_irqrestore(&dev->lock, flags);

            mod_timer(&dev->std_timer, jiffies + msecs_to_jiffies(period_ms));
        }

        if (val & TIMER_SEL_HR) {
            u32 period_us;
            spin_lock_irqsave(&dev->lock, flags);
            dev->hr_running = true;
            dev->hr_last_ts_ns = 0;
            period_us = dev->hr_period_us;
            spin_unlock_irqrestore(&dev->lock, flags);

            hrtimer_start(&dev->hr_timer,
                          ns_to_ktime((u64)period_us * 1000ULL),
                          HRTIMER_MODE_REL);
        }
        return 0;

    case TIMER_IOC_STOP:
        if (copy_from_user(&val, (void __user *)arg, sizeof(val)))
            return -EFAULT;

        if (val & TIMER_SEL_STD) {
            spin_lock_irqsave(&dev->lock, flags);
            dev->std_running = false;
            spin_unlock_irqrestore(&dev->lock, flags);

            /* 使用 del_timer_sync 等待正在执行的回调安全退出后再返回 */
            del_timer_sync(&dev->std_timer);
        }

        if (val & TIMER_SEL_HR) {
            spin_lock_irqsave(&dev->lock, flags);
            dev->hr_running = false;
            spin_unlock_irqrestore(&dev->lock, flags);

            hrtimer_cancel(&dev->hr_timer);
        }
        return 0;

    case TIMER_IOC_SET_STD_PERIOD:
        if (copy_from_user(&val, (void __user *)arg, sizeof(val)))
            return -EFAULT;
        if (val == 0 || val > 60000)
            return -EINVAL;

        spin_lock_irqsave(&dev->lock, flags);
        dev->std_period_ms = val;
        spin_unlock_irqrestore(&dev->lock, flags);

        /* 若正在运行，立即按新周期重新触发 mod_timer */
        if (dev->std_running)
            mod_timer(&dev->std_timer, jiffies + msecs_to_jiffies(val));
        return 0;

    case TIMER_IOC_SET_HR_PERIOD:
        if (copy_from_user(&val, (void __user *)arg, sizeof(val)))
            return -EFAULT;
        if (val < 50 || val > 1000000)
            return -EINVAL;

        spin_lock_irqsave(&dev->lock, flags);
        dev->hr_period_us = val;
        spin_unlock_irqrestore(&dev->lock, flags);

        if (dev->hr_running) {
            hrtimer_cancel(&dev->hr_timer);
            hrtimer_start(&dev->hr_timer,
                          ns_to_ktime((u64)val * 1000ULL),
                          HRTIMER_MODE_REL);
        }
        return 0;

    case TIMER_IOC_GET_STATUS:
        spin_lock_irqsave(&dev->lock, flags);
        st.std_running = dev->std_running ? 1 : 0;
        st.std_period_ms = dev->std_period_ms;
        st.led_level = dev->led_level;
        st.std_tick_count = dev->std_tick_count;
        st.hr_running = dev->hr_running ? 1 : 0;
        st.hr_period_us = dev->hr_period_us;
        st.hr_tick_count = dev->hr_tick_count;
        st.hr_last_delta_ns = dev->hr_last_delta_ns;
        spin_unlock_irqrestore(&dev->lock, flags);

        if (copy_to_user((void __user *)arg, &st, sizeof(st)))
            return -EFAULT;
        return 0;

    case TIMER_IOC_RESET_COUNTS:
        spin_lock_irqsave(&dev->lock, flags);
        dev->std_tick_count = 0;
        dev->hr_tick_count = 0;
        dev->hr_last_ts_ns = 0;
        dev->hr_last_delta_ns = 0;
        spin_unlock_irqrestore(&dev->lock, flags);
        return 0;

    default:
        return -ENOTTY;
    }
}

static const struct file_operations ktimer_fops = {
    .owner          = THIS_MODULE,
    .open           = ktimer_open,
    .release        = ktimer_release,
    .read           = ktimer_read,
    .unlocked_ioctl = ktimer_ioctl,
};

static int __init ktimer_init(void)
{
    int ret;

    memset(&g_dev, 0, sizeof(g_dev));
    spin_lock_init(&g_dev.lock);
    g_dev.std_period_ms = 100;  /* 默认 100ms */
    g_dev.hr_period_us = 1000;  /* 默认 1000us (1ms) */

    /* 初始化标准动态定时器与高精度定时器 */
    timer_setup(&g_dev.std_timer, std_timer_callback, 0);
    hrtimer_init(&g_dev.hr_timer, CLOCK_MONOTONIC, HRTIMER_MODE_REL);
    g_dev.hr_timer.function = hr_timer_callback;

    ret = alloc_chrdev_region(&g_dev.dev_num, 0, 1, DEVICE_NAME);
    if (ret < 0)
        return ret;

    cdev_init(&g_dev.cdev, &ktimer_fops);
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

    pr_info("ktimer_dev: Loaded! /dev/%s ready (HZ=%d)\n", DEVICE_NAME, HZ);
    return 0;

err_class:
    class_destroy(g_dev.dev_class);
err_cdev:
    cdev_del(&g_dev.cdev);
err_chrdev:
    unregister_chrdev_region(g_dev.dev_num, 1);
    return ret;
}

static void __exit ktimer_exit(void)
{
    unsigned long flags;

    /* 卸载前必须同步停掉两个定时器，防止模块卸载后回调访问已释放代码段崩溃 */
    spin_lock_irqsave(&g_dev.lock, flags);
    g_dev.std_running = false;
    g_dev.hr_running = false;
    spin_unlock_irqrestore(&g_dev.lock, flags);

    del_timer_sync(&g_dev.std_timer);
    hrtimer_cancel(&g_dev.hr_timer);

    device_destroy(g_dev.dev_class, g_dev.dev_num);
    class_destroy(g_dev.dev_class);
    cdev_del(&g_dev.cdev);
    unregister_chrdev_region(g_dev.dev_num, 1);

    pr_info("ktimer_dev: Unloaded safely\n");
}

module_init(ktimer_init);
module_exit(ktimer_exit);
