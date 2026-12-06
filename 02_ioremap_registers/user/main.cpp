#include <iostream>
#include <string>
#include <vector>
#include <chrono>
#include <cstring>
#include <cassert>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>

#include "../driver/ioremap_driver.h"

namespace Colors {
    const char *RESET   = "\033[0m";
    const char *RED     = "\033[31m";
    const char *GREEN   = "\033[32m";
    const char *YELLOW  = "\033[33m";
    const char *BLUE    = "\033[34m";
    const char *CYAN    = "\033[36m";
    const char *BOLD    = "\033[1m";
}

#define LOG_INFO(msg)  std::cout << Colors::BLUE  << "[INFO]  " << Colors::RESET << msg << std::endl
#define LOG_PASS(msg)  std::cout << Colors::GREEN << "[PASS]  " << Colors::RESET << msg << std::endl
#define LOG_FAIL(msg)  std::cerr << Colors::RED   << "[FAIL]  " << Colors::RESET << msg << std::endl
#define LOG_TEST(msg)  std::cout << Colors::CYAN  << "\n=== [TEST] " << msg << " ===" << Colors::RESET << std::endl

class ScopedFd {
public:
    explicit ScopedFd(int fd = -1) : fd_(fd) {}
    ~ScopedFd() {
        if (fd_ >= 0) ::close(fd_);
    }
    ScopedFd(const ScopedFd &) = delete;
    ScopedFd &operator=(const ScopedFd &) = delete;

    int get() const { return fd_; }
    bool isValid() const { return fd_ >= 0; }

private:
    int fd_;
};

/*
 * 测试用例 1: 寄存器直接读写与默认状态验证
 */
bool test_register_access(int fd) {
    LOG_TEST("1. 寄存器底层读取与默认硬件状态校验");

    struct vgpio_reg_op op{};

    // 读取状态寄存器 (REG_STAT)
    op.offset = REG_STAT_OFFSET;
    if (ioctl(fd, VGPIO_IOC_READ_REG, &op) < 0) {
        LOG_FAIL("读取 REG_STAT 失败: " + std::string(strerror(errno)));
        return false;
    }
    LOG_INFO("REG_STAT 寄存器值: 0x" + std::to_string(op.value));
    if (!(op.value & STAT_READY_BIT)) {
        LOG_FAIL("外设未处于 READY 状态！");
        return false;
    }

    // 读取控制寄存器 (REG_CTRL)
    op.offset = REG_CTRL_OFFSET;
    ioctl(fd, VGPIO_IOC_READ_REG, &op);
    LOG_INFO("REG_CTRL 寄存器值: 0x" + std::to_string(op.value));
    if (!(op.value & CTRL_ENABLE_BIT)) {
        LOG_FAIL("外设使能位未激活！");
        return false;
    }

    LOG_PASS("寄存器底层读写通道正常，硬件处于默认 READY 使能状态");
    return true;
}

/*
 * 测试用例 2: 基于 BIT(nr) 宏的原子引脚电平控制 (模拟 LED / GPIO 翻转)
 */
