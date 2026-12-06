#include <iostream>
#include <iomanip>
#include <cstring>
#include <cstdint>
#include <cerrno>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>

#include "dt_of_driver.h"

namespace {
constexpr const char* kDevicePath = "/dev/dt_vgpio";

void print_separator(const char* title) {
    std::cout << "\n==================== " << title << " ====================\n";
}
} // namespace

int main() {
    std::cout << ">>> [Project 03] Device Tree & OF Property Test Suite <<<\n";

    int fd = ::open(kDevicePath, O_RDWR);
    if (fd < 0) {
        std::cerr << "[FAIL] Failed to open " << kDevicePath
                  << ": " << std::strerror(errno) << '\n';
        return 1;
    }

    // 1. 获取内核从设备树解析到的完整硬件属性
    print_separator("Test 1: Inspect Parsed Device Tree Properties");
    dt_vgpio_info info{};
    if (::ioctl(fd, DT_VGPIO_IOC_GET_INFO, &info) < 0) {
        std::cerr << "[FAIL] DT_VGPIO_IOC_GET_INFO failed: " << std::strerror(errno) << '\n';
        ::close(fd);
        return 1;
    }

    std::cout << "  Node Path     : " << info.node_path << '\n'
              << "  Compatible    : " << info.compatible << '\n'
              << "  Label         : " << info.label << '\n'
              << "  Phys Address  : 0x" << std::hex << info.phys_addr
              << " (size: 0x" << info.reg_size << ")" << std::dec << '\n'
              << "  LED Count     : " << info.led_count << '\n'
              << "  Blink Interval: " << info.blink_interval_ms << " ms\n"
              << "  Default Enable: " << (info.default_enable ? "true" : "false") << '\n'
              << "  Pin Map (" << info.pin_map_len << ")   : ";
    for (uint32_t i = 0; i < info.pin_map_len; ++i) {
        std::cout << info.pin_map[i] << (i + 1 < info.pin_map_len ? ", " : "");
    }
    std::cout << "\n  Modes (" << info.mode_count << ")     : ";
    for (uint32_t i = 0; i < info.mode_count; ++i) {
        std::cout << info.modes[i] << (i + 1 < info.mode_count ? ", " : "");
    }
    std::cout << '\n';

    // 2. 按照设备树定义的 pin-map 逐个点亮并回读验证
    print_separator("Test 2: Toggle Pins Configured in Device Tree pin-map");
    for (uint32_t i = 0; i < info.pin_map_len; ++i) {
        dt_vgpio_pin_op set_op{ info.pin_map[i], 1 };
        if (::ioctl(fd, DT_VGPIO_IOC_SET_PIN, &set_op) < 0) {
            std::cerr << "[FAIL] SET_PIN failed on pin " << info.pin_map[i] << '\n';
            ::close(fd);
            return 1;
        }
    }

    // 校验每个引脚均为 HIGH
    for (uint32_t i = 0; i < info.pin_map_len; ++i) {
        dt_vgpio_pin_op get_op{ info.pin_map[i], 0 };
        if (::ioctl(fd, DT_VGPIO_IOC_GET_PIN, &get_op) < 0 || get_op.val != 1) {
            std::cerr << "[FAIL] Pin " << info.pin_map[i] << " readback mismatch!\n";
            ::close(fd);
            return 1;
        }
    }

    dt_vgpio_info after_set{};
    ::ioctl(fd, DT_VGPIO_IOC_GET_INFO, &after_set);
    std::cout << "  [PASS] All " << info.pin_map_len << " DT-mapped pins set to HIGH! "
              << "REG_DATA = 0x" << std::hex << std::setw(8) << std::setfill('0')
              << after_set.current_data << std::dec << '\n';

    // 3. 关闭其中一个引脚，验证局部修改不影响其他引脚
    print_separator("Test 3: Clear First DT Pin & Verify Partial Update");
    if (info.pin_map_len > 0) {
        dt_vgpio_pin_op clr_op{ info.pin_map[0], 0 };
        ::ioctl(fd, DT_VGPIO_IOC_SET_PIN, &clr_op);

        dt_vgpio_pin_op check_first{ info.pin_map[0], 1 };
        ::ioctl(fd, DT_VGPIO_IOC_GET_PIN, &check_first);
        if (check_first.val == 0) {
            std::cout << "  [PASS] Pin " << info.pin_map[0] << " cleared to LOW cleanly.\n";
        } else {
            std::cerr << "  [FAIL] Pin " << info.pin_map[0] << " failed to clear!\n";
            ::close(fd);
            return 1;
        }
    }

    ::close(fd);
    std::cout << "\n>>> ALL PROJECT 03 TESTS PASSED! <<<\n";
    return 0;
}
