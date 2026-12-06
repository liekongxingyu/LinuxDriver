#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/of.h>
#include <linux/fs.h>
#include <linux/cdev.h>
#include <linux/device.h>
#include <linux/uaccess.h>
#include <linux/interrupt.h>
#include <linux/timer.h>
#include <linux/workqueue.h>
#include <linux/delay.h>
#include <linux/mutex.h>
#include <linux/spinlock.h>
#include <linux/version.h>

#include "irq_key_driver.h"

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Lekong");
MODULE_DESCRIPTION("Project 07: Hardware IRQ, Debounce Timer & Workqueue Driver");
MODULE_VERSION("1.0");

struct irq_key_dev {
    dev_t dev_num;
    struct cdev cdev;
    struct class *dev_class;
    struct device *dev_device;

    int irq;
    u32 debounce_ms;

    struct timer_list debounce_timer;   /* 消抖定时器 */
    struct work_struct key_work;        /* 中断下半部工作队列 */

    spinlock_t irq_lock;                /* 保护上半部计数 */
    struct mutex work_lock;             /* 保护下半部处理结果（可休眠上下文） */

    u64 raw_irq_count;
    u64 valid_press_count;
    char last_worker[32];
};

static struct irq_key_dev *g_key;

/*
 * 1. 中断上半部 (Hard IRQ 上下文，绝对不可休眠，执行必须极快)
 *    每次物理边沿抖动都会触发一次本函数，每次只需重置消抖定时器窗口即可退出
 */
static irqreturn_t key_irq_top_half(int irq, void *dev_id)
{
    struct irq_key_dev *dev = dev_id;
    unsigned long flags;

    spin_lock_irqsave(&dev->irq_lock, flags);
    dev->raw_irq_count++;
    spin_unlock_irqrestore(&dev->irq_lock, flags);

    /* 刷新消抖定时器的到期时间：只要抖动没停，定时器就一直被向后推迟 */
    mod_timer(&dev->debounce_timer, jiffies + msecs_to_jiffies(dev->debounce_ms));

    return IRQ_HANDLED;
}

/*
 * 2. 定时器消抖回调 (SoftIRQ 上下文)
 *    只有当最后一次抖动过去 debounce_ms 毫秒后依然安静，才会真正触发本函数
 */
static void key_debounce_timer_cb(struct timer_list *t)
{
    struct irq_key_dev *dev = from_timer(dev, t, debounce_timer);

    /* 把耗时业务逻辑交给工作队列，去进程上下文中执行 */
    schedule_work(&dev->key_work);
}

/*
 * 3. 中断下半部：工作队列处理函数 (运行在 kworker 内核进程上下文，可以安全休眠与加互斥锁！)
 */
static void key_work_handler(struct work_struct *work)
{
    struct irq_key_dev *dev = container_of(work, struct irq_key_dev, key_work);

    /* 模拟耗时操作（如读取慢速 I2C 传感器、写入文件或网络上报），此处允许 msleep 休眠 */
    msleep(5);

    mutex_lock(&dev->work_lock);
    dev->valid_press_count++;
    strscpy(dev->last_worker, current->comm, sizeof(dev->last_worker));
    mutex_unlock(&dev->work_lock);

    pr_info("irq_key: [Bottom-Half Workqueue '%s'] Valid key press #%llu processed!\n",
            current->comm, dev->valid_press_count);
}

static int irq_key_open(struct inode *inode, struct file *file)
{
    file->private_data = g_key;
    return 0;
}

static int irq_key_release(struct inode *inode, struct file *file)
{
    file->private_data = NULL;
    return 0;
}

static ssize_t irq_key_read(struct file *file, char __user *user_buf,
                            size_t count, loff_t *ppos)
{
    struct irq_key_dev *dev = file->private_data;
    char kbuf[256];
    unsigned long flags;
    u64 raw_cnt, valid_cnt;
    char worker[32];
    int len;

    if (*ppos > 0)
        return 0;

    spin_lock_irqsave(&dev->irq_lock, flags);
    raw_cnt = dev->raw_irq_count;
    spin_unlock_irqrestore(&dev->irq_lock, flags);

    mutex_lock(&dev->work_lock);
    valid_cnt = dev->valid_press_count;
    strscpy(worker, dev->last_worker, sizeof(worker));
    mutex_unlock(&dev->work_lock);

    len = scnprintf(kbuf, sizeof(kbuf),
                    "LinuxIRQ=%d | Debounce=%ums | RawIRQs=%llu | ValidPresses=%llu | Worker=%s\n",
                    dev->irq, dev->debounce_ms, raw_cnt, valid_cnt,
                    worker[0] ? worker : "none");

    if (len > count)
        len = count;

    if (copy_to_user(user_buf, kbuf, len))
        return -EFAULT;

    *ppos += len;
    return len;
}

