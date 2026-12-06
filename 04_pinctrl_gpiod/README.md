# 04. 基于 Pinctrl 与 GPIOD 子系统的通用 GPIO 开关驱动

本项目对应学习路线第四阶段：**不再由业务驱动亲自去算寄存器偏移、记引脚物理电平是高有效还是低有效，而是由芯片引脚控制器（`pinctrl` + `gpio_chip`）与上层开关驱动（`gpiod`）彻底解耦分工。**

---

## 一、这个项目到底干了啥？有什么用？（人话版）

在项目 02/03 里，想点亮一个 LED，驱动里还要自己 `ioremap` 映射寄存器、手算 `BIT(n)`，甚至要记住“高电平亮还是低电平亮”。而在真实工业项目里，这样做会遇到三个大麻烦：

1. **同一根芯片引脚有很多“兼职”**：芯片上的某根物理引脚，可能既能当普通 GPIO，又能当串口（UART）或 I2C；还要配置内部上拉电阻、驱动电流大小、休眠时断电省电。如果每个外设驱动都自己去改这些配置，必然互相打架。
2. **不同外设的有效电平极性不同**：
   * 比如 **LED 是高电平点亮**（物理引脚输出 3.3V = `1` 才亮）；
   * 但 **蜂鸣器往往是低电平鸣响**（物理引脚拉低到 0V = `0` 才响，输出 3.3V 反而静音）。
   如果把 `1/0` 写死在业务代码里，硬件一旦改版换了电路接法，整个驱动代码都得跟着改。
3. **全局整数引脚号易冲突**：老式写法 `gpio_request(525, ...)` 需要自己算全局编号，极易写错；现代 Linux 强制推广 **描述符接口（`gpiod`）**，直接按名字（`"led"`、`"beep"`）领取引脚，且卸载驱动时自动释放。

