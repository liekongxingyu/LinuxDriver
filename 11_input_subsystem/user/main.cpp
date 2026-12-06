#include <iostream>
#include <fstream>
#include <string>
#include <vector>
#include <cstring>
#include <cerrno>
#include <fcntl.h>
#include <unistd.h>
#include <dirent.h>
#include <sys/ioctl.h>
#include <linux/input.h>

namespace {
constexpr const char* kTargetName = "Lekong Virtual Keypad";
constexpr const char* kInjectPath = "/sys/kernel/vkey_sim/inject";

std::string find_input_event_device() {
    DIR* dir = ::opendir("/dev/input");
    if (!dir) return "";

    std::string found;
    struct dirent* ent;
    while ((ent = ::readdir(dir)) != nullptr) {
        if (std::strncmp(ent->d_name, "event", 5) != 0)
            continue;

        std::string path = std::string("/dev/input/") + ent->d_name;
        int fd = ::open(path.c_str(), O_RDONLY);
        if (fd >= 0) {
            char name[128]{};
            if (::ioctl(fd, EVIOCGNAME(sizeof(name)), name) >= 0) {
                if (std::string(name) == kTargetName) {
                    found = path;
                    ::close(fd);
                    break;
                }
            }
            ::close(fd);
        }
    }
    ::closedir(dir);
    return found;
}

bool inject_key(unsigned int code, int value) {
    std::ofstream ofs(kInjectPath);
    if (!ofs.is_open()) {
        std::cerr << "[FAIL] Cannot open " << kInjectPath << '\n';
        return false;
    }
    ofs << code << " " << value << '\n';
    ofs.flush();
    return ofs.good();
}
} // namespace

int main() {
    std::cout << ">>> [Project 11] Linux Input Subsystem (/dev/input/eventX) Test <<<\n";

    std::string dev_path = find_input_event_device();
    if (dev_path.empty()) {
        std::cerr << "[FAIL] Could not find input device '" << kTargetName << "' under /dev/input/\n";
        return 1;
    }
    std::cout << "  Found Input Device: " << dev_path << " (" << kTargetName << ")\n";

    int fd = ::open(dev_path.c_str(), O_RDONLY);
    if (fd < 0) {
        std::cerr << "[FAIL] Failed to open " << dev_path << ": " << std::strerror(errno) << '\n';
        return 1;
    }

    // 模拟按下 & 松开 KEY_ENTER (28) 以及 KEY_SPACE (57)
    struct Expected {
        unsigned int code;
        int value;
        const char* label;
    };
    const std::vector<Expected> seq = {
        { KEY_ENTER, 1, "KEY_ENTER Press" },
        { KEY_ENTER, 0, "KEY_ENTER Release" },
        { KEY_SPACE, 1, "KEY_SPACE Press" },
        { KEY_SPACE, 0, "KEY_SPACE Release" },
    };

    for (const auto& item : seq) {
        if (!inject_key(item.code, item.value)) {
            ::close(fd);
            return 1;
        }

        // 每次 input_report_key + input_sync 会产生 2 个标准 input_event (EV_KEY + EV_SYN)
        struct input_event evs[2]{};
        ssize_t n = ::read(fd, evs, sizeof(evs));
        if (n != sizeof(evs)) {
            std::cerr << "[FAIL] Expected 2 input_event packets, read bytes=" << n << '\n';
            ::close(fd);
            return 1;
        }

        std::cout << "  [EVENT] " << item.label
                  << " -> type=" << evs[0].type << " (EV_KEY), code=" << evs[0].code
                  << ", value=" << evs[0].value
                  << " | sync type=" << evs[1].type << " (EV_SYN)\n";

        if (evs[0].type != EV_KEY || evs[0].code != item.code || evs[0].value != item.value ||
            evs[1].type != EV_SYN || evs[1].code != SYN_REPORT) {
            std::cerr << "  [FAIL] Event payload mismatch!\n";
            ::close(fd);
            return 1;
        }
    }

    ::close(fd);
    std::cout << "\n>>> ALL PROJECT 11 TESTS PASSED! <<<\n";
    return 0;
}
