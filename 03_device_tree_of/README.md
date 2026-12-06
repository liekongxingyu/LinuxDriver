# 03. 设备树（Device Tree）定制与 OF 属性解析驱动

本项目对应学习路线第三阶段：**在设备树里配置硬件信息，让驱动加载时动态从设备树里读取地址、名称、引脚列表等参数，彻底实现“硬件配置与驱动代码分离”。**

---

## 这个项目到底能干啥？（人话版）

在项目 02 中，硬件基地址、引脚数量这些信息还得靠加载模块时手动传参或写死在代码里。如果同一套驱动要装在 A 厂（接 4 个灯）和 B 厂（接 8 个灯）两块不同的板子上，难道要改写 C 代码重新编译驱动吗？

**不需要！** 设备树（`.dts`）就是一张**“板子硬件配置说明书”**：
* 硬件信息全写在设备树里（物理地址 `0x7e000000`、名字 `"SmartGreenhouse-VGPIO"`、接了 `8` 个灯、映射哪 `8` 根引脚 `0 2 5 7 12 13 14 15`、闪烁间隔 `500ms`）；
* 驱动代码一行都不用改，开机加载时自动去设备树里“查说明书”，读到什么配置就按什么配置干活（`of_iomap` 自动完成物理地址到虚拟地址的映射）。

---

## 设备树（Device Tree）详解

### 1. 四个核心概念：DTS / DTSI / DTC / DTB
* **`.dtsi`（Device Tree Source Include）**：芯片级通用图纸，相当于 C 语言的 `.h` 头文件，描述同一颗芯片共有的 CPU、总线、默认控制器。
* **`.dts`（Device Tree Source）**：板级设备树源码，通过 `#include` 引入 `.dtsi` 或基础 `.dts` 后，补充或修改当前这块具体开发板上的外设配置。
* **`dtc`（Device Tree Compiler）**：设备树编译器，负责把人类可读的 `.dts` 文本编译成紧凑的二进制文件。
* **`.dtb`（Device Tree Blob）**：编译产物（二进制设备树）。开发板开机时，Bootloader（或 QEMU 的 `-dtb` 参数）会把它一起送进内存交给 Linux 内核。

