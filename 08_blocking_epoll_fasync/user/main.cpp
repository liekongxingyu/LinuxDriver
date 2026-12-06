#include <iostream>
#include <thread>
#include <atomic>
#include <chrono>
#include <cstring>
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <unistd.h>
#include <sys/epoll.h>

#include "io_notify_driver.h"

namespace {
constexpr const char* kDevicePath = "/dev/io_notify";

std::atomic<bool> g_sigio_received{ false };

void sigio_handler(int sig) {
    if (sig == SIGIO) {
        g_sigio_received.store(true, std::memory_order_release);
    }
}

void print_separator(const char* title) {
    std::cout << "\n==================== " << title << " ====================\n";
}
} // namespace

// 1. 非阻塞 I/O (O_NONBLOCK) 测试
bool test_nonblocking_io() {
    print_separator("Test 1: Non-Blocking I/O (O_NONBLOCK -> EAGAIN)");

    int fd = ::open(kDevicePath, O_RDWR | O_NONBLOCK);
    if (fd < 0) {
        std::cerr << "  [FAIL] Failed to open " << kDevicePath << ": " << std::strerror(errno) << '\n';
        return false;
    }

    char buf[64];
    ssize_t n = ::read(fd, buf, sizeof(buf));
    if (n < 0 && errno == EAGAIN) {
        std::cout << "  [PASS] Non-blocking read on empty buffer returned -EAGAIN immediately!\n";
        ::close(fd);
        return true;
    }

    std::cerr << "  [FAIL] Expected -EAGAIN, got n=" << n << " errno=" << errno << '\n';
    ::close(fd);
    return false;
}

// 2. 阻塞 I/O (wait_event_interruptible + wake_up_interruptible) 测试
bool test_blocking_io() {
    print_separator("Test 2: Blocking I/O (Sleep in WaitQueue -> Wakeup)");

    int read_fd = ::open(kDevicePath, O_RDONLY);
    int write_fd = ::open(kDevicePath, O_WRONLY);
    if (read_fd < 0 || write_fd < 0) {
        std::cerr << "  [FAIL] Failed to open device\n";
        if (read_fd >= 0) ::close(read_fd);
        if (write_fd >= 0) ::close(write_fd);
        return false;
    }

    std::string received;
    std::atomic<bool> reader_done{ false };

    std::thread reader([&]() {
        char buf[128]{};
        std::cout << "  [Reader] Calling blocking read() (sleeping until data arrives)...\n";
        ssize_t n = ::read(read_fd, buf, sizeof(buf) - 1);
        if (n > 0) {
            received.assign(buf, static_cast<size_t>(n));
            reader_done.store(true, std::memory_order_release);
        }
    });

    // 延迟 100ms 再写入，确保读线程确实已经挂起在内核等待队列上
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    const char* msg = "Hello_Blocking_IO";
    ::write(write_fd, msg, std::strlen(msg));

    reader.join();
    ::close(read_fd);
    ::close(write_fd);

    if (reader_done && received == msg) {
        std::cout << "  [PASS] Reader woke up and received: \"" << received << "\"\n";
        return true;
    }

    std::cerr << "  [FAIL] Blocking read mismatch: \"" << received << "\"\n";
    return false;
}

