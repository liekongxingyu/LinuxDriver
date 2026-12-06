#include <iostream>
#include <cstring>
#include <cstdint>
#include <cerrno>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>

#include "gpiod_switch.h"

namespace {
constexpr const char* kDevicePath = "/dev/gpiod_switch";

void print_separator(const char* title) {
    std::cout << "\n==================== " << title << " ====================\n";
}
} // namespace

int main() {
    std::cout << ">>> [Project 04] Pinctrl & GPIOD Switch Test Suite <<<\n";

    int fd = ::open(kDevicePath, O_RDWR);
    if (fd < 0) {
        std::cerr << "[FAIL] Failed to open " << kDevicePath
                  << ": " << std::strerror(errno) << '\n';
        return 1;
    }

    // 1. 开启 LED（设备树中配置为 GPIO_ACTIVE_HIGH -> 物理引脚拉高）
    print_separator("Test 1: Turn ON LED (GPIO_ACTIVE_HIGH)");
    gpiod_switch_ctrl led_on{ SWITCH_TARGET_LED, 1 };
    if (::ioctl(fd, GPIOD_SW_IOC_SET, &led_on) < 0) {
        std::cerr << "[FAIL] Failed to turn ON LED\n";
        ::close(fd);
        return 1;
    }

    // 2. 开启蜂鸣器（设备树中配置为 GPIO_ACTIVE_LOW -> 物理引脚自动拉低！）
    print_separator("Test 2: Turn ON Beeper (GPIO_ACTIVE_LOW)");
    gpiod_switch_ctrl beep_on{ SWITCH_TARGET_BEEP, 1 };
    if (::ioctl(fd, GPIOD_SW_IOC_SET, &beep_on) < 0) {
        std::cerr << "[FAIL] Failed to turn ON Beeper\n";
        ::close(fd);
        return 1;
    }

    gpiod_switch_status status{};
    ::ioctl(fd, GPIOD_SW_IOC_GET, &status);
    std::cout << "  Logical Status -> LED: " << status.led_logical
              << ", BEEP: " << status.beep_logical
              << ", Pinctrl: " << (status.pinctrl_active ? "default" : "sleep") << '\n';
    if (status.led_logical != 1 || status.beep_logical != 1) {
        std::cerr << "[FAIL] Logical state mismatch!\n";
        ::close(fd);
        return 1;
    }
    std::cout << "  [PASS] Both LED and Beeper turned ON logically.\n";

    // 3. 切换 pinctrl sleep/default 状态并关闭外设
    print_separator("Test 3: Pinctrl Sleep State & Turn OFF All");
    uint32_t sleep_mode = 1;
    ::ioctl(fd, GPIOD_SW_IOC_SLEEP, &sleep_mode);
    ::ioctl(fd, GPIOD_SW_IOC_GET, &status);
    std::cout << "  Switched pinctrl -> " << (status.pinctrl_active ? "default" : "sleep") << '\n';

    sleep_mode = 0;
    ::ioctl(fd, GPIOD_SW_IOC_SLEEP, &sleep_mode);

    gpiod_switch_ctrl led_off{ SWITCH_TARGET_LED, 0 };
    gpiod_switch_ctrl beep_off{ SWITCH_TARGET_BEEP, 0 };
    ::ioctl(fd, GPIOD_SW_IOC_SET, &led_off);
    ::ioctl(fd, GPIOD_SW_IOC_SET, &beep_off);

    ::ioctl(fd, GPIOD_SW_IOC_GET, &status);
    if (status.led_logical == 0 && status.beep_logical == 0 && status.pinctrl_active == 1) {
        std::cout << "  [PASS] All switches turned OFF cleanly and pinctrl restored to default.\n";
    } else {
        std::cerr << "  [FAIL] Unexpected state after turn off!\n";
        ::close(fd);
        return 1;
    }

    ::close(fd);
    std::cout << "\n>>> ALL PROJECT 04 TESTS PASSED! <<<\n";
    return 0;
}
