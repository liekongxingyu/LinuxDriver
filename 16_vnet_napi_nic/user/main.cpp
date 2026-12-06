#include <iostream>
#include <fstream>
#include <string>
#include <cstdlib>

namespace {
long read_sysfs_long(const std::string& path) {
    std::ifstream ifs(path);
    long v = -1;
    if (ifs.is_open()) ifs >> v;
    return v;
}
} // namespace

int main() {
    std::cout << ">>> [Project 16] Virtual Ethernet NIC & NAPI Ping Test <<<\n";

    // 1. 配置虚拟网卡 IP 并拉起接口
    if (std::system("ifconfig vnet0 192.168.88.1 netmask 255.255.255.0 up") != 0) {
        std::cerr << "[FAIL] Failed to bring up vnet0!\n";
        return 1;
    }

    // 2. 向同网段虚拟对端 192.168.88.2 发送 3 个 ICMP Echo 包，验证驱动拦截与 NAPI 注入回包
    int rc = std::system("ping -c 3 -W 1 192.168.88.2");
    if (rc != 0) {
        std::cerr << "[FAIL] Ping over vnet0 failed!\n";
        std::system("ifconfig vnet0 down");
        return 1;
    }

    long tx_pkts = read_sysfs_long("/sys/class/net/vnet0/statistics/tx_packets");
    long rx_pkts = read_sysfs_long("/sys/class/net/vnet0/statistics/rx_packets");
    std::cout << "  vnet0 stats -> tx_packets=" << tx_pkts << ", rx_packets=" << rx_pkts << '\n';

    std::system("ifconfig vnet0 down");

    if (tx_pkts >= 3 && rx_pkts >= 3) {
        std::cout << "\n>>> ALL PROJECT 16 TESTS PASSED! <<<\n";
        return 0;
    }
    return 1;
}
