#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/of.h>
#include <linux/io.h>
#include <linux/leds.h>
#include <linux/spinlock.h>

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Lekong");
MODULE_DESCRIPTION("Project 09: Platform Bus & Linux Standard LED Subsystem Driver");
MODULE_VERSION("1.0");

#define LED_REG_BRIGHTNESS  0x00

struct platform_led_priv {
    void __iomem *base;
    struct led_classdev cdev;
    spinlock_t lock;
};

/*
 * LED 亮度设置回调 (可能被 heartbeat 等触发器在软中断中调用，必须不可休眠)
 */
static void platform_led_brightness_set(struct led_classdev *led_cdev,
                                        enum led_brightness brightness)
{
    struct platform_led_priv *priv = container_of(led_cdev, struct platform_led_priv, cdev);
    unsigned long flags;

    spin_lock_irqsave(&priv->lock, flags);
    writel((u32)brightness, priv->base + LED_REG_BRIGHTNESS);
    spin_unlock_irqrestore(&priv->lock, flags);
}

/*
 * LED 亮度回读回调
 */
static enum led_brightness platform_led_brightness_get(struct led_classdev *led_cdev)
{
    struct platform_led_priv *priv = container_of(led_cdev, struct platform_led_priv, cdev);
    return (enum led_brightness)readl(priv->base + LED_REG_BRIGHTNESS);
}

static int platform_led_probe(struct platform_device *pdev)
{
    struct platform_led_priv *priv;
    struct device_node *np = pdev->dev.of_node;
    const char *label = "lekong:green:status";
    const char *trigger = NULL;
    u32 max_brightness = 255;
    int ret;

    /* 1. 全程使用 devm_* 托管 API，驱动卸载时由内核自动释放内存/映射/LED节点 */
    priv = devm_kzalloc(&pdev->dev, sizeof(*priv), GFP_KERNEL);
    if (!priv)
        return -ENOMEM;

    spin_lock_init(&priv->lock);

    /* 2. 自动从设备树 reg 解析并完成 ioremap 映射 */
    priv->base = devm_platform_ioremap_resource(pdev, 0);
    if (IS_ERR(priv->base))
        return PTR_ERR(priv->base);

    writel(0, priv->base + LED_REG_BRIGHTNESS);

    /* 3. 解析设备树属性 (名称、默认触发器、最大亮度) */
    of_property_read_string(np, "label", &label);
    of_property_read_string(np, "linux,default-trigger", &trigger);
    of_property_read_u32(np, "max-brightness", &max_brightness);

    /* 4. 填充内核标准 LED 子系统结构体 led_classdev */
    priv->cdev.name = label;
    priv->cdev.default_trigger = trigger;
    priv->cdev.max_brightness = max_brightness;
    priv->cdev.brightness_set = platform_led_brightness_set;
    priv->cdev.brightness_get = platform_led_brightness_get;

    /* 5. 注册至内核 LED 子系统 -> 自动生成 /sys/class/leds/<label>/ */
    ret = devm_led_classdev_register(&pdev->dev, &priv->cdev);
    if (ret) {
        dev_err(&pdev->dev, "Failed to register led_classdev: %d\n", ret);
        return ret;
    }

    platform_set_drvdata(pdev, priv);
    dev_info(&pdev->dev, "Registered /sys/class/leds/%s (max=%u, trigger=%s)\n",
             priv->cdev.name, priv->cdev.max_brightness,
             trigger ? trigger : "none");
    return 0;
}

static int platform_led_remove(struct platform_device *pdev)
{
    struct platform_led_priv *priv = platform_get_drvdata(pdev);

    writel(0, priv->base + LED_REG_BRIGHTNESS);
    dev_info(&pdev->dev, "Platform LED %s removed cleanly\n", priv->cdev.name);
    return 0;
}

static const struct of_device_id platform_led_of_match[] = {
    { .compatible = "lekong,platform-led" },
    { /* sentinel */ }
};
MODULE_DEVICE_TABLE(of, platform_led_of_match);

static struct platform_driver platform_led_driver = {
    .probe  = platform_led_probe,
    .remove = platform_led_remove,
    .driver = {
        .name           = "platform_led_driver",
        .of_match_table = platform_led_of_match,
    },
};

module_platform_driver(platform_led_driver);
