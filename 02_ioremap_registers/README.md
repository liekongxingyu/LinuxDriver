# 02. 物理地址重映射（ioremap）与寄存器级外设控制 (Physical Address ioremap & Register Control)

本项目对应学习路线中的第二阶段目标：**将芯片外设的物理寄存器地址空间映射到内核虚拟地址空间，实现对底层硬件寄存器的位级读写与状态翻转控制**。

---

## 项目简介：它到底是个什么东西？

在嵌入式与硬件驱动开发中，芯片手册（Datasheet）给出的外设寄存器地址都是**物理地址**（例如 GPIO 控制器位于 `0x0209C000`）。但现代 Linux 启用了 MMU（内存管理单元），CPU 运行在虚拟内存中，无法直接解引用物理地址。

**本项目实现了一个标准的外设寄存器控制器（Virtual GPIO Controller）**：
在 Linux 系统里，保护机制非常严格：你的 C++ 程序、Python 脚本或者 Shell 命令，是绝对碰不到底层硬件引脚（Pin）的。如果你在 C++ 里直接写指针去碰物理地址，Linux 会瞬间给你报 Segmentation fault（段错误）把你的程序干死。

这个驱动干的事就是：在内核里搭了一座桥梁，把芯片上那 32 根硬件物理引脚，包装成了一个应用层可以随意操作的设备文件 /dev/vgpio_reg。

有了它之后，你即便只是个普通的软件开发人员，打几个简单的命令，或者写几行 C++ 代码，就能直接控制板子上的硬件了。

---

## 目录结构

```text
02_ioremap_registers/
├── CMakeLists.txt          # 顶层 CMake 构建脚本 (配置 Out-of-Tree 构建与 compile_commands)
├── README.md               # 本项目详细架构与使用文档
├── driver/                 # 内核驱动模块源码
│   ├── CMakeLists.txt      # CMake 对 Kbuild 的构建封装
│   ├── Makefile            # 独立 Kbuild 构建脚本 (支持 Out-of-Tree 隔离)
│   ├── ioremap_driver.c    # ioremap 物理映射与寄存器控制核心驱动
│   └── ioremap_driver.h    # 寄存器偏移表、位级定义与 IOCTL 通信协议
└── user/                   # C++17 用户态综合测试套件
    ├── CMakeLists.txt      # 测试程序构建规则
    └── main.cpp            # 寄存器底层读写、BIT/GENMASK 校验、原子翻转与软复位测试
```

---

## 寄存器映射模型 (Register Map)

| 寄存器名称 | 偏移量 (Offset) | 类型 | 功能说明 |
| :--- | :--- | :--- | :--- |
| **`REG_CTRL`** | `0x00` | RW | 控制寄存器：Bit 0 使能 (`CTRL_ENABLE_BIT`)，Bit 1~3 工作模式 (`CTRL_MODE_MASK`)，Bit 7 软复位 |
| **`REG_DIR`**  | `0x04` | RW | 引脚方向寄存器：32 路引脚方向 (1:输出, 0:输入) |
| **`REG_DATA`** | `0x08` | RW | 引脚数据寄存器：32 路引脚输出电平与输入读数 |
| **`REG_SET`**  | `0x0C` | WO | 原子置位寄存器：写 1 的对应引脚自动置为高电平（不影响其它位） |
| **`REG_CLR`**  | `0x10` | WO | 原子清零寄存器：写 1 的对应引脚自动拉低为低电平（不影响其它位） |
| **`REG_STAT`** | `0x14` | RO | 硬件状态寄存器：Bit 0 就绪 (`STAT_READY_BIT`)，Bit 1 忙碌，Bit 2 错误 |

---

## 编译与构建方式

本项目已全面配置 **Out-of-Tree 构建模式**，所有中间编译文件（`.o`、`.mod`、`.cmd` 等）与最终目标均严格隔离在 `build/` 目录中，源码目录保持 100% 纯净。

### 方式 1：CMake 一键构建整个工程 (推荐)

在项目根目录（`/home/Lekong/LinuxDriver/02_ioremap_registers`）下执行：

```bash
# 生成构建配置并编译（同时构建驱动模块与测试程序）
cmake -B build
cmake --build build
```

**产物分布**：
- **内核驱动模块**：`build/driver/ioremap_driver.ko`
- **用户态测试程序**：`build/user/vgpio_test`

---

### 方式 2：进入 driver 目录独立构建驱动

如果您只想重新编译内核驱动模块：

```bash
cd driver
make
```
所有生成文件均自动收纳在 `driver/build/` 中，驱动文件位于 `driver/build/ioremap_driver.ko`。

---

## 加载、运行测试与卸载全流程

### 1. 加载驱动模块到内核

- **模式 A：默认仿真模式 (在当前 WSL2 下直接测试)**
  ```bash
  sudo insmod build/driver/ioremap_driver.ko
  ```

- **模式 B：指定物理基地址模式 (QEMU / 真实开发板)**
  ```bash
  # 假设目标芯片的外设物理地址为 0x10000000
  sudo insmod build/driver/ioremap_driver.ko phys_addr=0x10000000
  ```

### 2. 赋予设备读写权限
```bash
sudo chmod 666 /dev/vgpio_reg
```

### 3. 运行用户态综合测试套件
```bash
./build/user/vgpio_test
```

> **测试套件包含 5 组自动化验证**：
> 1. **寄存器读写校验**：验证 `REG_STAT` 与 `REG_CTRL` 初始状态正确；
> 2. **引脚原子翻转测试**：利用 `BIT(nr)` 与 `REG_SET` / `REG_CLR` 原子置位清零，验证多引脚复合掩码操作；
> 3. **字段模式修改测试**：利用 `GENMASK(3, 1)` 执行“读-改-写”，修改工作模式字段同时确保临近位不受破坏；
> 4. **标准 VFS 联动**：测试写入 `"1"` / `"0"` 驱动响应以及通过 `read()` 读取引脚状态；
> 5. **硬件软复位**：测试 `VGPIO_IOC_RESET` 恢复硬件出厂上电状态。

### 4. 查看内核打印日志
```bash
dmesg | tail -n 25
```

### 5. 测试完毕后卸载驱动
```bash
sudo rmmod ioremap_driver
```
