#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/fs.h>
#include <linux/cdev.h>
#include <linux/device.h>
#include <linux/uaccess.h>
#include <linux/wait.h>
#include <linux/poll.h>
#include <linux/mutex.h>
#include <linux/sched/signal.h>
#include <linux/version.h>

#include "io_notify_driver.h"

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Lekong");
MODULE_DESCRIPTION("Project 08: Blocking/Non-blocking I/O, Epoll & Fasync Signal Driver");
MODULE_VERSION("1.0");

struct io_notify_dev {
    dev_t dev_num;
    struct cdev cdev;
    struct class *dev_class;
    struct device *dev_device;

    struct mutex lock;                  /* 保护共享缓冲区 */
    char buf[IO_BUF_SIZE];              /* 数据缓冲区 */
    size_t data_len;                    /* 当前有效数据长度 */

    wait_queue_head_t read_wq;          /* 读等待队列 (供阻塞读和 epoll 使用) */
    struct fasync_struct *fasync_queue; /* 异步通知队列 (供 SIGIO 信号使用) */
};

static struct io_notify_dev g_dev;

static int io_notify_fasync(int fd, struct file *file, int on)
{
    struct io_notify_dev *dev = file->private_data;
    return fasync_helper(fd, file, on, &dev->fasync_queue);
}

static int io_notify_open(struct inode *inode, struct file *file)
{
    file->private_data = &g_dev;
    return 0;
}

static int io_notify_release(struct inode *inode, struct file *file)
{
    /* 关闭文件时必须从异步通知队列中注销，防止向已关闭的 fd 发信号 */
    io_notify_fasync(-1, file, 0);
    file->private_data = NULL;
    return 0;
}

static bool io_notify_has_data(struct io_notify_dev *dev)
{
    bool ready;

    mutex_lock(&dev->lock);
    ready = (dev->data_len > 0);
    mutex_unlock(&dev->lock);
    return ready;
}

/*
 * 支持阻塞与非阻塞 (O_NONBLOCK) 的流式读取接口
 */
static ssize_t io_notify_read(struct file *file, char __user *user_buf,
                              size_t count, loff_t *ppos)
{
    struct io_notify_dev *dev = file->private_data;
    size_t copy_len;
    int ret;

    if (count == 0)
        return 0;

    if (mutex_lock_interruptible(&dev->lock))
        return -ERESTARTSYS;

    while (dev->data_len == 0) {
        mutex_unlock(&dev->lock);

        /* 非阻塞模式：无数据时立刻返回 -EAGAIN，绝不挂起进程 */
        if (file->f_flags & O_NONBLOCK)
            return -EAGAIN;

        /* 阻塞模式：挂起当前进程，直到有数据写入或收到中断信号 */
        ret = wait_event_interruptible(dev->read_wq, io_notify_has_data(dev));
        if (ret)
            return -ERESTARTSYS;

        if (mutex_lock_interruptible(&dev->lock))
            return -ERESTARTSYS;
    }

    copy_len = min(count, dev->data_len);
    if (copy_to_user(user_buf, dev->buf, copy_len)) {
        mutex_unlock(&dev->lock);
        return -EFAULT;
    }

    /* 流式消费：将剩余未读字节前移 */
    if (dev->data_len > copy_len) {
        memmove(dev->buf, dev->buf + copy_len, dev->data_len - copy_len);
    }
    dev->data_len -= copy_len;
    mutex_unlock(&dev->lock);

    return (ssize_t)copy_len;
}

/*
 * 写入数据并同时触发：1) 等待队列唤醒 (阻塞读 & epoll)  2) SIGIO 异步通知
 */
static ssize_t io_notify_write(struct file *file, const char __user *user_buf,
                               size_t count, loff_t *ppos)
{
    struct io_notify_dev *dev = file->private_data;
    size_t free_space, copy_len;

    if (count == 0)
        return 0;

    if (mutex_lock_interruptible(&dev->lock))
        return -ERESTARTSYS;

    free_space = IO_BUF_SIZE - dev->data_len;
    if (free_space == 0) {
        mutex_unlock(&dev->lock);
        return -ENOSPC;
    }

    copy_len = min(count, free_space);
    if (copy_from_user(dev->buf + dev->data_len, user_buf, copy_len)) {
        mutex_unlock(&dev->lock);
        return -EFAULT;
    }

    dev->data_len += copy_len;
    mutex_unlock(&dev->lock);

    /* 1. 唤醒所有在 read_wq 上等待的阻塞读进程和 epoll 监听者 */
    wake_up_interruptible(&dev->read_wq);

    /* 2. 向所有注册了 FASYNC 的用户态进程主动发送 SIGIO 可读信号 */
    kill_fasync(&dev->fasync_queue, SIGIO, POLL_IN);

    return (ssize_t)copy_len;
}

/*
 * 多路复用接口：供用户态 select / poll / epoll 监听设备就绪事件
 */
static __poll_t io_notify_poll(struct file *file, poll_table *wait)
{
    struct io_notify_dev *dev = file->private_data;
    __poll_t mask = 0;

    /* 将等待队列挂载到内核 poll_table 上（本函数本身不阻塞） */
    poll_wait(file, &dev->read_wq, wait);

    mutex_lock(&dev->lock);
    if (dev->data_len > 0)
        mask |= EPOLLIN | EPOLLRDNORM;  /* 可读就绪 */
    if (dev->data_len < IO_BUF_SIZE)
        mask |= EPOLLOUT | EPOLLWRNORM; /* 可写就绪 */
    mutex_unlock(&dev->lock);

    return mask;
}

static const struct file_operations io_notify_fops = {
    .owner   = THIS_MODULE,
    .open    = io_notify_open,
    .release = io_notify_release,
    .read    = io_notify_read,
    .write   = io_notify_write,
    .poll    = io_notify_poll,
    .fasync  = io_notify_fasync,
};

static int __init io_notify_init(void)
{
    int ret;

    memset(&g_dev, 0, sizeof(g_dev));
    mutex_init(&g_dev.lock);
    init_waitqueue_head(&g_dev.read_wq);

    ret = alloc_chrdev_region(&g_dev.dev_num, 0, 1, DEVICE_NAME);
    if (ret < 0)
        return ret;

    cdev_init(&g_dev.cdev, &io_notify_fops);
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

    pr_info("io_notify: Driver initialized at /dev/%s\n", DEVICE_NAME);
    return 0;

err_class:
    class_destroy(g_dev.dev_class);
err_cdev:
    cdev_del(&g_dev.cdev);
err_chrdev:
    unregister_chrdev_region(g_dev.dev_num, 1);
    return ret;
}

static void __exit io_notify_exit(void)
{
    device_destroy(g_dev.dev_class, g_dev.dev_num);
    class_destroy(g_dev.dev_class);
    cdev_del(&g_dev.cdev);
    unregister_chrdev_region(g_dev.dev_num, 1);
    mutex_destroy(&g_dev.lock);

    pr_info("io_notify: Driver unloaded\n");
}

module_init(io_notify_init);
module_exit(io_notify_exit);
