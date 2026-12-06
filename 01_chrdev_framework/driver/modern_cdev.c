#include <linux/init.h>
#include <linux/module.h>
#include <linux/fs.h>
#include <linux/cdev.h>
#include <linux/device.h>
#include <linux/slab.h>
#include <linux/uaccess.h>
#include <linux/mutex.h>
#include <linux/version.h>
#include <linux/atomic.h>

#include "modern_cdev.h"

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Lekong");
MODULE_DESCRIPTION("Modern Linux Character Device Framework with Ring Buffer & Context Isolation");
MODULE_VERSION("1.0.0");

/*
 * 设备全局控制块
 */
struct modern_cdev_global {
    dev_t dev_num;                  /* 动态分配的主/次设备号 */
    struct cdev cdev;               /* 字符设备结构体 */
    struct class *dev_class;        /* 设备类指针 (用于 sysfs / udev 自动创建 /dev) */
    struct device *dev_device;      /* 设备指针 */
    atomic_t session_counter;       /* 自增会话计数器 */
    atomic_t active_sessions;       /* 当前活跃会话计数 */
};

/*
 * 单个客户端会话上下文结构体 (每个进程通过 open() 独立拥有一个实例)
 * 挂载于 struct file 的 private_data 指针，实现上下文隔离
 */
struct modern_cdev_session {
    char *ring_buffer;              /* 该会话独占的环形缓冲区 */
    size_t capacity;                /* 缓冲区容量 */
    size_t head;                    /* 写入位置索引 (写指针) */
    size_t tail;                    /* 读取位置索引 (读指针) */
    size_t size;                    /* 当前已存入有效数据长度 */
    struct mutex lock;              /* 互斥锁，保证多线程对同一会话并发读写的原子性 */
    u32 session_id;                 /* 唯一会话标识符 */
    pid_t opener_pid;               /* 打开设备的用户进程 PID */
    u64 bytes_read;                 /* 累计读字节数 */
    u64 bytes_written;              /* 累计写字节数 */
};

/* 全局单例设备数据 */
static struct modern_cdev_global g_dev;

/*
 * modern_cdev_open - 驱动打开接口
 * 每次用户态进程 open() 时调用，为该文件描述符分配独立的会话上下文与环形缓冲区
 */
static int modern_cdev_open(struct inode *inode, struct file *file)
{
    struct modern_cdev_session *session;

    /* 1. 分配会话上下文内存 */
    // 在内核态划分一片内存，分配完后会清零
    session = kzalloc(sizeof(*session), GFP_KERNEL);
    if (!session) {
        pr_err("modern_cdev: Failed to allocate memory for session context\n");
        return -ENOMEM;
    }

    /* 2. 为该会话分配环形缓冲区 */
    session->ring_buffer = kzalloc(DEFAULT_BUFFER_SIZE, GFP_KERNEL);
    if (!session->ring_buffer) {
        pr_err("modern_cdev: Failed to allocate memory for session ring buffer\n");
        kfree(session);
        return -ENOMEM;
    }

    /* 3. 初始化会话成员 */
    session->capacity = DEFAULT_BUFFER_SIZE;
    session->head = 0;
    session->tail = 0;
    session->size = 0;
    session->bytes_read = 0;
    session->bytes_written = 0;
    session->opener_pid = current->pid;
    session->session_id = (u32)atomic_inc_return(&g_dev.session_counter);
    mutex_init(&session->lock);

    /* 4. 将独立会话上下文绑定到 file 结构体的 private_data，实现进程隔离 */
    file->private_data = session;
    atomic_inc(&g_dev.active_sessions);

    pr_info("modern_cdev: Session #%u created for PID %d (Active sessions: %d)\n",
            session->session_id, session->opener_pid, atomic_read(&g_dev.active_sessions));

    return 0;
}

/*
 * modern_cdev_release - 驱动关闭/释放接口
 * 当用户态进程 close() 关闭该文件描述符时调用，回收该会话占用的所有资源
 */
static int modern_cdev_release(struct inode *inode, struct file *file)
{
    struct modern_cdev_session *session = file->private_data;

    if (!session) {
        return 0;
    }

    atomic_dec(&g_dev.active_sessions);
    pr_info("modern_cdev: Session #%u closed by PID %d (Active sessions: %d)\n",
            session->session_id, session->opener_pid, atomic_read(&g_dev.active_sessions));

    /* 释放互斥锁并回收资源 */
    mutex_destroy(&session->lock);
    kfree(session->ring_buffer);
    kfree(session);
    file->private_data = NULL;

    return 0;
}

/*
 * modern_cdev_read - 驱动读取接口
 * 从该会话的环形缓冲区读取数据，安全拷贝至用户空间
 */
