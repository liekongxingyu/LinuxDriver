#include <iostream>
#include <string>
#include <vector>
#include <thread>
#include <chrono>
#include <cstring>
#include <cassert>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <sys/wait.h>

#include "../driver/modern_cdev.h"

namespace Colors {
    const char *RESET   = "\033[0m";
    const char *RED     = "\033[31m";
    const char *GREEN   = "\033[32m";
    const char *YELLOW  = "\033[33m";
    const char *BLUE    = "\033[34m";
    const char *CYAN    = "\033[36m";
    const char *BOLD    = "\033[1m";
}

#define LOG_INFO(msg)  std::cout << Colors::BLUE  << "[INFO]  " << Colors::RESET << msg << std::endl
#define LOG_PASS(msg)  std::cout << Colors::GREEN << "[PASS]  " << Colors::RESET << msg << std::endl
#define LOG_FAIL(msg)  std::cerr << Colors::RED   << "[FAIL]  " << Colors::RESET << msg << std::endl
#define LOG_TEST(msg)  std::cout << Colors::CYAN  << "\n=== [TEST] " << msg << " ===" << Colors::RESET << std::endl

/*
 * RAII 模式封装文件描述符
 */
class ScopedFd {
public:
    explicit ScopedFd(int fd = -1) : fd_(fd) {}
    ~ScopedFd() {
        if (fd_ >= 0) {
            ::close(fd_);
        }
    }

    ScopedFd(const ScopedFd &) = delete;
    ScopedFd &operator=(const ScopedFd &) = delete;

    ScopedFd(ScopedFd &&other) noexcept : fd_(other.fd_) {
        other.fd_ = -1;
    }

    ScopedFd &operator=(ScopedFd &&other) noexcept {
        if (this != &other) {
            if (fd_ >= 0) ::close(fd_);
            fd_ = other.fd_;
            other.fd_ = -1;
        }
        return *this;
    }

    int get() const { return fd_; }
    bool isValid() const { return fd_ >= 0; }

private:
    int fd_;
};

/*
 * 测试用例 1: 基础读写与 FIFO 一致性测试
 */
bool test_basic_rw(const std::string &dev_path) {
    LOG_TEST("1. 基础单会话读写与 FIFO 一致性测试");

    ScopedFd dev(open(dev_path.c_str(), O_RDWR));
    if (!dev.isValid()) {
        LOG_FAIL("打开设备失败: " + std::string(strerror(errno)));
        return false;
    }

    const std::string test_msg = "Hello Modern Linux Character Device Driver!";
    ssize_t written = write(dev.get(), test_msg.data(), test_msg.size());
    if (written != static_cast<ssize_t>(test_msg.size())) {
        LOG_FAIL("写入字节数不匹配: 期望 " + std::to_string(test_msg.size()) + ", 实际 " + std::to_string(written));
        return false;
    }
    LOG_INFO("成功写入 " + std::to_string(written) + " 字节");

    std::vector<char> read_buf(test_msg.size() + 1, 0);
    ssize_t n_read = read(dev.get(), read_buf.data(), test_msg.size());
    if (n_read != static_cast<ssize_t>(test_msg.size())) {
        LOG_FAIL("读取字节数不匹配: 期望 " + std::to_string(test_msg.size()) + ", 实际 " + std::to_string(n_read));
        return false;
    }

    std::string result_str(read_buf.data(), n_read);
    if (result_str != test_msg) {
        LOG_FAIL("读出内容与写入内容不一致: " + result_str);
        return false;
    }

    LOG_PASS("基础读写内容一致性校验成功: \"" + result_str + "\"");
    return true;
}

/*
 * 测试用例 2: 环形缓冲区回绕边界读写测试 (Ring Buffer Wrap-Around)
 */
