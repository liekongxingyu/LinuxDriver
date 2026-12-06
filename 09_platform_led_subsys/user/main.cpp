#include <iostream>
#include <fstream>
#include <string>
#include <thread>
#include <chrono>
#include <set>

namespace {
const std::string kLedSysfsDir = "/sys/class/leds/lekong:green:status";

std::string read_sysfs(const std::string& file) {
    std::ifstream ifs(kLedSysfsDir + "/" + file);
    std::string content;
    if (ifs.is_open()) {
        std::getline(ifs, content);
    }
    return content;
}

bool write_sysfs(const std::string& file, const std::string& value) {
    std::ofstream ofs(kLedSysfsDir + "/" + file);
    if (!ofs.is_open()) {
        std::cerr << "  [FAIL] Cannot open " << kLedSysfsDir << "/" << file << '\n';
        return false;
    }
    ofs << value;
    ofs.flush();
    return ofs.good();
}

void print_separator(const char* title) {
    std::cout << "\n==================== " << title << " ====================\n";
}
} // namespace

int main() {
    std::cout << ">>> [Project 09] Platform Bus & Linux LED Subsystem Test <<<\n";

    // 1. 验证 sysfs 节点及设备树默认属性 (max_brightness, default-trigger=heartbeat)
    print_separator("Test 1: Inspect Sysfs Node & Heartbeat Trigger");
    std::string max_b = read_sysfs("max_brightness");
    std::string trig  = read_sysfs("trigger");
    std::cout << "  max_brightness : " << max_b << '\n';
    std::cout << "  trigger        : " << trig << '\n';

    if (max_b != "255" || trig.find("[heartbeat]") == std::string::npos) {
        std::cerr << "  [FAIL] Expected max_brightness=255 and active [heartbeat] trigger!\n";
        return 1;
    }

    // 观察 heartbeat 触发器自动闪烁（采样 800ms，应当能看到 0 与 255 交替变化）
    std::set<std::string> observed;
    for (int i = 0; i < 16; ++i) {
        observed.insert(read_sysfs("brightness"));
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    std::cout << "  Heartbeat observed brightness values:";
    for (const auto& v : observed) std::cout << " " << v;
    std::cout << '\n';
    if (observed.size() < 2) {
        std::cerr << "  [FAIL] Heartbeat trigger did not toggle LED brightness!\n";
        return 1;
    }
    std::cout << "  [PASS] Standard LED sysfs & heartbeat trigger verified!\n";

    // 2. 切换触发器为 none，测试手动亮度写入与回读
    print_separator("Test 2: Manual Brightness Control via Sysfs");
    if (!write_sysfs("trigger", "none")) return 1;

    for (const char* val : {"255", "128", "0"}) {
        if (!write_sysfs("brightness", val)) return 1;
        std::string rb = read_sysfs("brightness");
        std::cout << "  Wrote " << val << " -> Read back: " << rb << '\n';
        if (rb != val) {
            std::cerr << "  [FAIL] Brightness readback mismatch!\n";
            return 1;
        }
    }
    std::cout << "  [PASS] Manual sysfs brightness read/write verified!\n";

    // 3. 恢复 heartbeat 触发器
    write_sysfs("trigger", "heartbeat");
    std::cout << "\n>>> ALL PROJECT 09 TESTS PASSED! <<<\n";
    return 0;
}
