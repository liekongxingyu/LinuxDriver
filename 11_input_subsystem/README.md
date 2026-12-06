# 11. 基于 Input 子系统的标准输入设备驱动

本项目对应学习路线第十一阶段：**不再自定义私有 `/dev/my_key` 设备和私有结构体，而是将按键信号接入 Linux 标准 Input 子系统，自动生成 `/dev/input/eventX`，直接输出全行业通用的 `struct input_event` 事件流（Android、Qt、X11、Wayland、evtest 均可开箱即用）。**

---

## 一、核心流程

1. **分配与声明能力**：`input_allocate_device()` 分配 `input_dev`，用 `input_set_capability(dev, EV_KEY, KEY_ENTER / KEY_SPACE / KEY_ESC)` 声明支持的事件类型与键值；
2. **注册节点**：`input_register_device()` 自动在 `/dev/input/` 下生成 `eventX` 设备文件；
3. **上报标准事件**：触发时调用 `input_report_key()` + `input_sync()`（发送 `SYN_REPORT` 同步帧），内核 Input 核心层自动打包成 `struct input_event` 推送给上层读取者。

---

## 二、编译与运行

```bash
# 1. 交叉编译驱动与测试程序
make -C 11_input_subsystem/driver ARCH=arm CROSS_COMPILE=arm-linux-gnueabihf- KDIR=/home/Lekong/LinuxDriver/qemu/linux
arm-linux-gnueabihf-g++ -std=c++17 -Wall -Wextra -O2 -static \
    11_input_subsystem/user/main.cpp -o 11_input_subsystem/user/build/vkey_input_test_arm
```

启动 QEMU 验证：
```bash
/home/Lekong/LinuxDriver/qemu/run.sh
```
进入 QEMU 控制台后运行：
```bash
insmod /vkey_input_driver.ko
/vkey_input_test_arm
rmmod vkey_input_driver
```
