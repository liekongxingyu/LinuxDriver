# 16. 虚拟以太网卡（net_device）与 NAPI 数据包收发驱动

本项目对应学习路线第十六阶段：**脱离 `/dev` 字符设备节点，通过 `alloc_etherdev`、`net_device_ops`、`sk_buff` 和 `NAPI` 轮询收包机制实现标准以太网卡 `vnet0`，支持直接用 `ifconfig` 配 IP 并 `ping` 通同网段地址。**

---

## QEMU 验证命令

```bash
insmod /vnet_napi_driver.ko
/vnet_test_arm
rmmod vnet_napi_driver
```
