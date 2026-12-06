#include <cerrno>
#include <cstdint>
#include <cstring>
#include <fcntl.h>
#include <iomanip>
#include <iostream>
#include <sys/ioctl.h>
#include <unistd.h>

#include "i2c_sensor_driver.h"

namespace {
constexpr const char *kDevicePath = "/dev/i2c_sensor";
} // namespace

int main() {
  std::cout << ">>> [Project 12] I2C Sensor Driver & Regmap Test <<<\n";

  int fd = ::open(kDevicePath, O_RDWR);
  if (fd < 0) {
    std::cerr << "[FAIL] Failed to open " << kDevicePath << ": "
              << std::strerror(errno) << '\n';
    return 1;
  }

  // 1. 连续采集 3 次，观察 volatile 温湿度数据动态变化，以及非易失 ChipID
  // (0xA5)
  i2c_sensor_data prev{};
  for (int i = 1; i <= 3; ++i) {
    i2c_sensor_data data{};
    if (::ioctl(fd, I2C_SENSOR_IOC_READ, &data) < 0) {
      std::cerr << "[FAIL] IOCTL READ failed\n";
      ::close(fd);
      return 1;
    }

    std::cout << "  Sample #" << i << " -> ChipID=0x" << std::hex
              << data.chip_id << std::dec << ", Ctrl=" << data.ctrl_mode
              << ", Temp=" << std::fixed << std::setprecision(2)
              << (data.temp_centi_c / 100.0) << " C"
              << ", Humi=" << (data.humi_centi_pct / 100.0) << " %\n";

    if (data.chip_id != SENSOR_CHIP_ID_VAL || data.ctrl_mode != 0x01) {
      std::cerr << "[FAIL] Unexpected ChipID or CtrlMode!\n";
      ::close(fd);
      return 1;
    }
    if (i > 1 && data.temp_centi_c <= prev.temp_centi_c) {
      std::cerr << "[FAIL] Volatile sensor reading did not update!\n";
      ::close(fd);
      return 1;
    }
    prev = data;
  }

  // 2. 切换至休眠模式 (Ctrl=0x00)，验证连续读不再变化
  uint32_t sleep_ctrl = 0x00;
  ::ioctl(fd, I2C_SENSOR_IOC_SET_CTRL, &sleep_ctrl);
  i2c_sensor_data s1{}, s2{};
  ::ioctl(fd, I2C_SENSOR_IOC_READ, &s1);
  ::ioctl(fd, I2C_SENSOR_IOC_READ, &s2);
  if (s1.ctrl_mode == 0 && s1.temp_centi_c == s2.temp_centi_c) {
    std::cout
        << "  [PASS] Sleep mode (ctrl=0x00) froze sampling as expected!\n";
  } else {
    std::cerr << "  [FAIL] Sleep mode did not freeze sampling!\n";
    ::close(fd);
    return 1;
  }

  // 恢复正常采集
  uint32_t active_ctrl = 0x01;
  ::ioctl(fd, I2C_SENSOR_IOC_SET_CTRL, &active_ctrl);

  ::close(fd);
  std::cout << "\n>>> ALL PROJECT 12 TESTS PASSED! <<<\n";
  return 0;
}
