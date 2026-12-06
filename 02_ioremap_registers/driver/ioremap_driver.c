#include <linux/init.h>
#include <linux/module.h>
#include <linux/fs.h>
#include <linux/cdev.h>
#include <linux/device.h>
#include <linux/io.h>
#include <linux/ioport.h>
#include <linux/slab.h>
#include <linux/uaccess.h>
#include <linux/mutex.h>
#include <linux/version.h>
#include <linux/gfp.h>
#include <linux/mm.h>

#include "ioremap_driver.h"

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Lekong");
MODULE_DESCRIPTION("Physical Address ioremap & Register-Level Peripheral Controller");
MODULE_VERSION("1.0.0");

/*
 * 模块参数：支持指定物理基地址（默认 0 为本地虚拟硬件仿真模式，兼容 WSL2）
 * 若在真实嵌入式板卡或 QEMU 下，可传参: insmod ioremap_driver.ko phys_addr=0x10000000
 */
static unsigned long phys_addr = 0;
module_param(phys_addr, ulong, 0644);
MODULE_PARM_DESC(phys_addr, "Physical base address of target peripheral (0 = allocate simulated MMIO)");
    
/*
 * 驱动核心全局控制块
 */
struct vgpio_dev {
    dev_t dev_num;                  /* 设备号 */
    struct cdev cdev;               /* 字符设备对象 */
    struct class *dev_class;        /* 设备类 */
    struct device *dev_device;      /* 设备节点 */
    void __iomem *reg_base;         /* 物理地址经 ioremap 映射后的内核虚拟基地址 */
    unsigned long actual_phys_addr; /* 映射的实际物理基地址 */
    bool is_simulated;              /* 是否为仿真分配内存 */
    struct page *sim_page;          /* 仿真模式下分配的物理页 */
    struct mutex lock;              /* 保护寄存器访问的互斥锁 */
};

static struct vgpio_dev g_dev;

/*
 * 硬件外设寄存器软复位与默认状态初始化
 */
static void vgpio_hardware_reset(void)
{
    /* 1. 复位控制寄存器: 使能外设 (BIT(0))，默认普通模式 (GENMASK(3,1) 为 0) */
    writel(CTRL_ENABLE_BIT, g_dev.reg_base + REG_CTRL_OFFSET);

    /* 2. 默认所有 32 个引脚为输出方向 (0xFFFFFFFF) */
    writel(0xFFFFFFFF, g_dev.reg_base + REG_DIR_OFFSET);

    /* 3. 默认所有引脚电平归零 */
    writel(0x00000000, g_dev.reg_base + REG_DATA_OFFSET);

    /* 4. 状态寄存器置为 READY (BIT(0)) */
    writel(STAT_READY_BIT, g_dev.reg_base + REG_STAT_OFFSET);

    pr_info("vgpio_reg: Hardware reset completed. Default CTRL: 0x%08X, STAT: 0x%08X\n",
            readl(g_dev.reg_base + REG_CTRL_OFFSET),
            readl(g_dev.reg_base + REG_STAT_OFFSET));
}

/*
 * 外设硬件原子置位与清零逻辑（模拟 STM32/ARM 外设硬件的 BSRR / BRR 机制）
 */
static void vgpio_write_register(u32 offset, u32 val)
{
    u32 current_data;

    switch (offset) {
    case REG_SET_OFFSET:
        /* 写 1 到 SET 寄存器，硬件自动将 DATA 寄存器对应位置 1 */
        current_data = readl(g_dev.reg_base + REG_DATA_OFFSET);
        writel(current_data | val, g_dev.reg_base + REG_DATA_OFFSET);
        break;

    case REG_CLR_OFFSET:
        /* 写 1 到 CLR 寄存器，硬件自动将 DATA 寄存器对应位清 0 */
        current_data = readl(g_dev.reg_base + REG_DATA_OFFSET);
        writel(current_data & ~val, g_dev.reg_base + REG_DATA_OFFSET);
        break;

    case REG_CTRL_OFFSET:
        /* 若触发软件复位 (BIT(7))，执行复位后自清零 */
        if (val & CTRL_RESET_BIT) {
            vgpio_hardware_reset();
            return;
        }
        writel(val, g_dev.reg_base + offset);
        break;

    default:
        writel(val, g_dev.reg_base + offset);
        break;
    }
}

