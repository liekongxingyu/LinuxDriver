# 07. 硬件中断（IRQ）、定时器消抖与中断下半部驱动

本项目对应学习路线第七阶段：**在设备树中声明真实 GIC 硬件中断，实现“硬件中断上半部 $\to$ 定时器机械消抖 $\to$ 工作队列（Workqueue）下半部”的标准工业级中断处理全链路。**

---

## 一、为什么中断要拆成“上半部 + 消抖 + 下半部”？

机械按键按下时，金属弹片会在几毫秒内产生多次通断弹跳（抖动），直接响应会导致按一次触发好几下；同时硬件中断（上半部）会打断 CPU 正常运行，如果把耗时的业务（读传感器、打印日志、网络发送）全塞在中断里，系统会卡死甚至崩溃。

因此现代 Linux 驱动采用经典三段式流水线：
1. **上半部（`key_irq_top_half` —— 硬中断上下文）**：收到 GIC 硬件中断后只做一件事：记录原始触发次数，调用 `mod_timer()` 把 30ms 消抖定时器往后顺延，微秒级退出；
2. **消抖定时器（`key_debounce_timer_cb` —— 软中断上下文）**：只要抖动在 30ms 内不断发生，定时器就一直被刷新；等弹片彻底稳定 30ms 后定时器超时，调用 `schedule_work()` 唤醒下半部；
3. **下半部（`key_work_handler` —— `kworker` 内核进程上下文）**：此时**已脱离原子上下文**，可以安全调用 `msleep()` 休眠和 `mutex_lock()` 互斥锁，从容完成后续业务处理。

---

## 二、编译与运行（QEMU ARM 环境）

```bash
# 1. 编译设备树 (dts/build/vexpress-v2p-ca9-irq.dtb)
make -C 07_irq_debounce_workqueue/dts

# 2. 交叉编译驱动 (driver/build/irq_key_driver.ko)
make -C 07_irq_debounce_workqueue/driver ARCH=arm CROSS_COMPILE=arm-linux-gnueabihf- KDIR=/home/Lekong/LinuxDriver/qemu/linux

# 3. 交叉编译测试程序
arm-linux-gnueabihf-g++ -std=c++17 -Wall -Wextra -O2 -static \
    -I07_irq_debounce_workqueue/driver 07_irq_debounce_workqueue/user/main.cpp \
    -o 07_irq_debounce_workqueue/user/build/irq_key_test_arm
```

启动 QEMU 验证：
```bash
/home/Lekong/LinuxDriver/qemu/run.sh
```
在 QEMU 终端里运行：
```bash
insmod /irq_key_driver.ko
/irq_key_test_arm
grep lekong_irq_key /proc/interrupts
cat /dev/irq_key
rmmod irq_key_driver
```