bool test_ring_buffer_wraparound(const std::string &dev_path) {
    LOG_TEST("2. 环形缓冲区回绕 (Wrap-around) 边界测试");

    ScopedFd dev(open(dev_path.c_str(), O_RDWR));
    if (!dev.isValid()) {
        LOG_FAIL("打开设备失败");
        return false;
    }

    // 默认缓冲区大小为 4096 字节
    // 步骤 A: 写入 3000 字节 'A'
    std::vector<char> chunk_a(3000, 'A');
    ssize_t w1 = write(dev.get(), chunk_a.data(), chunk_a.size());
    if (w1 != 3000) {
        LOG_FAIL("步骤 A 写入失败");
        return false;
    }

    // 步骤 B: 读取 2000 字节，读指针 tail 后移至 2000，缓冲区剩余 1000 字节数据
    std::vector<char> drain(2000);
    ssize_t r1 = read(dev.get(), drain.data(), drain.size());
    if (r1 != 2000) {
        LOG_FAIL("步骤 B 读取失败");
        return false;
    }

    // 步骤 C: 写入 2500 字节 'B'
    // 此时 head 在 3000，容量 4096，到缓冲区末尾剩余 1096 字节，触发跨界回绕 (写入 1096 字节后回到索引 0 写入 1404 字节)
    std::vector<char> chunk_b(2500, 'B');
    ssize_t w2 = write(dev.get(), chunk_b.data(), chunk_b.size());
    if (w2 != 2500) {
        LOG_FAIL("步骤 C 跨界写入失败: " + std::to_string(w2));
        return false;
    }
    LOG_INFO("成功触发环形缓冲区跨越 4096 边界的回绕写入");

    // 步骤 D: 读取剩余的 1000 字节 'A' 与 2500 字节 'B'
    std::vector<char> verify_buf(3500);
    ssize_t r2 = read(dev.get(), verify_buf.data(), verify_buf.size());
    if (r2 != 3500) {
        LOG_FAIL("步骤 D 回绕读取长度不匹配: " + std::to_string(r2));
        return false;
    }

    // 验证前 1000 字节全为 'A'
    for (size_t i = 0; i < 1000; ++i) {
        if (verify_buf[i] != 'A') {
            LOG_FAIL("回绕数据校验失败: 偏移 " + std::to_string(i) + " 期望 'A', 实际 '" + verify_buf[i] + "'");
            return false;
        }
    }
    // 验证后 2500 字节全为 'B'
    for (size_t i = 1000; i < 3500; ++i) {
        if (verify_buf[i] != 'B') {
            LOG_FAIL("回绕数据校验失败: 偏移 " + std::to_string(i) + " 期望 'B', 实际 '" + verify_buf[i] + "'");
            return false;
        }
    }

    LOG_PASS("环形缓冲区跨界回绕读写准确性校验通过！");
    return true;
}

/*
 * 测试用例 3: 多进程/多会话独立上下文隔离测试 (file->private_data)
 */
bool test_multi_process_isolation(const std::string &dev_path) {
    LOG_TEST("3. 多进程独立上下文隔离验证 (file->private_data 隔离机制)");

    pid_t pid = fork();
    if (pid < 0) {
        LOG_FAIL("fork 失败");
        return false;
    }

    if (pid == 0) {
        // --- 子进程上下文 ---
        ScopedFd child_dev(open(dev_path.c_str(), O_RDWR));
        if (!child_dev.isValid()) {
            std::cerr << "子进程打开设备失败\n";
            _exit(1);
        }

        const std::string child_secret = "CHILD_PROCESS_EXCLUSIVE_SECRET_DATA";
        write(child_dev.get(), child_secret.data(), child_secret.size());

        struct modern_cdev_info info{};
        ioctl(child_dev.get(), MODERN_CDEV_IOC_GET_INFO, &info);
        std::cout << Colors::YELLOW << "  [子进程] 会话 ID: " << info.session_id
                  << ", 缓冲区当前数据量: " << info.buffer_used << " 字节" << Colors::RESET << std::endl;

        // 等待父进程完成校验后退出
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        _exit(0);
    } else {
        // --- 父进程上下文 ---
        // 稍作等待让子进程先写入
        std::this_thread::sleep_for(std::chrono::milliseconds(50));

        ScopedFd parent_dev(open(dev_path.c_str(), O_RDWR));
        if (!parent_dev.isValid()) {
            LOG_FAIL("父进程打开设备失败");
            return false;
        }

        // 核心验证点：父进程独立 open() 得到的会话必须为空，无法窥探或读取子进程写入的数据！
        char probe_buf[128];
        ssize_t n = read(parent_dev.get(), probe_buf, sizeof(probe_buf));
        if (n > 0) {
            LOG_FAIL("上下文隔离失败！父进程居然读取到了子进程会话的数据: " + std::string(probe_buf, n));
            return false;
        }
        LOG_INFO("父进程读取返回值: " + std::to_string(n) + " (会话隔离正常，未泄漏子进程数据)");

        // 父进程写入自己独占的数据并回读
        const std::string parent_msg = "PARENT_INDEPENDENT_MESSAGE";
        write(parent_dev.get(), parent_msg.data(), parent_msg.size());

        std::vector<char> parent_read(parent_msg.size());
        read(parent_dev.get(), parent_read.data(), parent_read.size());
        if (std::string(parent_read.data(), parent_read.size()) != parent_msg) {
            LOG_FAIL("父进程独立数据回读异常");
            return false;
        }

        int status = 0;
        waitpid(pid, &status, 0);

        LOG_PASS("多进程上下文严格隔离验证通过 (file->private_data 正常生效)");
        return true;
    }
}

