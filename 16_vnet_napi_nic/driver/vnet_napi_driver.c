#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/netdevice.h>
#include <linux/etherdevice.h>
#include <linux/skbuff.h>
#include <linux/ip.h>
#include <linux/icmp.h>
#include <net/checksum.h>

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Lekong");
MODULE_DESCRIPTION("Project 16: Virtual Ethernet NIC (net_device) with NAPI Polling");
MODULE_VERSION("1.0");

struct vnet_priv {
    struct net_device *ndev;
    struct napi_struct napi;
    struct sk_buff_head rx_queue;
};

static struct net_device *g_vnet_dev;

/*
 * NAPI 轮询收包函数：高负载下每次最多按 budget 配额批量上送协议栈，避免中断风暴
 */
static int vnet_napi_poll(struct napi_struct *napi, int budget)
{
    struct vnet_priv *priv = container_of(napi, struct vnet_priv, napi);
    struct net_device *ndev = priv->ndev;
    int work_done = 0;

    while (work_done < budget) {
        struct sk_buff *skb = skb_dequeue(&priv->rx_queue);
        if (!skb)
            break;

        ndev->stats.rx_packets++;
        ndev->stats.rx_bytes += skb->len;

        /* 将封装好的数据包注入 Linux 网络协议栈 */
        netif_receive_skb(skb);
        work_done++;
    }

    if (work_done < budget)
        napi_complete_done(napi, work_done);

    return work_done;
}

/*
 * 构造 ICMP Echo Reply 回环包，并触发 NAPI 调度收包
 */
static void vnet_loopback_icmp(struct net_device *ndev, struct sk_buff *tx_skb)
{
    struct vnet_priv *priv = netdev_priv(ndev);
    struct sk_buff *rx_skb;
    struct ethhdr *eth;
    struct iphdr *iph;
    struct icmphdr *icmph;
    u8 tmp_mac[ETH_ALEN];
    __be32 tmp_ip;
    int ip_hdr_len, icmp_len;

    if (tx_skb->len < sizeof(struct ethhdr) + sizeof(struct iphdr) + sizeof(struct icmphdr))
        return;

    rx_skb = skb_copy(tx_skb, GFP_ATOMIC);
    if (!rx_skb)
        return;

    eth = (struct ethhdr *)rx_skb->data;
    if (eth->h_proto != htons(ETH_P_IP)) {
        dev_kfree_skb_any(rx_skb);
        return;
    }

    iph = (struct iphdr *)(rx_skb->data + sizeof(struct ethhdr));
    if (iph->protocol != IPPROTO_ICMP) {
        dev_kfree_skb_any(rx_skb);
        return;
    }

    ip_hdr_len = iph->ihl * 4;
    if (rx_skb->len < sizeof(struct ethhdr) + ip_hdr_len + sizeof(struct icmphdr)) {
        dev_kfree_skb_any(rx_skb);
        return;
    }

    icmph = (struct icmphdr *)((u8 *)iph + ip_hdr_len);
    if (icmph->type != ICMP_ECHO) {
        dev_kfree_skb_any(rx_skb);
        return;
    }

    /* 1. 交换源/目的 MAC 地址与源/目的 IP 地址 */
    memcpy(tmp_mac, eth->h_dest, ETH_ALEN);
    memcpy(eth->h_dest, eth->h_source, ETH_ALEN);
    memcpy(eth->h_source, tmp_mac, ETH_ALEN);

    tmp_ip = iph->saddr;
    iph->saddr = iph->daddr;
    iph->daddr = tmp_ip;
    iph->check = 0;
    iph->check = ip_fast_csum((u8 *)iph, iph->ihl);

    /* 2. 修改为 ICMP Echo Reply 并重算校验和 */
    icmph->type = ICMP_ECHOREPLY;
    icmph->checksum = 0;
    icmp_len = ntohs(iph->tot_len) - ip_hdr_len;
    icmph->checksum = ip_compute_csum((void *)icmph, icmp_len);

    /* 3. 设置接收属性，入队并唤醒 NAPI 轮询 */
    rx_skb->dev = ndev;
    rx_skb->protocol = eth_type_trans(rx_skb, ndev);
    rx_skb->ip_summed = CHECKSUM_UNNECESSARY;

    skb_queue_tail(&priv->rx_queue, rx_skb);
    if (napi_schedule_prep(&priv->napi))
        __napi_schedule(&priv->napi);
}

static int vnet_open(struct net_device *ndev)
{
    struct vnet_priv *priv = netdev_priv(ndev);

    napi_enable(&priv->napi);
    netif_start_queue(ndev);
    netdev_info(ndev, "Interface UP (NAPI enabled)\n");
    return 0;
}

static int vnet_stop(struct net_device *ndev)
{
    struct vnet_priv *priv = netdev_priv(ndev);

    netif_stop_queue(ndev);
    napi_disable(&priv->napi);
    skb_queue_purge(&priv->rx_queue);
    netdev_info(ndev, "Interface DOWN\n");
    return 0;
}

/*
 * 数据包发送入口 (ndo_start_xmit)
 */
static netdev_tx_t vnet_start_xmit(struct sk_buff *skb, struct net_device *ndev)
{
    ndev->stats.tx_packets++;
    ndev->stats.tx_bytes += skb->len;

    /* 拦截 ICMP Echo 请求并生成回环响应交给 NAPI 注入接收路径 */
    vnet_loopback_icmp(ndev, skb);

    dev_kfree_skb(skb);
    return NETDEV_TX_OK;
}

static const struct net_device_ops vnet_netdev_ops = {
    .ndo_open       = vnet_open,
    .ndo_stop       = vnet_stop,
    .ndo_start_xmit = vnet_start_xmit,
};

static int __init vnet_init(void)
{
    struct vnet_priv *priv;
    int ret;

    /* 1. 分配标准以太网设备对象 (名称自动编号为 vnet0) */
    g_vnet_dev = alloc_etherdev(sizeof(*priv));
    if (!g_vnet_dev)
        return -ENOMEM;

    strscpy(g_vnet_dev->name, "vnet%d", IFNAMSIZ);
    eth_hw_addr_random(g_vnet_dev);
    g_vnet_dev->netdev_ops = &vnet_netdev_ops;
    g_vnet_dev->flags |= IFF_NOARP;

    priv = netdev_priv(g_vnet_dev);
    priv->ndev = g_vnet_dev;
    skb_queue_head_init(&priv->rx_queue);

    /* 2. 注册 NAPI 轮询上下文 (默认配额 weight=64) */
    netif_napi_add(g_vnet_dev, &priv->napi, vnet_napi_poll);

    /* 3. 注册网络设备 -> 直接在 ifconfig / ip link 中可见，不产生 /dev 节点 */
    ret = register_netdev(g_vnet_dev);
    if (ret) {
        netif_napi_del(&priv->napi);
        free_netdev(g_vnet_dev);
        return ret;
    }

    pr_info("vnet_nic: Registered virtual NIC '%s' (MAC %pM)\n",
            g_vnet_dev->name, g_vnet_dev->dev_addr);
    return 0;
}

static void __exit vnet_exit(void)
{
    struct vnet_priv *priv = netdev_priv(g_vnet_dev);

    unregister_netdev(g_vnet_dev);
    netif_napi_del(&priv->napi);
    free_netdev(g_vnet_dev);
    pr_info("vnet_nic: Unloaded cleanly\n");
}

module_init(vnet_init);
module_exit(vnet_exit);
