#include <iostream>
#include <fstream>
#include <iomanip>
#include <string>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/ioctl.h>
#include <linux/rtc.h>

namespace {
bool path_exists(const std::string& p) {
    struct stat st{};
    return ::stat(p.c_str(), &st) == 0;
}

std::string read_line(const std::string& p) {
    std::ifstream ifs(p);
    std::string s;
    if (ifs.is_open()) std::getline(ifs, s);
    return s;
}
} // namespace

int main() {
    std::cout << ">>> [Project 17] ARM BSP Full-Peripheral Integration Diagnostics <<<\n\n";

    int passed = 0;
    int total = 0;

    // 1. Device Tree Board Model
    total++;
    std::string model = read_line("/sys/firmware/devicetree/base/model");
    std::cout << "[1] Board Model (DT) : " << (model.empty() ? "N/A" : model) << '\n';
    if (!model.empty()) passed++;

    // 2. UART (PL011)
    total++;
    bool uart_ok = path_exists("/dev/ttyAMA0");
    std::cout << "[2] UART (PL011)     : " << (uart_ok ? "READY (/dev/ttyAMA0)" : "MISSING") << '\n';
    if (uart_ok) passed++;

    // 3. RTC (PL031) via RTC_RD_TIME ioctl
    total++;
    int rtc_fd = ::open("/dev/rtc0", O_RDONLY);
    if (rtc_fd >= 0) {
        struct rtc_time tm{};
        if (::ioctl(rtc_fd, RTC_RD_TIME, &tm) == 0) {
            std::cout << "[3] RTC (PL031)      : READY ("
                      << (tm.tm_year + 1900) << "-"
                      << std::setw(2) << std::setfill('0') << (tm.tm_mon + 1) << "-"
                      << std::setw(2) << std::setfill('0') << tm.tm_mday << " "
                      << std::setw(2) << std::setfill('0') << tm.tm_hour << ":"
                      << std::setw(2) << std::setfill('0') << tm.tm_min << ":"
                      << std::setw(2) << std::setfill('0') << tm.tm_sec << " UTC)\n";
            passed++;
        } else {
            std::cout << "[3] RTC (PL031)      : IOCTL FAILED\n";
        }
        ::close(rtc_fd);
    } else {
        std::cout << "[3] RTC (PL031)      : MISSING\n";
    }

    // 4. Display (DRM/KMS Framework)
    total++;
    bool drm_ok = path_exists("/sys/class/drm");
    std::cout << "[4] Display (DRM)    : " << (drm_ok ? "READY (/sys/class/drm)" : "MISSING") << '\n';
    if (drm_ok) passed++;

    // 5. Audio (ALSA PL041)
    total++;
    std::string alsa = read_line("/proc/asound/cards");
    bool alsa_ok = !alsa.empty();
    std::cout << "[5] Audio (ALSA)     : " << (alsa_ok ? alsa : "MISSING") << '\n';
    if (alsa_ok) passed++;

    // 6. Ethernet (SMSC911x)
    total++;
    std::string mac = read_line("/sys/class/net/eth0/address");
    bool eth_ok = !mac.empty();
    std::cout << "[6] Ethernet (eth0)  : " << (eth_ok ? ("READY (MAC " + mac + ")") : "MISSING") << '\n';
    if (eth_ok) passed++;

    // 7. SPI & IIO Bus Frameworks
    total++;
    bool bus_ok = path_exists("/sys/bus/spi") && path_exists("/sys/bus/iio") && path_exists("/sys/bus/i2c");
    std::cout << "[7] I2C / SPI / IIO  : " << (bus_ok ? "ALL BUS FRAMEWORKS ENABLED" : "INCOMPLETE") << '\n';
    if (bus_ok) passed++;

    std::cout << "\n>>> BSP Diagnostics Summary: " << passed << "/" << total << " subsystems verified! <<<\n";
    if (passed == total) {
        std::cout << ">>> ALL PROJECT 17 BSP CHECKS PASSED! <<<\n";
        return 0;
    }
    return 1;
}