// 3. Epoll 多路复用测试
bool test_epoll_io() {
    print_separator("Test 3: Epoll Multiplexing (poll_wait -> EPOLLIN)");

    int fd = ::open(kDevicePath, O_RDWR | O_NONBLOCK);
    int write_fd = ::open(kDevicePath, O_WRONLY);
    int epfd = ::epoll_create1(0);
    if (fd < 0 || write_fd < 0 || epfd < 0) {
        std::cerr << "  [FAIL] Setup failed\n";
        return false;
    }

    epoll_event ev{};
    ev.events = EPOLLIN;
    ev.data.fd = fd;
    if (::epoll_ctl(epfd, EPOLL_CTL_ADD, fd, &ev) < 0) {
        std::cerr << "  [FAIL] epoll_ctl failed: " << std::strerror(errno) << '\n';
        return false;
    }

    std::thread writer([&]() {
        std::this_thread::sleep_for(std::chrono::milliseconds(80));
        const char* msg = "Epoll_Event_Data";
        ::write(write_fd, msg, std::strlen(msg));
    });

    epoll_event events[4]{};
    std::cout << "  [Main] Waiting in epoll_wait()...\n";
    int nfds = ::epoll_wait(epfd, events, 4, 2000);
    writer.join();

    bool ok = false;
    if (nfds == 1 && (events[0].events & EPOLLIN)) {
        char buf[128]{};
        ssize_t n = ::read(fd, buf, sizeof(buf) - 1);
        if (n > 0 && std::string(buf, static_cast<size_t>(n)) == "Epoll_Event_Data") {
            std::cout << "  [PASS] epoll_wait triggered EPOLLIN and read: \"" << buf << "\"\n";
            ok = true;
        }
    } else {
        std::cerr << "  [FAIL] epoll_wait returned nfds=" << nfds << '\n';
    }

    ::close(epfd);
    ::close(fd);
    ::close(write_fd);
    return ok;
}

// 4. 异步通知 (SIGIO + FASYNC) 测试
bool test_fasync_sigio() {
    print_separator("Test 4: Asynchronous Notification (fasync -> SIGIO)");

    g_sigio_received.store(false);
    std::signal(SIGIO, sigio_handler);

    int fd = ::open(kDevicePath, O_RDWR | O_NONBLOCK);
    int write_fd = ::open(kDevicePath, O_WRONLY);
    if (fd < 0 || write_fd < 0) {
        std::cerr << "  [FAIL] Failed to open device\n";
        return false;
    }

    // 告诉内核：把该设备产生的 SIGIO 信号发给当前进程 (getpid)
    ::fcntl(fd, F_SETOWN, ::getpid());
    int flags = ::fcntl(fd, F_GETFL);
    ::fcntl(fd, F_SETFL, flags | FASYNC);

    std::thread writer([&]() {
        std::this_thread::sleep_for(std::chrono::milliseconds(80));
        const char* msg = "Async_SIGIO_Msg";
        ::write(write_fd, msg, std::strlen(msg));
    });

    // 主线程做自己的事，等待 SIGIO 信号主动打断通知
    for (int i = 0; i < 50 && !g_sigio_received.load(std::memory_order_acquire); ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    writer.join();

    bool ok = false;
    if (g_sigio_received.load()) {
        char buf[128]{};
        ssize_t n = ::read(fd, buf, sizeof(buf) - 1);
        if (n > 0 && std::string(buf, static_cast<size_t>(n)) == "Async_SIGIO_Msg") {
            std::cout << "  [PASS] SIGIO received asynchronously and read: \"" << buf << "\"\n";
            ok = true;
        }
    } else {
        std::cerr << "  [FAIL] Timeout waiting for SIGIO signal!\n";
    }

    ::close(fd);
    ::close(write_fd);
    return ok;
}

int main() {
    std::cout << ">>> [Project 08] Blocking / Non-Blocking / Epoll / Fasync Test <<<\n";

    bool t1 = test_nonblocking_io();
    bool t2 = test_blocking_io();
    bool t3 = test_epoll_io();
    bool t4 = test_fasync_sigio();

    print_separator("Final Summary");
    std::cout << "  Test 1 (Non-Blocking O_NONBLOCK) : " << (t1 ? "PASS" : "FAIL") << '\n';
    std::cout << "  Test 2 (Blocking WaitQueue)      : " << (t2 ? "PASS" : "FAIL") << '\n';
    std::cout << "  Test 3 (Epoll Multiplexing)      : " << (t3 ? "PASS" : "FAIL") << '\n';
    std::cout << "  Test 4 (Fasync SIGIO Signal)     : " << (t4 ? "PASS" : "FAIL") << '\n';

    if (t1 && t2 && t3 && t4) {
        std::cout << "\n>>> ALL PROJECT 08 TESTS PASSED! <<<\n";
        return 0;
    }

    return 1;
}
