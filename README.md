# LinuxDriver — 17 阶段 Linux 驱动开发实战合集

本仓库包含从基础字符设备到块设备、网卡与 BSP 集成的 **17 个完整 Linux 驱动实战项目**，全部采用 Out-of-Tree 编译隔离，并配套 QEMU ARM (`vexpress-a9`) 仿真环境与 C++ 用户态测试套件。

---

## 开发与仿真环境版本

| 组件 | 版本 / 型号 |
| :--- | :--- |
| **宿主机系统** | Debian GNU/Linux 13 (trixie) on WSL2 (`x86_64`) |
| **宿主机 WSL2 内核** | `6.6.87.2-microsoft-standard-WSL2+` |
| **QEMU 目标板与内核** | ARMv7-A `vexpress-a9` / Linux `6.6.87.2+` |
| **QEMU 模拟器** | QEMU `10.0.13` (`qemu-system-arm`) |
| **根文件系统** | BusyBox `1.39.0` (静态编译 `initramfs`) |
| **本机工具链** | GCC / G++ `14.2.0` (Debian 14.2.0-19) |
| **ARM 交叉工具链** | `arm-linux-gnueabihf-gcc` / `g++` `14.2.0` |
| **构建与代码索引** | CMake `3.31.6` / clangd `19.1.7` |

---

## 启动 QEMU ARM 仿真环境

```bash
/home/Lekong/LinuxDriver/qemu/run.sh
```
> **退出 QEMU**：先按 `Ctrl + A`，松开后再按 `X`。

---

## 各项目运行命令速查

### 01. 现代字符设备框架（本机 WSL2）
```bash
sudo insmod 01_chrdev_framework/driver/build/chrdev_driver.ko
./01_chrdev_framework/user/build/chrdev_test
sudo rmmod chrdev_driver
```

### 02. 物理地址重映射 `ioremap` 与寄存器控制（QEMU）
```bash
insmod /ioremap_driver.ko
/vgpio_test_arm
rmmod ioremap_driver
```

### 03. 设备树定制与 OF 属性解析（QEMU，需加载 `vexpress-v2p-ca9-custom.dtb`）
```bash
insmod /dt_of_driver.ko
cat /dev/dt_vgpio
/dt_vgpio_test_arm
rmmod dt_of_driver
```

### 04. Pinctrl 与 GPIOD 通用开关驱动（QEMU，需加载 `vexpress-v2p-ca9-pinctrl.dtb`）
```bash
insmod /vgpio_ctrl.ko
insmod /gpiod_switch.ko
cat /dev/gpiod_switch
/gpiod_switch_test_arm
rmmod gpiod_switch vgpio_ctrl
```

### 05. 多线程高并发内核同步与锁保护（QEMU / 本机 WSL2）
```bash
# QEMU
insmod /sync_driver.ko
/sync_test_arm
rmmod sync_driver
```

### 06. 动态与高精度内核定时器及 IOCTL 控制（QEMU / 本机 WSL2）
```bash
insmod /timer_driver.ko
/ktimer_test_arm
cat /dev/ktimer_dev
rmmod timer_driver
```

### 07. 硬件中断、定时器消抖与工作队列下半部（QEMU，需加载 `vexpress-v2p-ca9-irq.dtb`）
```bash
insmod /irq_key_driver.ko
/irq_key_test_arm
grep lekong_irq_key /proc/interrupts
rmmod irq_key_driver
```

### 08. 阻塞 / 非阻塞 I/O、`epoll` 多路复用与 `SIGIO` 异步通知（QEMU / 本机 WSL2）
```bash
insmod /io_notify_driver.ko
/io_notify_test_arm
rmmod io_notify_driver
```

### 09. Platform 总线与内核标准 LED 子系统（QEMU，默认加载 `vexpress-v2p-ca9-led.dtb`）
```bash
insmod /platform_led_driver.ko
ls /sys/class/leds/lekong:green:status/
/platform_led_test_arm
rmmod platform_led_driver
```

### 10. `misc` 杂项设备快速封装（QEMU / 本机 WSL2）
```bash
insmod /misc_beeper_driver.ko
ls -l /dev/misc_beeper
/misc_beeper_test_arm
rmmod misc_beeper_driver
```

### 11. Input 子系统标准输入设备（QEMU / 本机 WSL2）
```bash
insmod /vkey_input_driver.ko
/vkey_input_test_arm
rmmod vkey_input_driver
```

### 12. I2C 总线传感器与 `regmap` 寄存器抽象（QEMU）
```bash
insmod /vi2c_bus.ko
insmod /i2c_regmap_sensor.ko
cat /dev/i2c_sensor
/i2c_sensor_test_arm
rmmod i2c_regmap_sensor vi2c_bus
```

### 13. SPI 总线与 IIO 工业级传感器子系统（QEMU）
```bash
insmod /vspi_bus.ko
insmod /spi_iio_imu.ko
/spi_iio_test_arm
rmmod spi_iio_imu vspi_bus
```

### 14. 多点电容触摸屏（I2C + 线程化中断 + Input MT Type-B）（QEMU）
```bash
insmod /mt_touch_driver.ko
/mt_touch_test_arm
rmmod mt_touch_driver
```

### 15. `blk-mq` 多队列 RAM 虚拟块设备（QEMU）
```bash
insmod /vramdisk_driver.ko
/vramdisk_test_arm
rmmod vramdisk_driver
```

### 16. 虚拟以太网卡（`net_device`）与 NAPI 收发包（QEMU）
```bash
insmod /vnet_napi_driver.ko
/vnet_test_arm
rmmod vnet_napi_driver
```

### 17. 板级外设子系统使能与 BSP 系统集成诊断（QEMU）
```bash
/bsp_diag_arm
```