bool test_pin_control_bitops(int fd) {
    LOG_TEST("2. 基于内核 BIT(nr) 宏的引脚级电平翻转测试");

    struct vgpio_pin_op pin_op{};

    // 1. 设置 Pin 5 为高电平
    pin_op.pin = 5;
    pin_op.val = 1;
    if (ioctl(fd, VGPIO_IOC_SET_PIN, &pin_op) < 0) {
        LOG_FAIL("拉高 Pin 5 失败");
        return false;
    }

    // 回读 Pin 5 状态
    pin_op.val = 0;
    ioctl(fd, VGPIO_IOC_GET_PIN, &pin_op);
    if (pin_op.val != 1) {
        LOG_FAIL("Pin 5 电平状态校验失败: 期望 1, 实际 " + std::to_string(pin_op.val));
        return false;
    }
    LOG_INFO("成功拉高 Pin 5，回读状态: HIGH");

    // 2. 同时操作多个引脚 (Pin 0, Pin 8, Pin 31)
    std::vector<uint32_t> test_pins = {0, 8, 31};
    for (uint32_t pin : test_pins) {
        pin_op.pin = pin;
        pin_op.val = 1;
        ioctl(fd, VGPIO_IOC_SET_PIN, &pin_op);
    }

    // 读取整块 DATA 寄存器验证各位
    struct vgpio_reg_op reg_op{};
    reg_op.offset = REG_DATA_OFFSET;
    ioctl(fd, VGPIO_IOC_READ_REG, &reg_op);

    uint32_t expected_mask = BIT(5) | BIT(0) | BIT(8) | BIT(31);
    if ((reg_op.value & expected_mask) != expected_mask) {
        LOG_FAIL("多引脚复合掩码校验失败: 期望 0x" + std::to_string(expected_mask) +
                 ", 实际 0x" + std::to_string(reg_op.value));
        return false;
    }
    LOG_INFO("多引脚原子置位通过，DATA 寄存器当前值: 0x" + std::to_string(reg_op.value));

    // 3. 将 Pin 5 拉低，验证其它引脚不受影响
    pin_op.pin = 5;
    pin_op.val = 0;
    ioctl(fd, VGPIO_IOC_SET_PIN, &pin_op);

    ioctl(fd, VGPIO_IOC_READ_REG, &reg_op);
    if (reg_op.value & BIT(5)) {
        LOG_FAIL("Pin 5 未成功清零！");
        return false;
    }
    if (!(reg_op.value & BIT(0)) || !(reg_op.value & BIT(31))) {
        LOG_FAIL("Pin 5 清零误伤了其它引脚位！");
        return false;
    }

    LOG_PASS("原子 SET/CLR 寄存器机制生效，引脚控制精准无误");
    return true;
}

/*
 * 测试用例 3: 基于 GENMASK(h, l) 的位段读-改-写 (Read-Modify-Write) 模式切换
 */
bool test_mode_switch_genmask(int fd) {
    LOG_TEST("3. 基于内核 GENMASK(3, 1) 的多位段模式修改测试");

    struct vgpio_reg_op reg_op{};
    reg_op.offset = REG_CTRL_OFFSET;
    ioctl(fd, VGPIO_IOC_READ_REG, &reg_op);
    uint32_t orig_ctrl = reg_op.value;

    // 将模式修改为 2 (二进制 0b010: 高速模式)
    uint32_t target_mode = 2;
    if (ioctl(fd, VGPIO_IOC_SET_MODE, &target_mode) < 0) {
        LOG_FAIL("设置工作模式失败");
        return false;
    }

    // 读取修改后的控制寄存器
    ioctl(fd, VGPIO_IOC_READ_REG, &reg_op);
    uint32_t new_ctrl = reg_op.value;

    // 验证模式位是否为 2
    uint32_t extracted_mode = (new_ctrl & CTRL_MODE_MASK) >> CTRL_MODE_SHIFT;
    if (extracted_mode != target_mode) {
        LOG_FAIL("模式字段与期望不符: 期望 " + std::to_string(target_mode) +
                 ", 提取值 " + std::to_string(extracted_mode));
        return false;
    }

    // 验证 Bit 0 (使能位) 没有被误改
    if ((new_ctrl & CTRL_ENABLE_BIT) != (orig_ctrl & CTRL_ENABLE_BIT)) {
        LOG_FAIL("GENMASK 字段更新破坏了邻近的使能位！");
        return false;
    }
    LOG_INFO("模式成功切换为 " + std::to_string(target_mode) +
             "，CTRL 寄存器位段准确更新且未污染邻近标志");

    LOG_PASS("GENMASK 范围掩码操作与读-改-写逻辑校验通过");
    return true;
}

/*
 * 测试用例 4: 标准文件 write / read 系统调用测试
 */
bool test_vfs_read_write(int fd) {
    LOG_TEST("4. 标准 VFS write/read 接口驱动联动测试");

    // 向设备写入 "1"，驱动应当自动拉高 Pin 0
    const char *cmd_high = "1";
    write(fd, cmd_high, 1);

    struct vgpio_pin_op pin_op{};
    pin_op.pin = 0;
    ioctl(fd, VGPIO_IOC_GET_PIN, &pin_op);
    if (pin_op.val != 1) {
        LOG_FAIL("写入 '1' 后 Pin 0 未能处于高电平");
        return false;
    }
    LOG_INFO("echo '1' 触发驱动硬件原子置位 Pin 0 成功");

    // 向设备写入 "0"，驱动应当自动拉低 Pin 0
    const char *cmd_low = "0";
    write(fd, cmd_low, 1);
    ioctl(fd, VGPIO_IOC_GET_PIN, &pin_op);
    if (pin_op.val != 0) {
        LOG_FAIL("写入 '0' 后 Pin 0 未能处于低电平");
        return false;
    }
    LOG_INFO("echo '0' 触发驱动硬件原子清零 Pin 0 成功");

    // 通过 read() 读取寄存器当前文本表示
    char buf[64] = {0};
    lseek(fd, 0, SEEK_SET);
    ssize_t n = read(fd, buf, sizeof(buf) - 1);
    if (n <= 0) {
        LOG_FAIL("read() 失败");
        return false;
    }
    LOG_INFO("从 /dev/vgpio_reg 读出引脚电平字串: " + std::string(buf));

    LOG_PASS("标准 VFS 文件读写接口与底层外设控制联动成功");
    return true;
}

