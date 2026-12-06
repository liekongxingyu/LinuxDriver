#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/blkdev.h>
#include <linux/blk-mq.h>
#include <linux/vmalloc.h>
#include <linux/highmem.h>

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Lekong");
MODULE_DESCRIPTION("Project 15: Modern blk-mq RAM Virtual Block Device (/dev/vramdisk0)");
MODULE_VERSION("1.0");

#define VRAMDISK_NAME       "vramdisk0"
#define VRAMDISK_SIZE       (4 * 1024 * 1024) /* 4 MB RAM 虚拟磁盘 */
#define VRAMDISK_SECTOR_SZ  512

struct vramdisk_dev {
    int major;
    u8 *data;
    struct blk_mq_tag_set tag_set;
    struct gendisk *gd;
};

static struct vramdisk_dev g_disk;

/*
 * blk-mq 核心请求队列处理函数：解析 request / bio_vec 并完成随机扇区读写
 */
static blk_status_t vramdisk_queue_rq(struct blk_mq_hw_ctx *hctx,
                                      const struct blk_mq_queue_data *bd)
{
    struct request *req = bd->rq;
    struct vramdisk_dev *dev = req->q->queuedata;
    struct req_iterator iter;
    struct bio_vec bvec;
    loff_t pos = (loff_t)blk_rq_pos(req) << SECTOR_SHIFT;
    blk_status_t status = BLK_STS_OK;

    blk_mq_start_request(req);

    rq_for_each_segment(bvec, req, iter) {
        unsigned int len = bvec.bv_len;
        void *kaddr;

        if (pos + len > VRAMDISK_SIZE) {
            status = BLK_STS_IOERR;
            break;
        }

        kaddr = kmap_local_page(bvec.bv_page);
        if (rq_data_dir(req) == WRITE)
            memcpy(dev->data + pos, kaddr + bvec.bv_offset, len);
        else
            memcpy(kaddr + bvec.bv_offset, dev->data + pos, len);
        kunmap_local(kaddr);

        pos += len;
    }

    blk_mq_end_request(req, status);
    return BLK_STS_OK;
}

static const struct blk_mq_ops vramdisk_mq_ops = {
    .queue_rq = vramdisk_queue_rq,
};

static const struct block_device_operations vramdisk_fops = {
    .owner = THIS_MODULE,
};

static int __init vramdisk_init(void)
{
    int ret;

    memset(&g_disk, 0, sizeof(g_disk));

    /* 1. 分配 4MB 内核虚拟连续内存作为磁盘介质 */
    g_disk.data = vzalloc(VRAMDISK_SIZE);
    if (!g_disk.data)
        return -ENOMEM;

    /* 2. 动态申请块设备主设备号 */
    g_disk.major = register_blkdev(0, "vramdisk");
    if (g_disk.major < 0) {
        ret = g_disk.major;
        goto err_vfree;
    }

    /* 3. 初始化现代多队列 (blk-mq) 标签集 */
    g_disk.tag_set.ops = &vramdisk_mq_ops;
    g_disk.tag_set.nr_hw_queues = 1;
    g_disk.tag_set.queue_depth = 128;
    g_disk.tag_set.numa_node = NUMA_NO_NODE;
    g_disk.tag_set.cmd_size = 0;
    g_disk.tag_set.flags = BLK_MQ_F_SHOULD_MERGE;

    ret = blk_mq_alloc_tag_set(&g_disk.tag_set);
    if (ret)
        goto err_blkdev;

    /* 4. 分配 gendisk 并自动绑定 blk-mq 请求队列 */
    g_disk.gd = blk_mq_alloc_disk(&g_disk.tag_set, &g_disk);
    if (IS_ERR(g_disk.gd)) {
        ret = PTR_ERR(g_disk.gd);
        goto err_tagset;
    }

    g_disk.gd->major = g_disk.major;
    g_disk.gd->first_minor = 0;
    g_disk.gd->minors = 1;
    g_disk.gd->fops = &vramdisk_fops;
    g_disk.gd->private_data = &g_disk;
    strscpy(g_disk.gd->disk_name, VRAMDISK_NAME, DISK_NAME_LEN);
    set_capacity(g_disk.gd, VRAMDISK_SIZE >> SECTOR_SHIFT);
    blk_queue_logical_block_size(g_disk.gd->queue, VRAMDISK_SECTOR_SZ);

    /* 5. 向系统注册块设备 -> 生成 /dev/vramdisk0 */
    ret = add_disk(g_disk.gd);
    if (ret)
        goto err_put_disk;

    pr_info("vramdisk: Registered /dev/%s (4MB, major=%d) via blk-mq\n",
            VRAMDISK_NAME, g_disk.major);
    return 0;

err_put_disk:
    put_disk(g_disk.gd);
err_tagset:
    blk_mq_free_tag_set(&g_disk.tag_set);
err_blkdev:
    unregister_blkdev(g_disk.major, "vramdisk");
err_vfree:
    vfree(g_disk.data);
    return ret;
}

static void __exit vramdisk_exit(void)
{
    del_gendisk(g_disk.gd);
    put_disk(g_disk.gd);
    blk_mq_free_tag_set(&g_disk.tag_set);
    unregister_blkdev(g_disk.major, "vramdisk");
    vfree(g_disk.data);
    pr_info("vramdisk: Unloaded cleanly\n");
}

module_init(vramdisk_init);
module_exit(vramdisk_exit);
