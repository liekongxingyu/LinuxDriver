#include <iostream>
#include <thread>
#include <chrono>
#include <cstring>
#include <cstdint>
#include <cerrno>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>

#include "irq_key_driver.h"

namespace {
constexpr const char* kDevicePath = "/dev/irq_key";

void print_separator(const char* title) {
    std::cout << "\n==================== " << title << " ====================\n";
}
} // namespace

int main() {
    std::cout << ">>> [Project 07] Hardware IRQ, Debounce Timer & Workqueue Test <<<\n";

    int fd = ::open(kDevicePath, O_RDWR);
    if (fd < 0) {
        std::cerr << "[FAIL] Failed to open " << kDevicePath
                  << ": " << std::strerror(errno) << '\n';
        return 1;
    }

    ::ioctl(fd, IRQ_KEY_IOC_RESET_STATS, 0);

    // -------------------------------------------------------------------------
    // Test 1: 注入 5 次连续机械抖动 (每次间隔 2ms < 30ms 消抖窗口)
    //         预期结果: 上半部收到 5 次硬件中断，消抖+工作队列合并为 1 次有效按键！
    // -------------------------------------------------------------------------
    print_separator("Test 1: 5x Mechanical Bounce -> Debounce -> 1x Valid Press");
    uint32_t bounces = 5;
    if (::ioctl(fd, IRQ_KEY_IOC_SIM_BOUNCE, &bounces) < 0) {
        std::cerr << "[FAIL] Failed to inject GIC bounce IRQs: " << std::strerror(errno) << '\n';
        ::close(fd);
        return 1;
    }

    // 等待消抖窗口 (30ms) + 工作队列下半部 (5ms) 完成
    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    irq_key_stats st{};
    ::ioctl(fd, IRQ_KEY_IOC_GET_STATS, &st);
    std::cout << "  Linux IRQ       : " << st.linux_irq << '\n'
              << "  Debounce Window : " << st.debounce_ms << " ms\n"
              << "  Raw Hard IRQs   : " << st.raw_irq_count << '\n'
              << "  Valid Presses   : " << st.valid_press_count << '\n'
              << "  Bottom-Half Thr : " << st.last_worker << '\n';

    if (st.raw_irq_count == 5 && st.valid_press_count == 1) {
        std::cout << "  [PASS] 5 hardware IRQs debounced cleanly into 1 workqueue event!\n";
    } else {
        std::cerr << "  [FAIL] Expected raw=5, valid=1!\n";
        ::close(fd);
        return 1;
    }

    // -------------------------------------------------------------------------
    // Test 2: 两次独立按键（中间间隔 80ms > 30ms 消抖窗口），每次抖动 3 下
    // -------------------------------------------------------------------------
    print_separator("Test 2: Second Separate Key Press (3x Bounce)");
    bounces = 3;
    ::ioctl(fd, IRQ_KEY_IOC_SIM_BOUNCE, &bounces);
    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    ::ioctl(fd, IRQ_KEY_IOC_GET_STATS, &st);
    std::cout << "  Raw Hard IRQs   : " << st.raw_irq_count << " (expected 8)\n"
              << "  Valid Presses   : " << st.valid_press_count << " (expected 2)\n";

    if (st.raw_irq_count == 8 && st.valid_press_count == 2) {
        std::cout << "  [PASS] Second independent key press recognized accurately!\n";
    } else {
        std::cerr << "  [FAIL] Expected raw=8, valid=2!\n";
        ::close(fd);
        return 1;
    }

    ::close(fd);
    std::cout << "\n>>> ALL PROJECT 07 TESTS PASSED! <<<\n";
    return 0;
}
