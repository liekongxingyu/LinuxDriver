# 05. 多线程高并发压测下的内核同步与锁保护驱动 (Kernel Synchronization & Concurrency Stress Test)

本项目对应学习路线第五阶段：**在多核抢占与高并发多线程场景下，掌握内核三大核心同步机制（原子变量 `atomic_t`、自旋锁 `spinlock_t`、互斥锁 `struct mutex`）的分工定位，保障设备独占打开与共享数据缓冲区的读写原子性，杜绝竞态条件（Race Condition）与数据撕裂（Data Tearing）。**

---

## 一、这个项目到底干了啥？（人话版）

在前面的单线程简单驱动里，你感觉不到任何并发问题。但真实的嵌入式 Linux 系统是**多核（Multi-core）并且支持全抢占（Preemption）**的：
* 如果 10 个线程同时去读写同一个全局缓冲区，就会发生**“数据踩踏”**（线程 A 写了一半，线程 B 强行插进来写，导致数据错乱/撕裂）；
* 如果 10 个进程同时去抢同一个硬件外设（比如激光雷达、串口烧录口），必须能够实现**“硬件独占访问”**，拒绝冲突者；
* 如果系统里有高频计数器，加普通锁太慢太卡，必须使用**“硬件指令级无锁原子操作”**。

### 本项目实现的核心功能
1. **设备独占模式保护（基于 `atomic_cmpxchg`）**：
   * 支持通过 IOCTL 开启独占模式；
   * 当进程 A 打开 `/dev/sync_dev` 后，进程 B 再次尝试打开会被内核直接驳回并返回 `-EBUSY`（设备正忙）；
   * 进程 A 关闭设备后，独占锁瞬间释放，其他进程恢复正常打开。
2. **纳秒级高频原子累加器（基于 `atomic_t`）**：
   * 利用 CPU 的硬件锁总线/专有原子指令（x86 的 `LOCK` 前缀，ARM 的 `ldrex`/`strex`），完全不用任何软件锁即可在多核并发下保证计数的绝对精准。
3. **极短临界区防护（基于 `spin_lock_irqsave` 自旋锁）**：
   * 保护内核驱动的内部运行统计项（打开次数、读写次数）；
   * 保存中断状态并关本地中断，防止中断上下文中重入自锁。
4. **共享内存防撕裂保护（基于 `struct mutex` 互斥锁）**：
   * 保护用户读写的数据缓冲区 `dev->buffer`；
   * 在多读多写极端压测下，确保每一次读取到的数据块都是完整的、未被踩踏的。

---

## 二、三大同步机制的核心区别与避坑准则

| 同步机制 | 核心原理 | 能否休眠 (Sleep) | 能否在中断上下文使用 | 适用场景 | 经典大坑 |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **`atomic_t` (原子变量)** | 纯硬件 CPU 指令级原子操作，无锁 | 不能（不需要） | **可以** | 单个整数的自增自减、设备引用计数、状态位标记 | 只能保护单个简单数值，无法保护复杂数据结构 |
| **`spinlock_t` (自旋锁)** | 忙等待（死循环原地打转），关抢占/关中断 | **绝对禁止休眠！** | **可以** (`spin_lock_irqsave`) | 极短时间（几纳秒到十几纳秒）的硬件状态修改、统计项递增 | **临界区内绝不能调用 `copy_to/from_user`、`kmalloc(GFP_KERNEL)` 或 `msleep`，否则直接崩溃！** |
| **`struct mutex` (互斥锁)** | 睡眠等待（拿不到锁就让出 CPU 睡眠，唤醒后继续） | **可以休眠** | **绝对不行！** | 耗时较长、涉及用户空间内存拷贝（`copy_to/from_user`）的代码块 | 绝不能在中断处理函数中使用（中断没有进程上下文，无法休眠） |

> **面试/研发核心考点**：为什么 `read`/`write` 里的 `copy_to_user`/`copy_from_user` 必须用 `mutex`，绝不能用 `spinlock`？
> **答**：因为用户空间传来的虚拟地址可能尚未分配物理页，在访问时会触发内核**缺页异常（Page Fault）**，缺页处理会使当前线程进入休眠等待磁盘/内存换页。而自旋锁持有期间是禁止任何上下文调度的，如果在自旋锁里休眠，内核会直接报 `BUG: scheduling while atomic` 导致死机！

---

## 三、目录结构

```text
05_sync_concurrency/
├── CMakeLists.txt
├── README.md
├── driver/
│   ├── CMakeLists.txt
│   ├── Makefile
│   ├── sync_driver.h                 # 统计结构体与 IOCTL 接口定义
│   └── sync_driver.c                 # 内核同步驱动源码 (atomic + spinlock + mutex)
└── user/
    ├── CMakeLists.txt
    └── main.cpp                      # C++ 多线程高并发压测程序 (std::thread)
```

---

## 四、编译与测试指南

### 1. 本机 WSL2 编译与测试
```bash
# 1. 编译驱动模块
make -C 05_sync_concurrency/driver

# 2. 编译 C++ 压测程序
mkdir -p 05_sync_concurrency/user/build
g++ -std=c++17 -Wall -Wextra -O2 -pthread \
    -I05_sync_concurrency/driver 05_sync_concurrency/user/main.cpp \
    -o 05_sync_concurrency/user/build/sync_test

# 3. 加载驱动并运行压测 (需要 root 权限)
sudo insmod 05_sync_concurrency/driver/build/sync_driver.ko
./05_sync_concurrency/user/build/sync_test
sudo rmmod sync_driver
```

### 2. QEMU ARM 虚拟机测试
驱动与测试程序已提前交叉编译并打包进 QEMU 的 `initramfs`：
```bash
/home/Lekong/LinuxDriver/qemu/run.sh
```
进入 QEMU 控制台后运行：
```bash
insmod /sync_driver.ko
/sync_test_arm
rmmod sync_driver
```
