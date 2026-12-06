#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/of.h>
#include <linux/io.h>
#include <linux/gpio/driver.h>
#include <linux/spinlock.h>

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Lekong");
MODULE_DESCRIPTION("Project 04: Virtual GPIO Controller Provider (gpio_chip)");
MODULE_VERSION("1.0");

/*
 * 虚拟 GPIO 控制器寄存器偏移定义 (基于设备树 reg = <0x7e001000 0x1000> 映射的基地址)
 * 每个寄存器的 Bit 0 ~ Bit 7 分别对应控制器的 0 ~ 7 号引脚
 */
#define VGPIO_REG_DIR   0x00    /* 方向寄存器: 1=输出模式, 0=输入模式 */
#define VGPIO_REG_OUT   0x04    /* 输出电平寄存器: 1=物理高电平, 0=物理低电平 */

/*
 * 控制器私有数据结构（每个匹配成功的平台设备都会分配一份）
 */
struct vgpio_ctrl_priv {
    void __iomem *base;     /* 经 ioremap 映射后的寄存器内核虚拟基地址 */
    struct gpio_chip gc;    /* 向内核 gpiolib 子系统注册的 GPIO 控制器核心描述符 */
    spinlock_t lock;        /* 保护寄存器“读-改-写”操作的自旋锁（支持中断上下文安全） */
};

/*
 * 查询指定引脚当前的输入/输出方向
 * @gc:     gpio_chip 控制器指针
 * @offset: 控制器内部的局部引脚编号 (0 ~ ngpio-1)
 * 返回值:  GPIO_LINE_DIRECTION_OUT (0) 表示输出, GPIO_LINE_DIRECTION_IN (1) 表示输入
 */
static int vgpio_ctrl_get_direction(struct gpio_chip *gc, unsigned int offset)
{
    /* 从 gpio_chip 中取回注册时绑定的私有结构体 priv */
    struct vgpio_ctrl_priv *priv = gpiochip_get_data(gc);
    u32 dir = readl(priv->base + VGPIO_REG_DIR);

    /* 硬件寄存器里 1 表示输出，0 表示输入；按内核约定转换为标准宏返回 */
    return (dir & BIT(offset)) ? GPIO_LINE_DIRECTION_OUT : GPIO_LINE_DIRECTION_IN;
}

/*
 * 将指定引脚配置为“输入”方向
 */
static int vgpio_ctrl_direction_input(struct gpio_chip *gc, unsigned int offset)
{
    struct vgpio_ctrl_priv *priv = gpiochip_get_data(gc);
    unsigned long flags;
    u32 dir;

    /* 关中断并加自旋锁，防止多核并发或中断抢占打断“读-改-写”过程 */
    spin_lock_irqsave(&priv->lock, flags);
    dir = readl(priv->base + VGPIO_REG_DIR);
    dir &= ~BIT(offset); /* 对应位清 0 -> 输入模式 */
    writel(dir, priv->base + VGPIO_REG_DIR);
    spin_unlock_irqrestore(&priv->lock, flags);

    return 0;
}

/*
 * 将指定引脚配置为“输出”方向，并设置初始输出电平
 * @value: 物理电平值 (1=高电平, 0=低电平；注意：若设备树配置了 ACTIVE_LOW，gpiolib 上层已自动反转好再传进来)
 */
static int vgpio_ctrl_direction_output(struct gpio_chip *gc, unsigned int offset, int value)
{
    struct vgpio_ctrl_priv *priv = gpiochip_get_data(gc);
    unsigned long flags;
    u32 dir, out;

    spin_lock_irqsave(&priv->lock, flags);

    /* 先写输出电平寄存器，再切为输出方向，避免引脚切换瞬间输出毛刺电平 */
    out = readl(priv->base + VGPIO_REG_OUT);
    if (value)
        out |= BIT(offset);
    else
        out &= ~BIT(offset);
    writel(out, priv->base + VGPIO_REG_OUT);

    dir = readl(priv->base + VGPIO_REG_DIR);
    dir |= BIT(offset); /* 对应位置 1 -> 输出模式 */
    writel(dir, priv->base + VGPIO_REG_DIR);

    spin_unlock_irqrestore(&priv->lock, flags);

    pr_info("vgpio_ctrl: pin %u set direction=OUT, physical_level=%d (OUT_REG=0x%02X)\n",
            offset, value ? 1 : 0, out);
    return 0;
}

/*
 * 读取指定引脚当前的物理电平状态 (返回 1 或 0)
 */
static int vgpio_ctrl_get(struct gpio_chip *gc, unsigned int offset)
{
    struct vgpio_ctrl_priv *priv = gpiochip_get_data(gc);
    u32 out = readl(priv->base + VGPIO_REG_OUT);

    return (out & BIT(offset)) ? 1 : 0;
}

