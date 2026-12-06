#include <iostream>
#include <fstream>
#include <string>
#include <cstdlib>
#include <sys/stat.h>

int main() {
    std::cout << ">>> [Project 15] blk-mq RAM Disk Format, Mount & File I/O Test <<<\n";

    struct stat st{};
    if (::stat("/dev/vramdisk0", &st) < 0 || !S_ISBLK(st.st_mode)) {
        std::cerr << "[FAIL] /dev/vramdisk0 block device not found!\n";
        return 1;
    }
    std::cout << "  Found block device /dev/vramdisk0\n";

    // 1. 格式化文件系统 (优先 mkfs.ext4，BusyBox 环境下自动回退 mke2fs/mkfs.ext2)
    int rc = std::system("which mkfs.ext4 >/dev/null 2>&1 && mkfs.ext4 -F /dev/vramdisk0 >/dev/null 2>&1 || mke2fs -F /dev/vramdisk0 >/dev/null 2>&1");
    if (rc != 0) {
        std::cerr << "[FAIL] Failed to format /dev/vramdisk0!\n";
        return 1;
    }
    std::cout << "  [PASS] Formatted /dev/vramdisk0 successfully\n";

    // 2. 挂载并读写常规文件
    std::system("mkdir -p /mnt/vramdisk");
    if (std::system("mount /dev/vramdisk0 /mnt/vramdisk") != 0) {
        std::cerr << "[FAIL] Failed to mount /dev/vramdisk0!\n";
        return 1;
    }

    const std::string test_file = "/mnt/vramdisk/hello_blkmq.txt";
    const std::string payload = "Hello from Linux blk-mq 4MB RAM Disk!";
    {
        std::ofstream ofs(test_file);
        ofs << payload;
    }

    std::string readback;
    {
        std::ifstream ifs(test_file);
        std::getline(ifs, readback);
    }

    std::system("umount /mnt/vramdisk");

    std::cout << "  Written & Readback: \"" << readback << "\"\n";
    if (readback == payload) {
        std::cout << "\n>>> ALL PROJECT 15 TESTS PASSED! <<<\n";
        return 0;
    }
    std::cerr << "[FAIL] File content mismatch!\n";
    return 1;
}
