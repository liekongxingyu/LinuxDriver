# 06. 动态与高精度内核定时器及 IOCTL 控制驱动

本项目对应学习路线第六阶段：**在内核中实现毫秒级标准动态定时器（`timer_list`）与微秒/纳秒级高精度定时器（`hrtimer`），支持用户态在运行时通过 `unlocked_ioctl` 动态启停与修改定时周期。**

---

## 一、这个项目干了啥？（人话版）

在驱动开发里，经常需要**隔一段时间自动干一件事**（比如每 500ms 闪烁一次 LED、每 10ms 轮询一次传感器状态、或者每 500us 产生一次精确脉冲）。
但内核代码里绝不能写 `while(1) { msleep(500); }` 死循环占着线程，标准做法是使用**内核定时器**——给内核定个闹钟，时间到了内核自动叫醒你的回调函数干活。

本项目同时实现了 Linux 内核里的**两种闹钟**：
1. **标准闹钟（`struct timer_list`）**：基于系统节拍 `jiffies`（毫秒级），适合 LED 闪烁、按键消抖、设备状态轮询等常规周期任务；
2. **精密秒表（`struct hrtimer`）**：基于硬件高精度时钟 `ktime_t`（纳秒/微秒级），突破 `HZ` 节拍限制，适合 500us 这种高精度定时场景，并能直接测出实际触发间隔（纳秒）。

---

## 二、核心技术对比与避坑指南

| 对比维度 | 标准动态定时器 (`timer_list`) | 高精度定时器 (`hrtimer`) |
| :--- | :--- | :--- |
| **时间基准** | `jiffies`（受内核 `HZ` 节拍限制，通常 1ms~10ms 精度） | `ktime_t`（纳秒级硬件时钟源，突破 `HZ` 限制） |
| **核心 API** | `timer_setup` / `mod_timer` / `del_timer_sync` | `hrtimer_init` / `hrtimer_start` / `hrtimer_forward_now` / `hrtimer_cancel` |
| **周期触发方式** | 在回调函数末尾重新调用 `mod_timer()` | 在回调函数末尾调用 `hrtimer_forward_now()` 并返回 `HRTIMER_RESTART` |
| **运行上下文** | **软中断（原子上下文）**：绝对禁止休眠 | **硬/软中断（原子上下文）**：绝对禁止休眠 |
| **安全停止方式** | **必须用 `del_timer_sync()`**（等待多核上正在跑的回调退出），卸载时不可用普通 `del_timer()` | **必须用 `hrtimer_cancel()`** |

---

## 三、目录结构

```text
06_kernel_timers/
├── CMakeLists.txt
├── README.md
├── driver/
│   ├── CMakeLists.txt
│   ├── Makefile
│   ├── timer_driver.h                # 定时器状态结构体与 IOCTL 命令宏
│   └── timer_driver.c                # timer_list + hrtimer 双定时器驱动
└── user/
    ├── CMakeLists.txt
    └── main.cpp                      # C++ 测试程序：动态改周期 & 500us 高精度验证
```

---

## 四、编译与运行

### 1. 本机 WSL2 编译
```bash
make -C 06_kernel_timers/driver
g++ -std=c++17 -Wall -Wextra -O2 -I06_kernel_timers/driver \
    06_kernel_timers/user/main.cpp -o 06_kernel_timers/user/build/ktimer_test
```

### 2. QEMU ARM 虚拟机验证
```bash
/home/Lekong/LinuxDriver/qemu/run.sh
```
进入 QEMU 终端后运行：
```bash
insmod /timer_driver.ko
/ktimer_test_arm
cat /dev/ktimer_dev
rmmod timer_driver
```