/*
 * 文件操作集: open / release
 */
static int vgpio_open(struct inode *inode, struct file *file)
{
    /* 记录设备上下文 */
    file->private_data = &g_dev;
    return 0;
}

static int vgpio_release(struct inode *inode, struct file *file)
{
    file->private_data = NULL;
    return 0;
}

/*
 * vgpio_read - 读取引脚当前状态 (返回 32 位整数字符串或二进制值)
 */
static ssize_t vgpio_read(struct file *file, char __user *user_buf,
                          size_t count, loff_t *ppos)
{
    char kbuf[32];
    u32 data_val;
    size_t len;

    if (*ppos > 0)
        return 0;

    mutex_lock(&g_dev.lock);
    data_val = readl(g_dev.reg_base + REG_DATA_OFFSET);
    mutex_unlock(&g_dev.lock);

    len = snprintf(kbuf, sizeof(kbuf), "0x%08X\n", data_val);
    if (len > count)
        len = count;

    if (copy_to_user(user_buf, kbuf, len))
        return -EFAULT;

    *ppos += len;
    return (ssize_t)len;
}

/*
 * vgpio_write - 支持通过写入字符串快速控制 (例如 "1" / "0" 快速拉高/拉低 Pin 0)
 */
static ssize_t vgpio_write(struct file *file, const char __user *user_buf,
                           size_t count, loff_t *ppos)
{
    char kbuf[16];
    size_t copy_len = min(count, sizeof(kbuf) - 1);

    if (copy_from_user(kbuf, user_buf, copy_len))
        return -EFAULT;

    kbuf[copy_len] = '\0';

    mutex_lock(&g_dev.lock);
    if (kbuf[0] == '1') {
        /* 拉高 Pin 0: 向 SET 寄存器写 BIT(0) */
        vgpio_write_register(REG_SET_OFFSET, BIT(0));
        pr_info("vgpio_reg: Pin 0 set to HIGH via write\n");
    } else if (kbuf[0] == '0') {
        /* 拉低 Pin 0: 向 CLR 寄存器写 BIT(0) */
        vgpio_write_register(REG_CLR_OFFSET, BIT(0));
        pr_info("vgpio_reg: Pin 0 set to LOW via write\n");
    }
    mutex_unlock(&g_dev.lock);

    return (ssize_t)count;
}

/*
 * vgpio_ioctl - 核心寄存器级别控制接口
 */
