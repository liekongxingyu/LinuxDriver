#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/fs.h>
#include <linux/cdev.h>
#include <linux/device.h>
#include <linux/uaccess.h>
#include <linux/mutex.h>
#include <linux/spinlock.h>
#include <linux/atomic.h>
#include <linux/slab.h>
#include <linux/version.h>

#include "sync_driver.h"

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Lekong");
MODULE_DESCRIPTION("Project 05: Kernel Synchronization & Concurrency Stress Test Driver");
MODULE_VERSION("1.0");

/*
 * 驱动核心设备管理上下文
 */
struct sync_dev {
    dev_t dev_num;                  /* 字符设备号 */
    struct cdev cdev;               /* 字符设备对象 */
    struct class *dev_class;        /* 设备类 */
    struct device *dev_device;      /* /dev/sync_dev 设备节点 */

    /* 1. 原子变量 (Atomic Variables) */
    atomic_t active_users;          /* 当前活跃打开进程数 (无锁并发安全) */
    atomic_t is_exclusive_locked;   /* 独占锁标志: 0=未占用, 1=已被独占锁定 */
    atomic_t atomic_counter;        /* 高频并发无锁累加器 (测试原子自增/自加性能) */
    bool exclusive_mode_enabled;    /* 是否全局启用了独占模式开关 */

    /* 2. 自旋锁 (Spinlock) - 极简短临界区，关中断防抢占，绝对禁止休眠 */
    spinlock_t stat_lock;           /* 保护硬件/驱动统计状态的自旋锁 */
    struct sync_device_stats stats; /* 运行统计结构体 */

    /* 3. 互斥锁 (Mutex) - 可休眠锁，保护较耗时的共享缓冲区读写 (包含 copy_to/from_user) */
    struct mutex buf_lock;          /* 保护全局共享数据缓冲区的互斥锁 */
    char buffer[SYNC_BUF_SIZE];     /* 共享数据缓冲区 */
    size_t buffer_len;              /* 缓冲区内当前有效字节数 */
};

static struct sync_dev g_dev;

/*
 * 设备打开接口
 */
static int sync_dev_open(struct inode *inode, struct file *file)
{
    unsigned long flags;

    /*
     * 场景一：利用 atomic_cmpxchg 实现硬件/设备级的独占打开保护
     * 若启用了独占模式，同一时间只允许一个进程成功打开，其余并发打开均返回 -EBUSY
     */
    if (g_dev.exclusive_mode_enabled) {
        if (atomic_cmpxchg(&g_dev.is_exclusive_locked, 0, 1) != 0) {
            pr_warn("sync_dev: Exclusive access denied for PID %d\n", current->pid);
            return -EBUSY;
        }
    }

    /* 原生原子自增，无需任何锁即可保证活跃用户计数的绝对精确 */
    atomic_inc(&g_dev.active_users);

    /*
     * 场景二：自旋锁保护轻量级统计项
     * 采用 spin_lock_irqsave 保存中断标志并关中断，防止中断上下文中重入死锁
     */
    spin_lock_irqsave(&g_dev.stat_lock, flags);
    g_dev.stats.total_opens++;
    spin_unlock_irqrestore(&g_dev.stat_lock, flags);

    file->private_data = &g_dev;
    return 0;
}

/*
 * 设备关闭接口
 */
static int sync_dev_release(struct inode *inode, struct file *file)
{
    unsigned long flags;

    /* 当持有者关闭设备，或者所有活跃用户均退出时，释放独占锁 */
    atomic_set(&g_dev.is_exclusive_locked, 0);
    atomic_dec(&g_dev.active_users);

    spin_lock_irqsave(&g_dev.stat_lock, flags);
    g_dev.stats.total_closes++;
    spin_unlock_irqrestore(&g_dev.stat_lock, flags);

    file->private_data = NULL;
    return 0;
}

/*
 * 缓冲区读取接口 (互斥锁保护)
 */
