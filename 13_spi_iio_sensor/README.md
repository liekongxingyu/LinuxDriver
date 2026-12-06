# 13. SPI 总线与 IIO 工业级传感器子系统驱动

本项目对应学习路线第十三阶段：**搭建虚拟 SPI 控制器与 3 轴加速度传感器（`lekong_imu`），利用 `regmap_spi` 屏蔽总线收发细节，并通过 Linux 标准 IIO 子系统自动暴露 `/sys/bus/iio/devices/iio:deviceX/in_accel_{x,y,z}_raw` 标准化物理量通道。**

---

## QEMU 验证命令

```bash
insmod /vspi_bus.ko
insmod /spi_iio_imu.ko
ls /sys/bus/iio/devices/iio:device0/
/spi_iio_test_arm
rmmod spi_iio_imu
rmmod vspi_bus
```