static ssize_t modern_cdev_read(struct file *file, char __user *user_buf,
                                size_t count, loff_t *ppos)
{
    struct modern_cdev_session *session = file->private_data;
    size_t to_read, first_chunk, second_chunk;
    size_t uncopied = 0;

    if (!session || !user_buf || count == 0) {
        return 0;
    }

    /* 获取会话互斥锁（支持信号中断） */
    if (mutex_lock_interruptible(&session->lock)) {
        return -ERESTARTSYS;
    }

    /* 环形缓冲区为空 */
    if (session->size == 0) {
        mutex_unlock(&session->lock);
        return 0; /* 暂无数据，返回 EOF 或由应用层非阻塞处理 */
    }

    /* 确定本次实际可读取字节数 */
    to_read = min(count, session->size);

    /*
     * 环形缓冲区回绕读取处理:
     * 如果从 tail 到缓冲区末尾的字节数不足以满足 to_read，则需要分段读取
     */
    first_chunk = min(to_read, session->capacity - session->tail);
    second_chunk = to_read - first_chunk;

    /* 拷贝第一段数据至用户态 */
    uncopied = copy_to_user(user_buf, &session->ring_buffer[session->tail], first_chunk);
    if (uncopied != 0) {
        pr_err("modern_cdev: copy_to_user failed for first chunk\n");
        mutex_unlock(&session->lock);
        return -EFAULT;
    }

    /* 若跨越缓冲区边界，拷贝回绕到头部的第二段数据 */
    if (second_chunk > 0) {
        uncopied = copy_to_user(user_buf + first_chunk, &session->ring_buffer[0], second_chunk);
        if (uncopied != 0) {
            pr_err("modern_cdev: copy_to_user failed for second chunk\n");
            mutex_unlock(&session->lock);
            return -EFAULT;
        }
    }

    /* 更新读指针与剩余字节数 */
    session->tail = (session->tail + to_read) % session->capacity;
    session->size -= to_read;
    session->bytes_read += to_read;

    mutex_unlock(&session->lock);
    return (ssize_t)to_read;
}

/*
 * modern_cdev_write - 驱动写入接口
 * 从用户空间安全拷贝数据写入该会话的环形缓冲区
 */
static ssize_t modern_cdev_write(struct file *file, const char __user *user_buf,
                                 size_t count, loff_t *ppos)
{
    struct modern_cdev_session *session = file->private_data;
    size_t available_space, to_write, first_chunk, second_chunk;
    size_t uncopied = 0;

    if (!session || !user_buf || count == 0) {
        return 0;
    }

    if (mutex_lock_interruptible(&session->lock)) {
        return -ERESTARTSYS;
    }

    /* 计算剩余可写容量 */
    available_space = session->capacity - session->size;
    if (available_space == 0) {
        mutex_unlock(&session->lock);
        return -ENOSPC; /* 缓冲区已满 */
    }

    /* 确定本次实际可写入字节数 */
    to_write = min(count, available_space);

    /*
     * 环形缓冲区回绕写入处理:
     * 如果从 head 到末尾的空间不足，分两段写入
     */
    first_chunk = min(to_write, session->capacity - session->head);
    second_chunk = to_write - first_chunk;

    /* 拷贝第一段数据至内核环形缓冲区 */
    uncopied = copy_from_user(&session->ring_buffer[session->head], user_buf, first_chunk);
    if (uncopied != 0) {
        pr_err("modern_cdev: copy_from_user failed for first chunk\n");
        mutex_unlock(&session->lock);
        return -EFAULT;
    }

    /* 若跨越边界，写入回绕到头部的第二段 */
    if (second_chunk > 0) {
        uncopied = copy_from_user(&session->ring_buffer[0], user_buf + first_chunk, second_chunk);
        if (uncopied != 0) {
            pr_err("modern_cdev: copy_from_user failed for second chunk\n");
            mutex_unlock(&session->lock);
            return -EFAULT;
        }
    }

    /* 更新写指针与当前数据量 */
    session->head = (session->head + to_write) % session->capacity;
    session->size += to_write;
    session->bytes_written += to_write;

    mutex_unlock(&session->lock);
    return (ssize_t)to_write;
}

/*
 * modern_cdev_ioctl - 设备控制接口
 * 支持状态重置及会话运行状态指标查询
 */
