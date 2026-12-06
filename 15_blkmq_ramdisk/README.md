# 15. 基于多队列（blk-mq）的 RAM 虚拟块设备驱动

本项目对应学习路线第十五阶段：**使用内核 `vzalloc` 分配 4MB 内存，通过现代多队列块层 `blk_mq_alloc_tag_set` / `blk_mq_alloc_disk` / `add_disk` 实现标准块设备 `/dev/vramdisk0`，支持格式化为 ext2/ext4 文件系统并挂载进行常规文件存取。**

---

## QEMU 验证命令

```bash
insmod /vramdisk_driver.ko
/vramdisk_test_arm
rmmod vramdisk_driver
```
