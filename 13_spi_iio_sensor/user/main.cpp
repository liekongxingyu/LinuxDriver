#include <iostream>
#include <fstream>
#include <iomanip>
#include <string>
#include <dirent.h>
#include <cstring>

namespace {
std::string read_file_line(const std::string& path) {
    std::ifstream ifs(path);
    std::string s;
    if (ifs.is_open()) std::getline(ifs, s);
    return s;
}

std::string find_iio_device(const std::string& target_name) {
    DIR* dir = ::opendir("/sys/bus/iio/devices");
    if (!dir) return "";
    std::string found;
    struct dirent* ent;
    while ((ent = ::readdir(dir)) != nullptr) {
        if (std::strncmp(ent->d_name, "iio:device", 10) != 0) continue;
        std::string base = std::string("/sys/bus/iio/devices/") + ent->d_name;
        if (read_file_line(base + "/name") == target_name) {
            found = base;
            break;
        }
    }
    ::closedir(dir);
    return found;
}
} // namespace

int main() {
    std::cout << ">>> [Project 13] SPI Bus & IIO 3-Axis IMU Sensor Test <<<\n";

    std::string iio_dir = find_iio_device("lekong_imu");
    if (iio_dir.empty()) {
        std::cerr << "[FAIL] IIO device 'lekong_imu' not found under /sys/bus/iio/devices/\n";
        return 1;
    }
    std::cout << "  Found IIO Device: " << iio_dir << '\n';

    double scale = std::stod(read_file_line(iio_dir + "/in_accel_scale"));
    int x = std::stoi(read_file_line(iio_dir + "/in_accel_x_raw"));
    int y = std::stoi(read_file_line(iio_dir + "/in_accel_y_raw"));
    int z = std::stoi(read_file_line(iio_dir + "/in_accel_z_raw"));

    std::cout << std::fixed << std::setprecision(4)
              << "  Scale: " << scale << " m/s^2 per LSB\n"
              << "  Raw  : X=" << x << ", Y=" << y << ", Z=" << z << '\n'
              << "  Phys : X=" << (x * scale) << " m/s^2, Y=" << (y * scale)
              << " m/s^2, Z=" << (z * scale) << " m/s^2\n";

    if (z > 15000 && scale > 0.0) {
        std::cout << "\n>>> ALL PROJECT 13 TESTS PASSED! <<<\n";
        return 0;
    }
    std::cerr << "[FAIL] Unexpected IIO sensor readings!\n";
    return 1;
}