/*
 * 设置指定引脚的输出物理电平
 * 上层消费驱动调用 gpiod_set_value() 时，经过 gpiolib 极性转换后最终回调本函数
 */
static void vgpio_ctrl_set(struct gpio_chip *gc, unsigned int offset, int value)
{
    struct vgpio_ctrl_priv *priv = gpiochip_get_data(gc);
    unsigned long flags;
    u32 out;

    spin_lock_irqsave(&priv->lock, flags);
    out = readl(priv->base + VGPIO_REG_OUT);
    if (value)
        out |= BIT(offset);
    else
        out &= ~BIT(offset);
    writel(out, priv->base + VGPIO_REG_OUT);
    spin_unlock_irqrestore(&priv->lock, flags);

    pr_info("vgpio_ctrl: pin %u physical_level -> %d (OUT_REG=0x%02X)\n",
            offset, value ? 1 : 0, out);
}

/*
 * 平台设备匹配成功后的初始化入口 (Probe)
 * 当设备树里存在 compatible = "lekong,vgpio-ctrl" 的节点时由内核自动调用
 */
static int vgpio_ctrl_probe(struct platform_device *pdev)
{
    struct vgpio_ctrl_priv *priv;
    u32 ngpios = 8;
    int ret;

    /* 1. 使用 devm_ 托管内存分配，设备卸载或 probe 失败时内核自动 kfree */
    priv = devm_kzalloc(&pdev->dev, sizeof(*priv), GFP_KERNEL);
    if (!priv)
        return -ENOMEM;

    spin_lock_init(&priv->lock);

    /*
     * 2. 自动从设备树 reg = <0x7e001000 0x1000> 解析物理地址，
     *    并自动完成 request_mem_region + ioremap，卸载时自动 iounmap
     */
    priv->base = devm_platform_ioremap_resource(pdev, 0);
    if (IS_ERR(priv->base))
        return PTR_ERR(priv->base);

    /* 3. 初始化硬件寄存器：所有引脚默认设成输入、输出电平清零 */
    writel(0x00, priv->base + VGPIO_REG_DIR);
    writel(0x00, priv->base + VGPIO_REG_OUT);

    /* 4. 从设备树读取 ngpios 属性（未配置则默认 8 路） */
    of_property_read_u32(pdev->dev.of_node, "ngpios", &ngpios);

    /* 5. 填充标准 gpio_chip 结构体，对接 Linux gpiolib 核心子系统 */
    priv->gc.label = dev_name(&pdev->dev);
    priv->gc.parent = &pdev->dev;
    priv->gc.owner = THIS_MODULE;
    priv->gc.base = -1;                 /* 设为 -1，交由 gpiolib 动态分配全局起始引脚号 */
    priv->gc.ngpio = ngpios;            /* 本控制器管理的引脚总数 */
    priv->gc.get_direction = vgpio_ctrl_get_direction;
    priv->gc.direction_input = vgpio_ctrl_direction_input;
    priv->gc.direction_output = vgpio_ctrl_direction_output;
    priv->gc.get = vgpio_ctrl_get;
    priv->gc.set = vgpio_ctrl_set;

    /* 6. 向内核注册 GPIO 控制器，把 priv 绑定为私有数据供回调函数通过 gpiochip_get_data() 获取 */
    ret = devm_gpiochip_add_data(&pdev->dev, &priv->gc, priv);
    if (ret) {
        dev_err(&pdev->dev, "Failed to register gpio_chip: %d\n", ret);
        return ret;
    }

    dev_info(&pdev->dev, "Registered virtual gpio_chip (%u pins, base=%d)\n",
             priv->gc.ngpio, priv->gc.base);
    return 0;
}

/* 设备树匹配表：与 DTS 中的 compatible = "lekong,vgpio-ctrl" 精确对应 */
static const struct of_device_id vgpio_ctrl_of_match[] = {
    { .compatible = "lekong,vgpio-ctrl" },
    { /* sentinel */ }
};
MODULE_DEVICE_TABLE(of, vgpio_ctrl_of_match);

/* 平台驱动结构体（因全部资源均使用 devm_* 托管，无需手动编写 remove 清理函数） */
static struct platform_driver vgpio_ctrl_driver = {
    .probe  = vgpio_ctrl_probe,
    .driver = {
        .name           = "vgpio_ctrl",
        .of_match_table = vgpio_ctrl_of_match,
    },
};

/* 自动展开为 module_init / module_exit，向平台总线注册与注销本驱动 */
module_platform_driver(vgpio_ctrl_driver);