static long vgpio_ioctl(struct file *file, unsigned int cmd, unsigned long arg)
{
    struct vgpio_reg_op reg_op;
    struct vgpio_pin_op pin_op;
    u32 mode;
    u32 reg_val;

    switch (cmd) {
    case VGPIO_IOC_READ_REG:
        if (copy_from_user(&reg_op, (void __user *)arg, sizeof(reg_op)))
            return -EFAULT;
        if (reg_op.offset >= REG_TOTAL_SIZE || (reg_op.offset % 4 != 0))
            return -EINVAL;

        mutex_lock(&g_dev.lock);
        reg_op.value = readl(g_dev.reg_base + reg_op.offset);
        mutex_unlock(&g_dev.lock);

        if (copy_to_user((void __user *)arg, &reg_op, sizeof(reg_op)))
            return -EFAULT;
        return 0;

    case VGPIO_IOC_WRITE_REG:
        if (copy_from_user(&reg_op, (void __user *)arg, sizeof(reg_op)))
            return -EFAULT;
        if (reg_op.offset >= REG_TOTAL_SIZE || (reg_op.offset % 4 != 0))
            return -EINVAL;

        mutex_lock(&g_dev.lock);
        vgpio_write_register(reg_op.offset, reg_op.value);
        mutex_unlock(&g_dev.lock);
        return 0;

    case VGPIO_IOC_SET_PIN:
        if (copy_from_user(&pin_op, (void __user *)arg, sizeof(pin_op)))
            return -EFAULT;
        if (pin_op.pin >= 32)
            return -EINVAL;

        mutex_lock(&g_dev.lock);
        if (pin_op.val) {
            /* 使用 BIT(nr) 宏配合原子 SET 寄存器精准拉高 */
            vgpio_write_register(REG_SET_OFFSET, BIT(pin_op.pin));
        } else {
            /* 使用 BIT(nr) 宏配合原子 CLR 寄存器精准拉低 */
            vgpio_write_register(REG_CLR_OFFSET, BIT(pin_op.pin));
        }
        mutex_unlock(&g_dev.lock);
        return 0;

    case VGPIO_IOC_GET_PIN:
        if (copy_from_user(&pin_op, (void __user *)arg, sizeof(pin_op)))
            return -EFAULT;
        if (pin_op.pin >= 32)
            return -EINVAL;

        mutex_lock(&g_dev.lock);
        reg_val = readl(g_dev.reg_base + REG_DATA_OFFSET);
        mutex_unlock(&g_dev.lock);

        /* 提取单个位电平状态 */
        pin_op.val = (reg_val & BIT(pin_op.pin)) ? 1 : 0;

        if (copy_to_user((void __user *)arg, &pin_op, sizeof(pin_op)))
            return -EFAULT;
        return 0;

    case VGPIO_IOC_SET_MODE:
        if (copy_from_user(&mode, (void __user *)arg, sizeof(mode)))
            return -EFAULT;
        if (mode > 7) /* 3位模式值最大为 0b111 = 7 */
            return -EINVAL;

        mutex_lock(&g_dev.lock);
        /*
         * 经典读-改-写 (Read-Modify-Write) 范式：
         * 借助 GENMASK(3, 1) 精准屏蔽旧字段，填入新工作模式
         */
        reg_val = readl(g_dev.reg_base + REG_CTRL_OFFSET);
        reg_val &= ~CTRL_MODE_MASK;                                /* 清除位 1~3 */
        reg_val |= (mode << CTRL_MODE_SHIFT) & CTRL_MODE_MASK;    /* 填入新模式 */
        writel(reg_val, g_dev.reg_base + REG_CTRL_OFFSET);
        mutex_unlock(&g_dev.lock);

        pr_info("vgpio_reg: Mode set to %u (REG_CTRL: 0x%08X)\n", mode, reg_val);
        return 0;

    case VGPIO_IOC_RESET:
        mutex_lock(&g_dev.lock);
        vgpio_hardware_reset();
        mutex_unlock(&g_dev.lock);
        return 0;

    default:
        return -ENOTTY;
    }
}

static const struct file_operations vgpio_fops = {
    .owner          = THIS_MODULE,
    .open           = vgpio_open,
    .release        = vgpio_release,
    .read           = vgpio_read,
    .write          = vgpio_write,
    .unlocked_ioctl = vgpio_ioctl,
};

/*
 * 驱动入口函数
 */