> **小知识**：相同路径的节点如果再次出现，设备树编译器会**自动合并与覆盖**原有属性，而不会报错，这正是我们在 [vexpress-v2p-ca9-custom.dts](file:///home/Lekong/LinuxDriver/03_device_tree_of/dts/vexpress-v2p-ca9-custom.dts) 中直接 `#include "vexpress-v2p-ca9.dts"` 来扩展节点的原因。

---

### 2. 逐行拆解定制设备树 `vexpress-v2p-ca9-custom.dts`

#### (1) 版本声明与继承
```dts
/dts-v1/;
#include "vexpress-v2p-ca9.dts"
```
* `/dts-v1/;`：声明采用 v1 版 DTS 语法，必须放在文件开头。
* `#include "vexpress-v2p-ca9.dts"`：完整继承 QEMU `vexpress-a9` 开发板的原生硬件描述，在此基础上做增量追加。

#### (2) 保留内存（`reserved-memory`）——为什么必须圈地？
```dts
/ {
	reserved-memory {
		vgpio_mem: vgpio_mem@7e000000 {
			reg = <0x7e000000 0x00001000>;
			no-map;
		};
	};
```
* `vexpress-a9` 的 `0x60000000 ~ 0x7fffffff` 属于 512MB 系统内存（RAM）。如果不提前保留，Linux 启动后会把这片空间当成普通内存分给应用程序。
* 在 `reserved-memory` 中划出 `0x7e000000` 起始的 `0x1000`（4KB）区域，并加上 **`no-map;`**，等于告诉内核：“**这 4KB 物理地址专门留给外设用，不要纳入普通内存池，也不要给它建常规内存线性映射**”。这样驱动才能用 `of_iomap()` 把它当成硬件寄存器空间映射出来。

#### (3) 自定义设备节点语法与常见属性类型
```dts
	custom_vgpio: custom-vgpio@7e000000 {
		compatible = "lekong,dt-vgpio";
		reg = <0x7e000000 0x00001000>;
		status = "okay";
		label = "SmartGreenhouse-VGPIO";
		led-count = <8>;
		blink-interval-ms = <500>;
		pin-map = <0 2 5 7 12 13 14 15>;
		supported-modes = "gpio", "pwm", "high-speed";
		default-enable;
	};
```
* **节点命名 `custom_vgpio: custom-vgpio@7e000000`**：
  * `custom_vgpio:` 是**标签（Label）**，方便其它节点通过 `&custom_vgpio` 引用它；
  * `custom-vgpio` 是**节点名**，`@7e000000` 是**单元地址**（通常与 `reg` 的起始物理地址一致，用来区分同类多个设备）。
* **各属性含义及驱动里对应的 OF 解析函数**：

| 设备树属性 | 数据类型 | 含义说明 | 驱动解析函数（[dt_of_driver.c](file:///home/Lekong/LinuxDriver/03_device_tree_of/driver/dt_of_driver.c)） |
| :--- | :--- | :--- | :--- |
| `compatible = "lekong,dt-vgpio";` | 字符串 | 设备与驱动匹配的“身份证”（格式常为 `"厂商,型号"`） | `of_find_compatible_node` / `of_property_read_string` |
| `reg = <0x7e000000 0x00001000>;` | 地址+长度 | 外设寄存器物理基址及大小（4KB） | `of_address_to_resource` / `of_iomap` |
| `status = "okay";` | 字符串 | 设备是否启用（`"okay"` 启用，`"disabled"` 禁用） | `of_device_is_available` |
| `label = "SmartGreenhouse-VGPIO";` | 字符串 | 设备描述标签 | `of_property_read_string` |
| `led-count = <8>;` | 32位整型 (`u32`) | 单值整型参数（尖括号 `<...>` 内写数字） | `of_property_read_u32` |
| `pin-map = <0 2 5 7 12 13 14 15>;` | 整型数组 | 多个 `u32` 用空格隔开 | `of_property_count_u32_elems` + `of_property_read_u32_array` |
| `supported-modes = "gpio", "pwm", ...;` | 字符串列表 | 多个字符串用英文逗号 `,` 隔开 | `of_property_count_strings` + `of_property_read_string_index` |
| `default-enable;` | 布尔值 | **有该属性即代表 `true`，不写即 `false`**，无需赋值 | `of_property_read_bool` |

> **QEMU 中直接查看生效后的设备树**：系统启动后，Linux 会把解析后的整棵设备树挂载在 `/sys/firmware/devicetree/base/` 下，你可以直接在 QEMU 里执行 `ls /sys/firmware/devicetree/base/custom-vgpio@7e000000` 和 `cat /sys/firmware/devicetree/base/custom-vgpio@7e000000/label` 亲眼验证。

---

## 目录结构

```text
03_device_tree_of/
├── CMakeLists.txt
├── README.md
├── dts/
│   ├── Makefile
│   └── vexpress-v2p-ca9-custom.dts   # 定制的设备树文件（追加了 reserved-memory 与 custom-vgpio 节点）
├── driver/
│   ├── CMakeLists.txt
│   ├── Makefile
│   ├── dt_of_driver.h                # 用户态与内核态共享的 IOCTL 接口定义
│   └── dt_of_driver.c                # OF 属性解析驱动源码
└── user/
    ├── CMakeLists.txt
    └── main.cpp                      # C++ 测试程序：读取解析结果并按 pin-map 点亮引脚
```

---

## 编译与运行（QEMU ARM 环境）

### 1. 编译定制设备树（DTB）、ARM 驱动与测试程序
```bash
# 1. 编译自定义设备树 (输出至 dts/build/vexpress-v2p-ca9-custom.dtb)
make -C 03_device_tree_of/dts

# 2. 交叉编译 ARM 内核驱动 (输出至 driver/build/dt_of_driver.ko)
make -C 03_device_tree_of/driver ARCH=arm CROSS_COMPILE=arm-linux-gnueabihf- KDIR=/home/Lekong/LinuxDriver/qemu/linux

# 3. 交叉编译 ARM 用户态测试程序
arm-linux-gnueabihf-g++ -std=c++17 -Wall -Wextra -O2 -static \
    -I03_device_tree_of/driver 03_device_tree_of/user/main.cpp \
    -o 03_device_tree_of/user/build/dt_vgpio_test_arm
```

### 2. 在 QEMU 中验证
[run.sh](file:///home/Lekong/LinuxDriver/qemu/run.sh) 已自动优先加载定制设备树 `vexpress-v2p-ca9-custom.dtb`，且 `dt_of_driver.ko` 与 `dt_vgpio_test_arm` 已打包进 `initramfs.cpio.gz`。

启动 QEMU：
```bash
/home/Lekong/LinuxDriver/qemu/run.sh
```

在 QEMU 终端里运行：
```bash
insmod /dt_of_driver.ko
cat /dev/dt_vgpio
/dt_vgpio_test_arm
rmmod dt_of_driver
```
