#include <iostream>
#include <thread>
#include <chrono>
#include <cstring>
#include <cstdint>
#include <cerrno>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>

#include "timer_driver.h"

namespace {
constexpr const char* kDevicePath = "/dev/ktimer_dev";

void print_separator(const char* title) {
    std::cout << "\n==================== " << title << " ====================\n";
}
} // namespace

int main() {
    std::cout << ">>> [Project 06] Dynamic & High-Resolution Kernel Timers Test <<<\n";

    int fd = ::open(kDevicePath, O_RDWR);
    if (fd < 0) {
        std::cerr << "[FAIL] Failed to open " << kDevicePath
                  << ": " << std::strerror(errno) << '\n';
        return 1;
    }

    // -------------------------------------------------------------------------
    // Test 1: 标准动态定时器 (timer_list) 周期翻转与运行时动态改周期
    // -------------------------------------------------------------------------
    print_separator("Test 1: Standard timer_list (50ms -> 20ms Dynamic Update)");
    ::ioctl(fd, TIMER_IOC_RESET_COUNTS, 0);

    uint32_t std_period = 50; // 50 ms
    ::ioctl(fd, TIMER_IOC_SET_STD_PERIOD, &std_period);

    uint32_t sel = TIMER_SEL_STD;
    ::ioctl(fd, TIMER_IOC_START, &sel);

    std::this_thread::sleep_for(std::chrono::milliseconds(350));

    timer_status st{};
    ::ioctl(fd, TIMER_IOC_GET_STATUS, &st);
    std::cout << "  [50ms x 350ms] ticks=" << st.std_tick_count
              << ", led_level=" << st.led_level << '\n';
    if (st.std_tick_count < 4) {
        std::cerr << "  [FAIL] Standard timer ticks too low!\n";
        ::close(fd);
        return 1;
    }

    // 运行时不停机，直接动态改周期为 20ms
    ::ioctl(fd, TIMER_IOC_RESET_COUNTS, 0);
    std_period = 20;
    ::ioctl(fd, TIMER_IOC_SET_STD_PERIOD, &std_period);
    std::this_thread::sleep_for(std::chrono::milliseconds(250));

    ::ioctl(fd, TIMER_IOC_GET_STATUS, &st);
    std::cout << "  [20ms x 250ms] ticks=" << st.std_tick_count
              << ", period=" << st.std_period_ms << " ms\n";
    if (st.std_tick_count < 8) {
        std::cerr << "  [FAIL] Dynamic period update did not speed up timer!\n";
        ::close(fd);
        return 1;
    }

    ::ioctl(fd, TIMER_IOC_STOP, &sel);
    std::cout << "  [PASS] timer_list periodic toggle & dynamic period change verified.\n";

    // -------------------------------------------------------------------------
    // Test 2: 高精度定时器 (hrtimer) 微秒级定时压测
    // -------------------------------------------------------------------------
    print_separator("Test 2: High-Resolution hrtimer (500 us = 0.5 ms)");
    ::ioctl(fd, TIMER_IOC_RESET_COUNTS, 0);

    uint32_t hr_period_us = 500; // 500 us
    ::ioctl(fd, TIMER_IOC_SET_HR_PERIOD, &hr_period_us);

    sel = TIMER_SEL_HR;
    ::ioctl(fd, TIMER_IOC_START, &sel);

    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    ::ioctl(fd, TIMER_IOC_GET_STATUS, &st);
    std::cout << "  [500us x 100ms] hr_ticks=" << st.hr_tick_count
              << ", last_delta=" << st.hr_last_delta_ns << " ns ("
              << (st.hr_last_delta_ns / 1000.0) << " us)\n";
    if (st.hr_tick_count < 80) {
        std::cerr << "  [FAIL] hrtimer ticks too low!\n";
        ::close(fd);
        return 1;
    }

    ::ioctl(fd, TIMER_IOC_STOP, &sel);

    // 验证停止后不再继续计数
    ::ioctl(fd, TIMER_IOC_GET_STATUS, &st);
    uint64_t ticks_after_stop = st.hr_tick_count;
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    ::ioctl(fd, TIMER_IOC_GET_STATUS, &st);

    if (st.hr_running == 0 && st.hr_tick_count == ticks_after_stop) {
        std::cout << "  [PASS] hrtimer stopped cleanly with zero residual ticks.\n";
    } else {
        std::cerr << "  [FAIL] hrtimer continued ticking after stop!\n";
        ::close(fd);
        return 1;
    }

    ::close(fd);
    std::cout << "\n>>> ALL PROJECT 06 TESTS PASSED! <<<\n";
    return 0;
}