static int __init vgpio_init(void)
{
    int ret = 0;

    pr_info("vgpio_reg: Initializing ioremap & register controller module\n");
    mutex_init(&g_dev.lock);

    /*
     * 1. 物理地址与 MMIO 映射逻辑
     */
    if (phys_addr != 0) {
        /*
         * 真实硬件 / QEMU 物理设备模式:
         * 申请物理内存资源并调用 ioremap 进行重映射
         */
        if (!request_mem_region(phys_addr, REG_TOTAL_SIZE, DEVICE_NAME)) {
            pr_err("vgpio_reg: Failed to request_mem_region at 0x%lx\n", phys_addr);
            ret = -EBUSY;
            goto err_mem_region;
        }

        g_dev.reg_base = ioremap(phys_addr, REG_TOTAL_SIZE);
        if (!g_dev.reg_base) {
            pr_err("vgpio_reg: Failed to ioremap physical address 0x%lx\n", phys_addr);
            ret = -ENOMEM;
            goto err_ioremap;
        }

        g_dev.actual_phys_addr = phys_addr;
        g_dev.is_simulated = false;
        pr_info("vgpio_reg: Real MMIO mapped. Phys: 0x%lx -> Virt: %px\n",
                g_dev.actual_phys_addr, g_dev.reg_base);
    } else {
        /*
         * 本地虚拟硬件仿真模式 (适用于 WSL2 与 PC x86 环境):
         * 分配连续物理页作为硬件控制器的模拟寄存器区
         */
        g_dev.sim_page = alloc_pages(GFP_KERNEL | __GFP_ZERO, 0);
        if (!g_dev.sim_page) {
            pr_err("vgpio_reg: Failed to allocate physical page for simulated MMIO\n");
            ret = -ENOMEM;
            goto err_sim_page;
        }

        g_dev.reg_base = (void __iomem *)page_address(g_dev.sim_page);
        g_dev.actual_phys_addr = virt_to_phys(page_address(g_dev.sim_page));
        g_dev.is_simulated = true;
        pr_info("vgpio_reg: Virtual MMIO created. Phys: 0x%lx -> Virt: %px\n",
                g_dev.actual_phys_addr, g_dev.reg_base);
    }

    /* 初始化寄存器默认硬件状态 */
    vgpio_hardware_reset();

    /*
     * 2. 现代字符设备自动注册与节点创建
     */
    ret = alloc_chrdev_region(&g_dev.dev_num, 0, 1, DEVICE_NAME);
    if (ret < 0) {
        pr_err("vgpio_reg: Failed to alloc_chrdev_region\n");
        goto err_alloc_chrdev;
    }

    cdev_init(&g_dev.cdev, &vgpio_fops);
    g_dev.cdev.owner = THIS_MODULE;
    ret = cdev_add(&g_dev.cdev, g_dev.dev_num, 1);
    if (ret < 0) {
        pr_err("vgpio_reg: Failed to cdev_add\n");
        goto err_cdev_add;
    }

#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 4, 0)
    g_dev.dev_class = class_create(CLASS_NAME);
#else
    g_dev.dev_class = class_create(THIS_MODULE, CLASS_NAME);
#endif
    if (IS_ERR(g_dev.dev_class)) {
        ret = PTR_ERR(g_dev.dev_class);
        goto err_class_create;
    }

    g_dev.dev_device = device_create(g_dev.dev_class, NULL, g_dev.dev_num, NULL, DEVICE_NAME);
    if (IS_ERR(g_dev.dev_device)) {
        ret = PTR_ERR(g_dev.dev_device);
        goto err_device_create;
    }

    pr_info("vgpio_reg: Driver loaded successfully. Node: /dev/%s (Major: %d, Minor: %d)\n",
            DEVICE_NAME, MAJOR(g_dev.dev_num), MINOR(g_dev.dev_num));
    return 0;

err_device_create:
    class_destroy(g_dev.dev_class);
err_class_create:
    cdev_del(&g_dev.cdev);
err_cdev_add:
    unregister_chrdev_region(g_dev.dev_num, 1);
err_alloc_chrdev:
    if (g_dev.is_simulated) {
        __free_pages(g_dev.sim_page, 0);
    } else {
        iounmap(g_dev.reg_base);
err_ioremap:
        release_mem_region(phys_addr, REG_TOTAL_SIZE);
    }
err_sim_page:
err_mem_region:
    return ret;
}

/*
 * 驱动卸载清理函数
 */
static void __exit vgpio_exit(void)
{
    pr_info("vgpio_reg: Unloading module\n");

    /* 1. 注销字符设备节点与类 */
    device_destroy(g_dev.dev_class, g_dev.dev_num);
    class_destroy(g_dev.dev_class);
    cdev_del(&g_dev.cdev);
    unregister_chrdev_region(g_dev.dev_num, 1);

    /* 2. 释放 MMIO 映射 */
    if (g_dev.is_simulated) {
        __free_pages(g_dev.sim_page, 0);
    } else {
        iounmap(g_dev.reg_base);
        release_mem_region(g_dev.actual_phys_addr, REG_TOTAL_SIZE);
    }

    pr_info("vgpio_reg: Module unloaded successfully\n");
}

module_init(vgpio_init);
module_exit(vgpio_exit);