static ssize_t sync_dev_read(struct file *file, char __user *user_buf,
                             size_t count, loff_t *ppos)
{
    struct sync_dev *dev = file->private_data;
    size_t copy_len;
    unsigned long flags;
    int ret;

    /*
     * 核心设计原则：为什么这里必须用 mutex 互斥锁，而绝不能用 spinlock 自旋锁？
     * 因为下面的 copy_to_user 在向用户空间写数据时可能会触发页缺失异常 (Page Fault)
     * 进而导致当前内核线程进入休眠 (Sleep)。如果在自旋锁临界区内休眠，系统将直接崩溃 (Scheduling while atomic)!
     */
    ret = mutex_lock_interruptible(&dev->buf_lock);
    if (ret)
        return -ERESTARTSYS;

    if (*ppos >= dev->buffer_len) {
        mutex_unlock(&dev->buf_lock);
        return 0;
    }

    copy_len = min(count, dev->buffer_len - (size_t)*ppos);
    if (copy_to_user(user_buf, dev->buffer + *ppos, copy_len)) {
        mutex_unlock(&dev->buf_lock);
        return -EFAULT;
    }

    *ppos += copy_len;
    mutex_unlock(&dev->buf_lock);

    /* 读取完成后，使用轻量自旋锁更新统计量 */
    spin_lock_irqsave(&dev->stat_lock, flags);
    dev->stats.total_reads++;
    spin_unlock_irqrestore(&dev->stat_lock, flags);

    return (ssize_t)copy_len;
}

/*
 * 缓冲区写入接口 (互斥锁保护)
 */
static ssize_t sync_dev_write(struct file *file, const char __user *user_buf,
                              size_t count, loff_t *ppos)
{
    struct sync_dev *dev = file->private_data;
    size_t copy_len;
    unsigned long flags;
    int ret;

    ret = mutex_lock_interruptible(&dev->buf_lock);
    if (ret)
        return -ERESTARTSYS;

    copy_len = min_t(size_t, count, SYNC_BUF_SIZE);
    if (copy_from_user(dev->buffer, user_buf, copy_len)) {
        mutex_unlock(&dev->buf_lock);
        return -EFAULT;
    }

    dev->buffer_len = copy_len;
    *ppos = copy_len;
    mutex_unlock(&dev->buf_lock);

    spin_lock_irqsave(&dev->stat_lock, flags);
    dev->stats.total_writes++;
    spin_unlock_irqrestore(&dev->stat_lock, flags);

    return (ssize_t)copy_len;
}

/*
 * IOCTL 控制与并发压测接口
 */