### 本项目实现的三大核心作用
* **职责彻底拆分（Provider 与 Consumer 分离）**：
  * **底层控制器（[vgpio_ctrl.c](file:///home/Lekong/LinuxDriver/04_pinctrl_gpiod/driver/vgpio_ctrl.c)）** 只管“怎么读写这颗芯片的寄存器”，向内核注册标准的 `gpio_chip`。
  * **上层开关驱动（[gpiod_switch.c](file:///home/Lekong/LinuxDriver/04_pinctrl_gpiod/driver/gpiod_switch.c)）** 代码里**一行寄存器地址都没有**，只管按逻辑喊“开灯 / 关灯 / 响铃 / 静音”。
* **极性透明反转**：设备树写好 `GPIO_ACTIVE_HIGH`（LED）和 `GPIO_ACTIVE_LOW`（蜂鸣器）后，驱动和用户态一律用**逻辑 `1` 表示开启、逻辑 `0` 表示关闭**，内核自动帮你把蜂鸣器的逻辑 `1` 翻译成物理低电平 `0`。
* **引脚电气状态一键切换**：通过 `pinctrl` 子系统管理 `"default"`（工作态）和 `"sleep"`（低功耗休眠态）两种引脚配置。

---

## 二、整体架构与运行流程

### 1. 系统分层调用链

```mermaid
flowchart TD
    U["用户态程序 / Shell 命令<br>(gpiod_switch_test_arm / cat / echo)"] -->|open / read / write / ioctl| D["字符设备节点 /dev/gpiod_switch<br>(gpiod_switch.c)"]
    D -->|pinctrl_select_state| P["Pinctrl 子系统<br>(切换 default / sleep 引脚电气属性)"]
    D -->|gpiod_set_value 逻辑值 1 或 0| G["Linux gpiolib 核心层<br>(根据设备树极性自动转换 0/1)"]
    G -->|调用 gpio_chip->set 物理电平| C["GPIO 控制器驱动<br>(vgpio_ctrl.c - gpio_chip)"]
    C -->|writel / readl| HW["硬件寄存器空间 0x7e001000<br>(VGPIO_REG_DIR / VGPIO_REG_OUT)"]
```

---

### 2. 完整工作流程拆解

#### 阶段一：设备加载与自动匹配（Probe 流程）
1. **开机读取设备树（[vexpress-v2p-ca9-pinctrl.dts](file:///home/Lekong/LinuxDriver/04_pinctrl_gpiod/dts/vexpress-v2p-ca9-pinctrl.dts)）**：
   * 内核把 `0x7e001000` 保留内存、`gpio-controller@7e001000`、`pinctrl` 状态组和 `gpiod-switch` 节点全部解析进内核设备树。
2. **加载控制器（`insmod /vgpio_ctrl.ko`）**：
   * 匹配 `compatible = "lekong,vgpio-ctrl"`，进入 `vgpio_ctrl_probe()`；
   * 通过 `devm_platform_ioremap_resource()` 自动把 `0x7e001000` 映射成虚拟地址；
   * 调用 `devm_gpiochip_add_data()` 向内核注册一个 8 路引脚的 `gpio_chip`（分配全局基号如 `base=525`）。
3. **加载开关驱动（`insmod /gpiod_switch.ko`）**：
   * 匹配 `compatible = "lekong,gpiod-switch"`，进入 `gpiod_switch_probe()`；
   * **接管引脚电气状态**：`devm_pinctrl_get()` 获取控制器，查找并选中 `"default"` 状态；
   * **领取引脚描述符**：`devm_gpiod_get(&pdev->dev, "led", GPIOD_OUT_LOW)` 和 `"beep"`，内核根据设备树把 0 号、1 号引脚设为输出并初始化为**逻辑关闭（`0`）**；
     * 此时底层硬件会立刻出现：**Pin 0（LED，高有效）物理电平 = `0`；Pin 1（蜂鸣器，低有效）物理电平 = `1`**；
   * **暴露用户接口**：创建 `/dev/gpiod_switch` 设备节点。

#### 阶段二：开关控制与极性反转（Runtime 流程）
当用户态程序通过 `ioctl(GPIOD_SW_IOC_SET)` 下发指令时，实际发生的数据流如下：

| 用户操作 | 驱动调用的 API | 设备树极性配置 | 底层控制器实际写入的物理电平 | 硬件效果 |
| :--- | :--- | :--- | :--- | :--- |
| 打开 LED | `gpiod_set_value(led, 1)` | `GPIO_ACTIVE_HIGH` | Pin 0 写 **`1`**（高电平） | LED 亮 |
| 打开蜂鸣器 | `gpiod_set_value(beep, 1)` | `GPIO_ACTIVE_LOW` | Pin 1 写 **`0`**（低电平） | 蜂鸣器响 |
| 关闭 LED | `gpiod_set_value(led, 0)` | `GPIO_ACTIVE_HIGH` | Pin 0 写 **`0`**（低电平） | LED 灭 |
| 关闭蜂鸣器 | `gpiod_set_value(beep, 0)` | `GPIO_ACTIVE_LOW` | Pin 1 写 **`1`**（高电平） | 蜂鸣器停 |

#### 阶段三：Pinctrl 低功耗状态切换流程
* 当应用层下发 `GPIOD_SW_IOC_SLEEP`（`1`）时，驱动调用 `pinctrl_select_state(sw->pctl, sw->state_sleep)`，将引脚从 `"default"`（上拉、8mA 驱动能力）切到 `"sleep"`（关闭偏置省电）；
* 唤醒时传入 `0`，重新切回 `"default"` 状态。

#### 阶段四：安全卸载流程
* 先卸载业务驱动 `rmmod gpiod_switch`：自动关闭 LED 和蜂鸣器、销毁 `/dev/gpiod_switch`，`devm_*` 自动归还引脚和 `pinctrl`；
* 再卸载控制器 `rmmod vgpio_ctrl`：`devm_*` 自动注销 `gpio_chip` 并解除 `ioremap` 映射。

---

## 目录结构

```text
04_pinctrl_gpiod/
├── CMakeLists.txt
├── README.md
├── dts/
│   ├── Makefile
│   └── vexpress-v2p-ca9-pinctrl.dts  # 定制设备树（gpio-controller + pinctrl 组 + gpiod-switch）
├── driver/
│   ├── CMakeLists.txt
│   ├── Makefile
│   ├── gpiod_switch.h                # 用户态与内核态共享 IOCTL 协议
│   ├── vgpio_ctrl.c                  # GPIO 控制器驱动 (Provider: gpio_chip)
│   └── gpiod_switch.c                # 开关外设驱动 (Consumer: pinctrl + gpiod)
└── user/
    ├── CMakeLists.txt
    └── main.cpp                      # C++ 测试程序
```

---

## 编译与运行（QEMU ARM 环境）

### 1. 编译定制设备树、双内核模块与测试程序
```bash
# 1. 编译自定义设备树 (输出至 dts/build/vexpress-v2p-ca9-pinctrl.dtb)
make -C 04_pinctrl_gpiod/dts

# 2. 交叉编译 ARM 双驱动模块 (vgpio_ctrl.ko + gpiod_switch.ko)
make -C 04_pinctrl_gpiod/driver ARCH=arm CROSS_COMPILE=arm-linux-gnueabihf- KDIR=/home/Lekong/LinuxDriver/qemu/linux

# 3. 交叉编译 ARM 测试程序
arm-linux-gnueabihf-g++ -std=c++17 -Wall -Wextra -O2 -static \
    -I04_pinctrl_gpiod/driver 04_pinctrl_gpiod/user/main.cpp \
    -o 04_pinctrl_gpiod/user/build/gpiod_switch_test_arm
```

### 2. 在 QEMU 中验证
[run.sh](file:///home/Lekong/LinuxDriver/qemu/run.sh) 已配置优先加载 `vexpress-v2p-ca9-pinctrl.dtb`，且 `vgpio_ctrl.ko`、`gpiod_switch.ko` 和 `gpiod_switch_test_arm` 已打包进 `initramfs.cpio.gz`。

启动 QEMU：
```bash
/home/Lekong/LinuxDriver/qemu/run.sh
```

在 QEMU 终端里按顺序加载驱动并测试（先加载控制器 `vgpio_ctrl.ko`，再加载开关驱动 `gpiod_switch.ko`）：
```bash
insmod /vgpio_ctrl.ko
insmod /gpiod_switch.ko
cat /dev/gpiod_switch
/gpiod_switch_test_arm
rmmod gpiod_switch
rmmod vgpio_ctrl
```