/*
 * 测试用例 5: 硬件软复位 (Software Reset) 验证
 */
bool test_hardware_reset(int fd) {
    LOG_TEST("5. 硬件软复位功能测试 (VGPIO_IOC_RESET)");

    // 触发复位命令
    if (ioctl(fd, VGPIO_IOC_RESET) < 0) {
        LOG_FAIL("软复位失败");
        return false;
    }

    struct vgpio_reg_op op{};
    // 验证 DATA 寄存器被清空为 0
    op.offset = REG_DATA_OFFSET;
    ioctl(fd, VGPIO_IOC_READ_REG, &op);
    if (op.value != 0) {
        LOG_FAIL("复位后 DATA 寄存器非零: " + std::to_string(op.value));
        return false;
    }

    // 验证 CTRL 寄存器模式恢复为 0
    op.offset = REG_CTRL_OFFSET;
    ioctl(fd, VGPIO_IOC_READ_REG, &op);
    uint32_t mode = (op.value & CTRL_MODE_MASK) >> CTRL_MODE_SHIFT;
    if (mode != 0) {
        LOG_FAIL("复位后 MODE 未能清零: " + std::to_string(mode));
        return false;
    }

    LOG_PASS("软复位成功，外设寄存器已恢复为硬件初始上电状态");
    return true;
}

int main(int argc, char **argv) {
    std::string dev_path = "/dev/vgpio_reg";
    if (argc >= 2) {
        if (std::string(argv[1]) == "-h" || std::string(argv[1]) == "--help") {
            std::cout << "用法: " << argv[0] << " [设备节点路径]\n"
                      << "默认设备路径: /dev/vgpio_reg\n";
            return 0;
        }
        dev_path = argv[1];
    }

    std::cout << Colors::BOLD << "====================================================\n"
              << " 项目 2: 物理地址映射与寄存器外设控制 (vgpio_reg) 测试套件\n"
              << " 目标设备: " << dev_path << "\n"
              << "====================================================" << Colors::RESET << std::endl;

    if (access(dev_path.c_str(), F_OK) != 0) {
        LOG_FAIL("未找到设备节点: " + dev_path);
        std::cerr << Colors::YELLOW
                  << "提示: 请先加载驱动模块 (sudo insmod build/driver/ioremap_driver.ko)\n"
                  << "并且检查权限 (例如: sudo chmod 666 " << dev_path << ")\n"
                  << Colors::RESET;
        return 1;
    }

    ScopedFd dev(open(dev_path.c_str(), O_RDWR));
    if (!dev.isValid()) {
        LOG_FAIL("打开设备失败: " + std::string(strerror(errno)));
        return 1;
    }

    bool all_passed = true;
    all_passed &= test_register_access(dev.get());
    all_passed &= test_pin_control_bitops(dev.get());
    all_passed &= test_mode_switch_genmask(dev.get());
    all_passed &= test_vfs_read_write(dev.get());
    all_passed &= test_hardware_reset(dev.get());

    std::cout << "\n" << Colors::BOLD << "================ 测试总结 ================" << Colors::RESET << std::endl;
    if (all_passed) {
        std::cout << Colors::GREEN << Colors::BOLD << ">>> 所有 5 组寄存器控制测试全部通过！<<<" << Colors::RESET << std::endl;
        return 0;
    } else {
        std::cout << Colors::RED << Colors::BOLD << ">>> 测试失败，请查看 dmesg 内核日志排查。<<<" << Colors::RESET << std::endl;
        return 1;
    }
}
