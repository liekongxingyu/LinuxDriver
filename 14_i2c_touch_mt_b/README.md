# 14. 多点电容触摸屏驱动（I2C + 线程化中断 + Input MT Type-B）

本项目对应学习路线第十四阶段：**实现 5 指多点电容触摸屏驱动，经 I2C 读取多指坐标，并按现代 Linux Input MT Type-B 协议（`input_mt_init_slots`、`input_mt_slot`、`input_mt_report_slot_state`、`input_mt_sync_frame`）上报给 `/dev/input/eventX`。**

---

## QEMU 验证命令

```bash
insmod /mt_touch_driver.ko
/mt_touch_test_arm
rmmod mt_touch_driver
```