static long modern_cdev_ioctl(struct file *file, unsigned int cmd, unsigned long arg)
{
    struct modern_cdev_session *session = file->private_data;
    struct modern_cdev_info info;

    if (!session) {
        return -EINVAL;
    }

    switch (cmd) {
    case MODERN_CDEV_IOC_RESET:
        if (mutex_lock_interruptible(&session->lock)) {
            return -ERESTARTSYS;
        }
        session->head = 0;
        session->tail = 0;
        session->size = 0;
        mutex_unlock(&session->lock);
        pr_info("modern_cdev: Session #%u ring buffer reset\n", session->session_id);
        return 0;

    case MODERN_CDEV_IOC_GET_INFO:
        if (mutex_lock_interruptible(&session->lock)) {
            return -ERESTARTSYS;
        }
        info.session_id = session->session_id;
        info.buffer_capacity = (u32)session->capacity;
        info.buffer_used = (u32)session->size;
        info.bytes_read = session->bytes_read;
        info.bytes_written = session->bytes_written;
        mutex_unlock(&session->lock);

        if (copy_to_user((void __user *)arg, &info, sizeof(info))) {
            return -EFAULT;
        }
        return 0;

    default:
        pr_warn("modern_cdev: Unknown ioctl command 0x%X\n", cmd);
        return -ENOTTY;
    }
}

/*
 * 文件操作集结构体映射
 */
static const struct file_operations modern_cdev_fops = {
    .owner          = THIS_MODULE,
    .open           = modern_cdev_open,
    .release        = modern_cdev_release,
    .read           = modern_cdev_read,
    .write          = modern_cdev_write,
    .unlocked_ioctl = modern_cdev_ioctl,
};

/*
 * modern_cdev_init - 驱动加载入口函数
 * 采用现代字符设备动态分配机制，结合 goto 统一错误回滚处理
 */
static int __init modern_cdev_init(void)
{
    int ret = 0;

    pr_info("modern_cdev: Initializing modern character device module\n");
    atomic_set(&g_dev.session_counter, 0);
    atomic_set(&g_dev.active_sessions, 0);

    /* 步骤 1: 动态申请字符设备主次设备号 */
    ret = alloc_chrdev_region(&g_dev.dev_num, 0, 1, DEVICE_NAME);
    if (ret < 0) {
        pr_err("modern_cdev: Failed to alloc_chrdev_region, error: %d\n", ret);
        goto err_alloc_chrdev;
    }

    /* 步骤 2: 初始化并添加 cdev 核心字符设备对象 */
    cdev_init(&g_dev.cdev, &modern_cdev_fops);
    g_dev.cdev.owner = THIS_MODULE;
    ret = cdev_add(&g_dev.cdev, g_dev.dev_num, 1);
    if (ret < 0) {
        pr_err("modern_cdev: Failed to cdev_add, error: %d\n", ret);
        goto err_cdev_add;
    }

    /* 步骤 3: 创建设备类 class (兼容 Linux 6.4+ 内核接口变更) */
#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 4, 0)
    g_dev.dev_class = class_create(CLASS_NAME);
#else
    g_dev.dev_class = class_create(THIS_MODULE, CLASS_NAME);
#endif
    if (IS_ERR(g_dev.dev_class)) {
        ret = PTR_ERR(g_dev.dev_class);
        pr_err("modern_cdev: Failed to class_create, error: %d\n", ret);
        goto err_class_create;
    }

    /* 步骤 4: 自动在 /dev 下创建设备节点 /dev/modern_cdev */
    g_dev.dev_device = device_create(g_dev.dev_class, NULL, g_dev.dev_num, NULL, DEVICE_NAME);
    if (IS_ERR(g_dev.dev_device)) {
        ret = PTR_ERR(g_dev.dev_device);
        pr_err("modern_cdev: Failed to device_create, error: %d\n", ret);
        goto err_device_create;
    }

    pr_info("modern_cdev: Successfully registered /dev/%s with Major: %d, Minor: %d\n",
            DEVICE_NAME, MAJOR(g_dev.dev_num), MINOR(g_dev.dev_num));
    return 0;

/* 统一反向资源清理回滚链 */
err_device_create:
    class_destroy(g_dev.dev_class);
err_class_create:
    cdev_del(&g_dev.cdev);
err_cdev_add:
    unregister_chrdev_region(g_dev.dev_num, 1);
err_alloc_chrdev:
    return ret;
}

/*
 * modern_cdev_exit - 驱动卸载清理函数
 */
static void __exit modern_cdev_exit(void)
{
    pr_info("modern_cdev: Exiting modern character device module\n");

    /* 逆序销毁内核资源 */
    device_destroy(g_dev.dev_class, g_dev.dev_num);
    class_destroy(g_dev.dev_class);
    cdev_del(&g_dev.cdev);
    unregister_chrdev_region(g_dev.dev_num, 1);

    pr_info("modern_cdev: Module unloaded successfully\n");
}

module_init(modern_cdev_init);
module_exit(modern_cdev_exit);
