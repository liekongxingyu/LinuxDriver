#include <iostream>
#include <fstream>
#include <string>
#include <cstring>
#include <fcntl.h>
#include <unistd.h>
#include <dirent.h>
#include <sys/ioctl.h>
#include <linux/input.h>

namespace {
constexpr const char* kTargetName = "Lekong Capacitive Touchscreen";
constexpr const char* kTouchInject = "/sys/kernel/vtouch_sim/touch";

std::string find_touch_event_dev() {
    DIR* dir = ::opendir("/dev/input");
    if (!dir) return "";
    std::string found;
    struct dirent* ent;
    while ((ent = ::readdir(dir)) != nullptr) {
        if (std::strncmp(ent->d_name, "event", 5) != 0) continue;
        std::string p = std::string("/dev/input/") + ent->d_name;
        int fd = ::open(p.c_str(), O_RDONLY);
        if (fd >= 0) {
            char name[128]{};
            if (::ioctl(fd, EVIOCGNAME(sizeof(name)), name) >= 0 && std::string(name) == kTargetName) {
                found = p;
                ::close(fd);
                break;
            }
            ::close(fd);
        }
    }
    ::closedir(dir);
    return found;
}

bool inject_touch(int slot, int active, int x, int y) {
    std::ofstream ofs(kTouchInject);
    if (!ofs.is_open()) return false;
    ofs << slot << " " << active << " " << x << " " << y << '\n';
    ofs.flush();
    return ofs.good();
}
} // namespace

int main() {
    std::cout << ">>> [Project 14] Multi-Touch Type-B Touchscreen Test <<<\n";

    std::string path = find_touch_event_dev();
    if (path.empty()) {
        std::cerr << "[FAIL] Touchscreen device not found!\n";
        return 1;
    }
    std::cout << "  Found Touch Device: " << path << '\n';

    int fd = ::open(path.c_str(), O_RDONLY | O_NONBLOCK);
    if (fd < 0) return 1;

    // 模拟双指按下: Slot 0 @ (120, 240), Slot 1 @ (600, 360)
    inject_touch(0, 1, 120, 240);
    inject_touch(1, 1, 600, 360);
    usleep(20000);

    bool saw_x1 = false, saw_y1 = false, saw_x2 = false, saw_y2 = false, saw_slot1 = false;
    struct input_event ev{};
    while (::read(fd, &ev, sizeof(ev)) == sizeof(ev)) {
        if (ev.type == EV_ABS) {
            if (ev.code == ABS_MT_SLOT && ev.value == 1) saw_slot1 = true;
            if (ev.code == ABS_MT_POSITION_X && ev.value == 120) saw_x1 = true;
            if (ev.code == ABS_MT_POSITION_Y && ev.value == 240) saw_y1 = true;
            if (ev.code == ABS_MT_POSITION_X && ev.value == 600) saw_x2 = true;
            if (ev.code == ABS_MT_POSITION_Y && ev.value == 360) saw_y2 = true;
        }
    }

    // 抬起两根手指
    inject_touch(0, 0, 0, 0);
    inject_touch(1, 0, 0, 0);
    ::close(fd);

    std::cout << "  Finger 0 (120,240): " << (saw_x1 && saw_y1 ? "OK" : "FAIL")
              << " | Finger 1 Slot1 (600,360): " << (saw_slot1 && saw_x2 && saw_y2 ? "OK" : "FAIL") << '\n';

    if (saw_x1 && saw_y1 && saw_slot1 && saw_x2 && saw_y2) {
        std::cout << "\n>>> ALL PROJECT 14 TESTS PASSED! <<<\n";
        return 0;
    }
    return 1;
}
