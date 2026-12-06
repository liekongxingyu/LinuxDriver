# 01. 现代字符设备框架与用户态交互通道 (Modern Character Device Framework)

本项目对应学习路线中的第一阶段目标：**现代字符设备驱动标准框架实现、环形缓冲区管理、多进程独立上下文隔离及用户态交互通道**。

---

## 项目简介：它到底是个什么东西？

你可以把它理解为一个 **“内核级的数据暂存信箱”**：
1. **自动节点**：加载驱动后，内核会自动在 `/dev` 目录下弹出虚拟文件 `/dev/modern_cdev`。
2. **数据暂存**：用户态应用程序往这个文件写数据，驱动在内核内存（环形缓冲区）中暂存；应用程序从该文件读取，驱动按先进先出（FIFO）规则吐出。
3. **上下文隔离**：每个进程调用 `open()` 都会获得独立的私有上下文（`file->private_data`）。进程 A 写的数据，进程 B 完全看不见也读不到，彼此物理隔离。
4. **控制通道**：提供 `ioctl` 接口，支持用户态程序查询内核缓冲区的实时占用状态或一键重置清空。

---

## 目录结构

```text
01_chrdev_framework/
├── CMakeLists.txt          # 顶层 CMake 构建脚本 (配置 Out-of-Tree 构建与 compile_commands)
├── README.md               # 项目详细架构与使用文档
├── driver/                 # 内核驱动模块源码 (纯净源码，零构建污染)
│   ├── CMakeLists.txt      # 驱动模块的 CMake/Kbuild 构建封装
│   ├── Makefile            # 独立 Kbuild 构建脚本 (支持 Out-of-Tree 自动收拢)
│   ├── modern_cdev.c       # 现代字符设备驱动核心实现
│   └── modern_cdev.h       # 驱动与用户态共用的协议头文件 (IOCTL 及统计结构体)
└── user/                   # C++17 用户态综合测试套件
    ├── CMakeLists.txt      # 测试程序构建规则
    └── main.cpp            # 基础读写、回绕边界、多进程隔离及 IOCTL 自动化测试
```

---

## 核心设计与技术要点

### 1. 现代字符设备管理框架
- **动态设备号分配**：使用 `alloc_chrdev_region` 动态获取主/次设备号，彻底避免固定设备号冲突风险。
- **cdev 核心对象管理**：通过 `cdev_init` 和 `cdev_add` 将 `file_operations` 挂载至内核 VFS。
- **设备节点自动创建**：
  - 使用 `class_create` 创建设备类（兼容 Linux 6.4+ 单参数与旧内核双参数 API）；
  - 使用 `device_create` 触发 udev 机制，自动生成 `/dev/modern_cdev`，无需手动 `mknod`。
- **goto 统一逆序错误回滚**：在 `__init` 初始化流程中，若任意步骤失败，严格按反向顺序释放资源，杜绝内核泄漏。

### 2. 环形缓冲区 (Ring Buffer) 与内存安全
- **无数据截断的环形存储**：内部维护 `head`（写指针）、`tail`（读指针）、`size`（已用量）与 `capacity`（容量 4096 字节）。
- **回绕 (Wrap-around) 边界处理**：跨越缓冲区尾部时自动分两段读写，首尾无缝衔接。
- **并发与内核安全**：读写均采用 `copy_to_user` / `copy_from_user` 校验，并由 `mutex` 互斥锁保护。

### 3. 多进程独立上下文隔离 (`file->private_data`)
- **会话模型**：每个进程调用 `open()` 时，驱动为其独立分配一个 `struct modern_cdev_session` 并挂载至 `file->private_data`。
- **严格隔离**：各进程只能访问自己的会话，进程间数据互不干扰。

### 4. IOCTL 控制接口
- `MODERN_CDEV_IOC_RESET`: 重置并清空当前会话的环形缓冲区。
- `MODERN_CDEV_IOC_GET_INFO`: 返回当前会话的 ID、容量、已用空间及累计读写字节数。

---

## 编译与构建方式

本项目已全面配置 **Out-of-Tree 构建模式**，所有中间编译文件（`.o`、`.mod`、`.cmd` 等）与最终目标均严格隔离在 `build/` 目录中，源码目录保持 100% 纯净。

### 方式 1：CMake 一键构建整个工程 (推荐)

在项目根目录（`/home/Lekong/LinuxDriver/01_chrdev_framework`）下执行：

```bash
# 生成构建配置并编译（同时构建驱动模块与测试程序）
cmake -B build
cmake --build build
```

**产物分布**：
- **内核驱动模块**：`build/driver/modern_cdev.ko`
- **用户态测试程序**：`build/user/cdev_test`

---

### 方式 2：进入 driver 目录独立构建驱动

如果您只想重新编译内核驱动模块：

```bash
cd driver
make
```
所有生成文件均自动收纳在 `driver/build/` 中，驱动文件位于 `driver/build/modern_cdev.ko`。若要清理编译文件，运行 `make clean` 即可。

---

## 加载、运行测试与卸载全流程

### 1. 加载驱动模块到内核
```bash
# 以 CMake 生成的驱动为例
sudo insmod build/driver/modern_cdev.ko

# 验证设备节点是否自动创建成功
ls -l /dev/modern_cdev
```

### 2. 赋予设备读写权限
```bash
sudo chmod 666 /dev/modern_cdev
```

### 3. 运行用户态综合测试套件
```bash
./build/user/cdev_test
```

> **测试套件包含 4 项自动化验证**：
> 1. **基础单会话读写测试**：验证 FIFO 先进先出与数据完全一致；
> 2. **环形回绕边界测试**：跨越 4096 字节尾部回绕写入并回读校验；
> 3. **多进程隔离测试**：通过 `fork()` 创建子进程写入数据，父进程验证无法跨进程偷看，确保隔离有效；
> 4. **IOCTL 控制测试**：验证获取统计信息与清空重置操作。

### 4. 查看内核打印日志
```bash
dmesg | tail -n 25
```

### 5. 测试完毕后卸载驱动
```bash
# 卸载驱动模块
sudo rmmod modern_cdev

# 验证是否已完全退出 (应无输出)
lsmod | grep modern_cdev
```

---

## 常见问题与环境说明

1. **终端关闭与驱动生命周期**：
   - 驱动通过 `insmod` 直接常驻于 Linux 内核（Ring 0）。**关闭终端窗口不会自动卸载驱动**。
   - 测完请使用 `sudo rmmod modern_cdev` 手动卸载，或重启 WSL2 时系统会自动重置。

2. **如果 `insmod` 报错 `Invalid module format`**：
   - 原因通常是 WSL2 git 导致版本号末尾多带了一个 `+`（vermagic 校验不匹配）。
   - 解决命令：
     ```bash
     echo "6.6.87.2-microsoft-standard-WSL2" | sudo tee /usr/src/WSL2-Linux-Kernel/include/config/kernel.release
     cd /home/Lekong/LinuxDriver/01_chrdev_framework/driver && make clean && make
     ```

3. **VS Code / 编辑器代码跳转与红线消除**：
   - 项目已在根目录配置了通用的 [.clangd](file:///home/Lekong/LinuxDriver/.clangd) 规则；
   - 所有 `driver/` 下的内核代码均已自动关联 WSL2 内核头文件树，消除了 `<linux/init.h>` 等假报错红线，并支持完整的内核类型提示与代码补全。