static long sync_dev_ioctl(struct file *file, unsigned int cmd, unsigned long arg)
{
    struct sync_dev *dev = file->private_data;
    struct sync_device_stats current_stats;
    unsigned long flags;
    __s32 add_val;
    __u64 spin_val;
    __u32 excl_flag;

    switch (cmd) {
    case SYNC_IOC_GET_STATS:
        /* 快照提取统计信息 */
        spin_lock_irqsave(&dev->stat_lock, flags);
        current_stats = dev->stats;
        spin_unlock_irqrestore(&dev->stat_lock, flags);

        /* 注入原子值与互斥锁保护的缓冲区长度 */
        current_stats.active_users = atomic_read(&dev->active_users);
        current_stats.atomic_counter = atomic_read(&dev->atomic_counter);
        current_stats.exclusive_mode = dev->exclusive_mode_enabled ? 1 : 0;

        mutex_lock(&dev->buf_lock);
        current_stats.buffer_data_len = (u32)dev->buffer_len;
        mutex_unlock(&dev->buf_lock);

        if (copy_to_user((void __user *)arg, &current_stats, sizeof(current_stats)))
            return -EFAULT;
        return 0;

    case SYNC_IOC_RESET_STATS:
        spin_lock_irqsave(&dev->stat_lock, flags);
        memset(&dev->stats, 0, sizeof(dev->stats));
        spin_unlock_irqrestore(&dev->stat_lock, flags);

        atomic_set(&dev->atomic_counter, 0);
        atomic_set(&dev->is_exclusive_locked, 0);
        dev->exclusive_mode_enabled = false;

        mutex_lock(&dev->buf_lock);
        dev->buffer_len = 0;
        mutex_unlock(&dev->buf_lock);
        return 0;

    case SYNC_IOC_SET_EXCLUSIVE:
        if (copy_from_user(&excl_flag, (void __user *)arg, sizeof(excl_flag)))
            return -EFAULT;

        dev->exclusive_mode_enabled = (excl_flag != 0);
        if (dev->exclusive_mode_enabled) {
            /* 当前配置独占模式的持有者立即占有独占锁 */
            atomic_set(&dev->is_exclusive_locked, 1);
        } else {
            atomic_set(&dev->is_exclusive_locked, 0);
        }

        pr_info("sync_dev: Exclusive mode set to %u\n", dev->exclusive_mode_enabled);
        return 0;

    case SYNC_IOC_ATOMIC_ADD:
        /*
         * 场景三：极致轻量的纯硬件总线级原子累加 (无锁并发)
         * CPU 使用 LOCK 前缀或 ldrex/strex 汇编指令保证原子性
         */
        if (copy_from_user(&add_val, (void __user *)arg, sizeof(add_val)))
            return -EFAULT;

        atomic_add(add_val, &dev->atomic_counter);
        return 0;

    case SYNC_IOC_SPIN_ADD:
        /*
         * 场景四：自旋锁保护的高频短临界区压测
         */
        if (copy_from_user(&spin_val, (void __user *)arg, sizeof(spin_val)))
            return -EFAULT;

        spin_lock_irqsave(&dev->stat_lock, flags);
        dev->stats.spinlock_updates += spin_val;
        spin_unlock_irqrestore(&dev->stat_lock, flags);
        return 0;

    default:
        return -ENOTTY;
    }
}

static const struct file_operations sync_dev_fops = {
    .owner          = THIS_MODULE,
    .open           = sync_dev_open,
    .release        = sync_dev_release,
    .read           = sync_dev_read,
    .write          = sync_dev_write,
    .unlocked_ioctl = sync_dev_ioctl,
};

static int __init sync_dev_init(void)
{
    int ret;

    memset(&g_dev, 0, sizeof(g_dev));

    /* 1. 初始化内核同步原语 */
    atomic_set(&g_dev.active_users, 0);
    atomic_set(&g_dev.is_exclusive_locked, 0);
    atomic_set(&g_dev.atomic_counter, 0);
    g_dev.exclusive_mode_enabled = false;

    spin_lock_init(&g_dev.stat_lock);
    mutex_init(&g_dev.buf_lock);

    /* 2. 动态分配字符设备号 */
    ret = alloc_chrdev_region(&g_dev.dev_num, 0, 1, DEVICE_NAME);
    if (ret < 0) {
        pr_err("sync_dev: alloc_chrdev_region failed: %d\n", ret);
        return ret;
    }

    /* 3. 注册字符设备与文件操作集 */
    cdev_init(&g_dev.cdev, &sync_dev_fops);
    g_dev.cdev.owner = THIS_MODULE;
    ret = cdev_add(&g_dev.cdev, g_dev.dev_num, 1);
    if (ret < 0) {
        pr_err("sync_dev: cdev_add failed: %d\n", ret);
        goto err_chrdev;
    }

    /* 4. 创建设备类与 /dev/sync_dev 节点 */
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

    pr_info("sync_dev: Module loaded successfully. Device: /dev/%s\n", DEVICE_NAME);
    return 0;

err_class:
    class_destroy(g_dev.dev_class);
err_cdev:
    cdev_del(&g_dev.cdev);
err_chrdev:
    unregister_chrdev_region(g_dev.dev_num, 1);
    return ret;
}

static void __exit sync_dev_exit(void)
{
    device_destroy(g_dev.dev_class, g_dev.dev_num);
    class_destroy(g_dev.dev_class);
    cdev_del(&g_dev.cdev);
    unregister_chrdev_region(g_dev.dev_num, 1);
    mutex_destroy(&g_dev.buf_lock);

    pr_info("sync_dev: Module unloaded successfully\n");
}

module_init(sync_dev_init);
module_exit(sync_dev_exit);