/*
 * 测试用例 4: IOCTL 控制命令接口测试 (信息查询与重置)
 */
bool test_ioctl_commands(const std::string &dev_path) {
    LOG_TEST("4. IOCTL 控制接口测试 (GET_INFO 与 RESET)");

    ScopedFd dev(open(dev_path.c_str(), O_RDWR));
    if (!dev.isValid()) {
        LOG_FAIL("打开设备失败");
        return false;
    }

    const std::string payload = "Ioctl test message payload";
    write(dev.get(), payload.data(), payload.size());

    struct modern_cdev_info info{};
    int ret = ioctl(dev.get(), MODERN_CDEV_IOC_GET_INFO, &info);
    if (ret < 0) {
        LOG_FAIL("MODERN_CDEV_IOC_GET_INFO 失败: " + std::string(strerror(errno)));
        return false;
    }

    LOG_INFO("会话 ID: " + std::to_string(info.session_id));
    LOG_INFO("缓冲区容量: " + std::to_string(info.buffer_capacity) + " 字节");
    LOG_INFO("当前占用: " + std::to_string(info.buffer_used) + " 字节");
    LOG_INFO("累计写入: " + std::to_string(info.bytes_written) + " 字节");

    if (info.buffer_used != payload.size()) {
        LOG_FAIL("IOCTL 报告的已用空间与实际写入不符");
        return false;
    }

    // 调用 RESET 命令清空缓冲区
    ret = ioctl(dev.get(), MODERN_CDEV_IOC_RESET);
    if (ret < 0) {
        LOG_FAIL("MODERN_CDEV_IOC_RESET 失败: " + std::string(strerror(errno)));
        return false;
    }

    // 重置后再次查询
    ioctl(dev.get(), MODERN_CDEV_IOC_GET_INFO, &info);
    if (info.buffer_used != 0) {
        LOG_FAIL("RESET 后缓冲区未被清空: " + std::to_string(info.buffer_used));
        return false;
    }

    LOG_PASS("IOCTL 命令执行与状态查询全部通过");
    return true;
}

int main(int argc, char **argv) {
    std::string dev_path = "/dev/modern_cdev";

    if (argc >= 2) {
        if (std::string(argv[1]) == "-h" || std::string(argv[1]) == "--help") {
            std::cout << "用法: " << argv[0] << " [设备节点路径]\n"
                      << "默认设备路径: /dev/modern_cdev\n";
            return 0;
        }
        dev_path = argv[1];
    }

    std::cout << Colors::BOLD << "====================================================\n"
              << " 现代字符设备驱动 (modern_cdev) 用户态测试套件\n"
              << " 目标设备: " << dev_path << "\n"
              << "====================================================" << Colors::RESET << std::endl;

    if (access(dev_path.c_str(), F_OK) != 0) {
        LOG_FAIL("未找到设备节点: " + dev_path);
        std::cerr << Colors::YELLOW
                  << "提示: 请先加载驱动模块 (sudo insmod driver/modern_cdev.ko)\n"
                  << "并且检查权限 (例如: sudo chmod 666 " << dev_path << ")\n"
                  << Colors::RESET;
        return 1;
    }

    bool all_passed = true;
    all_passed &= test_basic_rw(dev_path);
    all_passed &= test_ring_buffer_wraparound(dev_path);
    all_passed &= test_multi_process_isolation(dev_path);
    all_passed &= test_ioctl_commands(dev_path);

    std::cout << "\n" << Colors::BOLD << "================ 测试总结 ================" << Colors::RESET << std::endl;
    if (all_passed) {
        std::cout << Colors::GREEN << Colors::BOLD << ">>> 所有测试用例全部通过！驱动设计与上下文隔离符合预期。 <<<" << Colors::RESET << std::endl;
        return 0;
    } else {
        std::cout << Colors::RED << Colors::BOLD << ">>> 部分测试用例未通过，请检查内核日志 (dmesg) 进行分析。 <<<" << Colors::RESET << std::endl;
        return 1;
    }
}
