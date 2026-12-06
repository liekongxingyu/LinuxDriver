# 10. misc 杂项设备快速封装驱动

本项目对应学习路线第十阶段：**针对蜂鸣器、继电器、看门狗等无需独立主设备号的简单功能外设，使用 `miscdevice` 一行代码快速注册字符设备（主设备号固定为 10，自动创建 `/dev/misc_beeper`）。**

---

## 一、为什么要用 `miscdevice`？

传统字符设备（项目 01）每次都要写一大堆套路代码：
`alloc_chrdev_region` $\to$ `cdev_init` $\to$ `cdev_add` $\to$ `class_create` $\to$ `device_create`，卸载时还要反着写 4 句清理。

使用 **Misc 杂项设备** 后：
* 全系统所有杂项设备**共用主设备号 `10`**，次设备号填 `MISC_DYNAMIC_MINOR` 由内核自动分配；
* 只需要写一个 `struct miscdevice`，调用 **`misc_register()`**（卸载时 `misc_deregister()`），上面那 5 步样板代码全部省掉，驱动代码量直接砍半！

---

## 二、编译与运行

### 1. 本机 WSL2 编译
```bash
make -C 10_misc_device/driver
g++ -std=c++17 -Wall -Wextra -O2 -I10_misc_device/driver \
    10_misc_device/user/main.cpp -o 10_misc_device/user/build/misc_beeper_test
```

### 2. QEMU ARM 虚拟机验证
```bash
/home/Lekong/LinuxDriver/qemu/run.sh
```
进入 QEMU 控制台后运行：
```bash
insmod /misc_beeper_driver.ko
ls -l /dev/misc_beeper
/misc_beeper_test_arm
rmmod misc_beeper_driver
```
