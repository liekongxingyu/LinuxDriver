# 12. I2C 总线传感器驱动与 Regmap 寄存器抽象重构

本项目对应学习路线第十二阶段：**搭建虚拟 I2C 总线适配器与 `0x48` 从设备温湿度芯片，并用内核标准的 `regmap_i2c` 抽象层替代繁琐的裸 `i2c_transfer` 通信，实现硬件寄存器读写与 RBTree 缓存管理。**

---

## 一、核心架构（双模块解耦）

1. **虚拟 I2C 总线与仿真芯片（[vi2c_bus.c](file:///home/Lekong/LinuxDriver/12_i2c_regmap_sensor/driver/vi2c_bus.c)）**：
   * 注册一个标准的 `i2c_adapter` 并实现 `master_xfer`；
   * 在总线上挂载地址为 `0x48` 的虚拟温湿度传感器（`ChipID=0xA5`）。
2. **标准 `i2c_driver` + `regmap` 驱动（[i2c_regmap_sensor.c](file:///home/Lekong/LinuxDriver/12_i2c_regmap_sensor/driver/i2c_regmap_sensor.c)）**：
   * 通过 `devm_regmap_init_i2c()` 初始化 8-bit 寄存器映射，配置 `REGCACHE_RBTREE` 缓存：
     * `REG_CHIP_ID`、`REG_CTRL` 走缓存，减少冗余总线通信；
     * `REG_TEMP_*`、`REG_HUMI_*` 标记为 `volatile_reg`，每次必走真实 I2C 读取；
   * 使用 `regmap_read`、`regmap_write`、`regmap_bulk_read` 完成初始化与突发连续采样，并暴露 `/dev/i2c_sensor`。

---

## 二、编译与运行

```bash
make -C 12_i2c_regmap_sensor/driver ARCH=arm CROSS_COMPILE=arm-linux-gnueabihf- KDIR=/home/Lekong/LinuxDriver/qemu/linux
arm-linux-gnueabihf-g++ -std=c++17 -Wall -Wextra -O2 -static \
    -I12_i2c_regmap_sensor/driver 12_i2c_regmap_sensor/user/main.cpp \
    -o 12_i2c_regmap_sensor/user/build/i2c_sensor_test_arm
```

启动 QEMU 验证（先加载总线 `vi2c_bus.ko`，再加载传感器驱动 `i2c_regmap_sensor.ko`）：
```bash
/home/Lekong/LinuxDriver/qemu/run.sh
```
```bash
insmod /vi2c_bus.ko
insmod /i2c_regmap_sensor.ko
cat /dev/i2c_sensor
/i2c_sensor_test_arm
rmmod i2c_regmap_sensor
rmmod vi2c_bus
```
