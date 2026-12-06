# 09. Platform 平台总线分离模型与内核标准 LED 子系统

本项目对应学习路线第九阶段：**采用 `platform` 总线-设备-驱动分离架构自动匹配设备树节点，全程使用 `devm_*` 资源托管 API，并将硬件接入 Linux 标准 LED 子系统，使上层可直接通过 `/sys/class/leds/` 与内置触发器（如 `heartbeat`）统一管理。**

---

## 一、为什么不自己写 `cdev` 生成 `/dev/xxx`，而是接入标准子系统？

在前面几个项目里，我们手动写了 `alloc_chrdev_region`、`cdev_add`、`file_operations` 来生成 `/dev/xxx`。但在真实工业界，如果每个厂商的 LED、网卡、声卡都自己发明一套 `/dev/my_led` 和私有的 `ioctl` 命令，上层应用根本没法通用。

接入内核标准 **LED 子系统（`led_classdev`）** 后：
* **驱动代码极简**：只需实现 `brightness_set` 和 `brightness_get` 两个回调，调用 `devm_led_classdev_register()`，内核自动在 `/sys/class/leds/lekong:green:status/` 下生成标准的 `brightness`、`max_brightness`、`trigger` 接口；
* **免费白嫖内核内置触发器**：只需在设备树写一句 `linux,default-trigger = "heartbeat";`，不用自己写任何定时器代码，LED 就会自动按系统负载节奏像心跳一样闪烁！

---

## 二、编译与运行（QEMU ARM 环境）

```bash
# 1. 编译设备树 (dts/build/vexpress-v2p-ca9-led.dtb)
make -C 09_platform_led_subsys/dts

# 2. 交叉编译驱动 (driver/build/platform_led_driver.ko)
make -C 09_platform_led_subsys/driver ARCH=arm CROSS_COMPILE=arm-linux-gnueabihf- KDIR=/home/Lekong/LinuxDriver/qemu/linux

# 3. 交叉编译测试程序
arm-linux-gnueabihf-g++ -std=c++17 -Wall -Wextra -O2 -static \
    09_platform_led_subsys/user/main.cpp \
    -o 09_platform_led_subsys/user/build/platform_led_test_arm
```

启动 QEMU 验证：
```bash
/home/Lekong/LinuxDriver/qemu/run.sh
```
在 QEMU 终端里运行：
```bash
insmod /platform_led_driver.ko
ls -l /sys/class/leds/lekong:green:status/
/platform_led_test_arm
rmmod platform_led_driver
```
