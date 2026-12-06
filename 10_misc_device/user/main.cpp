#include <iostream>
#include <cstring>
#include <cstdint>
#include <cerrno>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <sys/ioctl.h>

#include "misc_beeper_driver.h"

namespace {
constexpr const char* kDevicePath = "/dev/misc_beeper";

void print_separator(const char* title) {
    std::cout << "\n==================== " << title << " ====================\n";
}
} // namespace

int main() {
    std::cout << ">>> [Project 10] Misc Device (Major=10) Test <<<\n";

    // 1. 校验设备节点主设备号是否为 10
    print_separator("Test 1: Verify Major Device Number == 10");
    struct stat dev_st{};
    if (::stat(kDevicePath, &dev_st) < 0) {
        std::cerr << "[FAIL] stat(" << kDevicePath << ") failed: " << std::strerror(errno) << '\n';
        return 1;
    }

    unsigned int maj = major(dev_st.st_rdev);
    unsigned int min = minor(dev_st.st_rdev);
    std::cout << "  Node: " << kDevicePath << " (Major=" << maj << ", Minor=" << min << ")\n";
    if (!S_ISCHR(dev_st.st_mode) || maj != 10) {
        std::cerr << "  [FAIL] Expected character device with Major=10!\n";
        return 1;
    }
    std::cout << "  [PASS] Confirmed misc device registered under Major 10!\n";

    // 2. 打开设备并测试 write/read
    print_separator("Test 2: Read & Write Control");
    int fd = ::open(kDevicePath, O_RDWR);
    if (fd < 0) {
        std::cerr << "[FAIL] open failed: " << std::strerror(errno) << '\n';
        return 1;
    }

    ::write(fd, "1", 1);
    char rbuf[128]{};
    ::lseek(fd, 0, SEEK_SET);
    ssize_t n = ::read(fd, rbuf, sizeof(rbuf) - 1);
    std::cout << "  After write('1') -> " << (n > 0 ? rbuf : "");
    if (n <= 0 || std::string(rbuf).find("BEEPER=ON") == std::string::npos) {
        std::cerr << "  [FAIL] Expected BEEPER=ON!\n";
        ::close(fd);
        return 1;
    }

    // 3. 测试 IOCTL 调频与开关
    print_separator("Test 3: IOCTL Frequency & Toggle Control");
    uint32_t new_freq = 4400;
    ::ioctl(fd, MISC_BEEP_IOC_SET_FREQ, &new_freq);
    ::ioctl(fd, MISC_BEEP_IOC_OFF, 0);

    misc_beeper_status st{};
    ::ioctl(fd, MISC_BEEP_IOC_GET_STAT, &st);
    std::cout << "  Status -> enabled=" << st.enabled
              << ", freq=" << st.freq_hz << "Hz"
              << ", toggles=" << st.toggle_count << '\n';

    if (st.enabled == 0 && st.freq_hz == 4400 && st.toggle_count >= 2) {
        std::cout << "  [PASS] Misc device write/read/ioctl all verified!\n";
    } else {
        std::cerr << "  [FAIL] Unexpected status!\n";
        ::close(fd);
        return 1;
    }

    ::close(fd);
    std::cout << "\n>>> ALL PROJECT 10 TESTS PASSED! <<<\n";
    return 0;
}