static long irq_key_ioctl(struct file *file, unsigned int cmd, unsigned long arg)
{
    struct irq_key_dev *dev = file->private_data;
    struct irq_key_stats st;
    unsigned long flags;
    u32 bounce_cnt, i;

    switch (cmd) {
    case IRQ_KEY_IOC_GET_STATS:
        memset(&st, 0, sizeof(st));
        st.linux_irq = (u32)dev->irq;
        st.debounce_ms = dev->debounce_ms;

        spin_lock_irqsave(&dev->irq_lock, flags);
        st.raw_irq_count = dev->raw_irq_count;
        spin_unlock_irqrestore(&dev->irq_lock, flags);

        mutex_lock(&dev->work_lock);
        st.valid_press_count = dev->valid_press_count;
        strscpy(st.last_worker, dev->last_worker, sizeof(st.last_worker));
        mutex_unlock(&dev->work_lock);

        if (copy_to_user((void __user *)arg, &st, sizeof(st)))
            return -EFAULT;
        return 0;

    case IRQ_KEY_IOC_SIM_BOUNCE:
        if (copy_from_user(&bounce_cnt, (void __user *)arg, sizeof(bounce_cnt)))
            return -EFAULT;
        if (bounce_cnt == 0 || bounce_cnt > 50)
            return -EINVAL;

        /*
         * 向 ARM GIC 硬件中断控制器注入连续抖动（间隔 2ms < 消抖窗口 30ms），
         * 验证真实硬件中断触发、定时器合并消抖与工作队列下半部执行全链路
         */
        for (i = 0; i < bounce_cnt; i++) {
            int ret = irq_set_irqchip_state(dev->irq, IRQCHIP_STATE_PENDING, true);
            if (ret)
                return ret;
            if (i + 1 < bounce_cnt)
                msleep(2);
        }
        return 0;

    case IRQ_KEY_IOC_RESET_STATS:
        spin_lock_irqsave(&dev->irq_lock, flags);
        dev->raw_irq_count = 0;
        spin_unlock_irqrestore(&dev->irq_lock, flags);

        mutex_lock(&dev->work_lock);
        dev->valid_press_count = 0;
        dev->last_worker[0] = '\0';
        mutex_unlock(&dev->work_lock);
        return 0;

    default:
        return -ENOTTY;
    }
}

static const struct file_operations irq_key_fops = {
    .owner          = THIS_MODULE,
    .open           = irq_key_open,
    .release        = irq_key_release,
    .read           = irq_key_read,
    .unlocked_ioctl = irq_key_ioctl,
};

static int irq_key_probe(struct platform_device *pdev)
{
    struct irq_key_dev *dev;
    int ret;

    dev = devm_kzalloc(&pdev->dev, sizeof(*dev), GFP_KERNEL);
    if (!dev)
        return -ENOMEM;

    spin_lock_init(&dev->irq_lock);
    mutex_init(&dev->work_lock);
    dev->debounce_ms = 30;
    of_property_read_u32(pdev->dev.of_node, "debounce-ms", &dev->debounce_ms);

    /* 1. 从设备树 interrupts 属性获取映射后的 Linux 中断号 */
    dev->irq = platform_get_irq(pdev, 0);
    if (dev->irq < 0)
        return dev->irq;

    /* 2. 初始化消抖定时器与下半部工作队列 */
    timer_setup(&dev->debounce_timer, key_debounce_timer_cb, 0);
    INIT_WORK(&dev->key_work, key_work_handler);

    /* 3. 申请硬件中断 (注册至 /proc/interrupts) */
    ret = devm_request_irq(&pdev->dev, dev->irq, key_irq_top_half,
                           IRQF_TRIGGER_RISING, "lekong_irq_key", dev);
    if (ret) {
        dev_err(&pdev->dev, "Failed to request IRQ %d: %d\n", dev->irq, ret);
        return ret;
    }

    /* 4. 创建字符设备节点 /dev/irq_key */
    ret = alloc_chrdev_region(&dev->dev_num, 0, 1, DEVICE_NAME);
    if (ret < 0)
        return ret;

    cdev_init(&dev->cdev, &irq_key_fops);
    dev->cdev.owner = THIS_MODULE;
    ret = cdev_add(&dev->cdev, dev->dev_num, 1);
    if (ret < 0)
        goto err_chrdev;

#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 4, 0)
    dev->dev_class = class_create(CLASS_NAME);
#else
    dev->dev_class = class_create(THIS_MODULE, CLASS_NAME);
#endif
    if (IS_ERR(dev->dev_class)) {
        ret = PTR_ERR(dev->dev_class);
        goto err_cdev;
    }

    dev->dev_device = device_create(dev->dev_class, NULL, dev->dev_num, NULL, DEVICE_NAME);
    if (IS_ERR(dev->dev_device)) {
        ret = PTR_ERR(dev->dev_device);
        goto err_class;
    }

    platform_set_drvdata(pdev, dev);
    g_key = dev;

    dev_info(&pdev->dev, "Probed! Linux IRQ=%d, debounce=%ums, node=/dev/%s\n",
             dev->irq, dev->debounce_ms, DEVICE_NAME);
    return 0;

err_class:
    class_destroy(dev->dev_class);
err_cdev:
    cdev_del(&dev->cdev);
err_chrdev:
    unregister_chrdev_region(dev->dev_num, 1);
    return ret;
}

static int irq_key_remove(struct platform_device *pdev)
{
    struct irq_key_dev *dev = platform_get_drvdata(pdev);

    /* 卸载前必须按顺序先停定时器，再等待工作队列退出 */
    del_timer_sync(&dev->debounce_timer);
    cancel_work_sync(&dev->key_work);

    device_destroy(dev->dev_class, dev->dev_num);
    class_destroy(dev->dev_class);
    cdev_del(&dev->cdev);
    unregister_chrdev_region(dev->dev_num, 1);
    g_key = NULL;

    dev_info(&pdev->dev, "Removed cleanly\n");
    return 0;
}

static const struct of_device_id irq_key_of_match[] = {
    { .compatible = "lekong,irq-key-btn" },
    { /* sentinel */ }
};
MODULE_DEVICE_TABLE(of, irq_key_of_match);

static struct platform_driver irq_key_driver = {
    .probe  = irq_key_probe,
    .remove = irq_key_remove,
    .driver = {
        .name           = "irq_key_driver",
        .of_match_table = irq_key_of_match,
    },
};

module_platform_driver(irq_key_driver);
