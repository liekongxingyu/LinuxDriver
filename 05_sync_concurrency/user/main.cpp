#include <iostream>
#include <vector>
#include <thread>
#include <atomic>
#include <chrono>
#include <cstring>
#include <cstdint>
#include <cerrno>
#include <cassert>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>

#include "sync_driver.h"

namespace {
constexpr const char* kDevicePath = "/dev/sync_dev";

void print_separator(const char* title) {
    std::cout << "\n==================== " << title << " ====================\n";
}
} // namespace

// -----------------------------------------------------------------------------
// 测试 1: 独占模式与并发打开互斥测试 (基于 atomic_cmpxchg)
// -----------------------------------------------------------------------------
bool test_exclusive_open() {
    print_separator("Test 1: Exclusive Open & Atomic Concurrency Guard");

    int ctl_fd = ::open(kDevicePath, O_RDWR);
    if (ctl_fd < 0) {
        std::cerr << "  [FAIL] Failed to open " << kDevicePath << ": " << std::strerror(errno) << '\n';
        return false;
    }

    // 启用独占模式
    uint32_t excl_on = 1;
    if (::ioctl(ctl_fd, SYNC_IOC_SET_EXCLUSIVE, &excl_on) < 0) {
        std::cerr << "  [FAIL] Failed to enable exclusive mode\n";
        ::close(ctl_fd);
        return false;
    }
    std::cout << "  [INFO] Exclusive mode ENABLED\n";

    // 此时 ctl_fd 已经占用了设备，创建子线程尝试二次打开
    std::atomic<bool> second_open_denied{ false };
    std::atomic<bool> second_open_success{ false };

    std::thread t1([&]() {
        int fd2 = ::open(kDevicePath, O_RDWR);
        if (fd2 < 0 && errno == EBUSY) {
            second_open_denied = true;
            std::cout << "  [PASS] Concurrent open correctly rejected with -EBUSY\n";
        } else if (fd2 >= 0) {
            std::cerr << "  [FAIL] Concurrent open unexpectedly succeeded!\n";
            ::close(fd2);
        }
    });
    t1.join();

    if (!second_open_denied) {
        std::cerr << "  [FAIL] Exclusive mode failed to block concurrent opener!\n";
        ::close(ctl_fd);
        return false;
    }

    // 主线程关闭设备释放独占锁
    ::close(ctl_fd);
    std::cout << "  [INFO] First session closed, releasing exclusive lock\n";

    // 再次尝试打开，应该顺利成功
    std::thread t2([&]() {
        int fd3 = ::open(kDevicePath, O_RDWR);
        if (fd3 >= 0) {
            second_open_success = true;
            std::cout << "  [PASS] Subsequent open succeeded after previous release\n";
            // 顺便关闭独占模式，恢复共享状态
            uint32_t excl_off = 0;
            ::ioctl(fd3, SYNC_IOC_SET_EXCLUSIVE, &excl_off);
            ::close(fd3);
        } else {
            std::cerr << "  [FAIL] Subsequent open failed: " << std::strerror(errno) << '\n';
        }
    });
    t2.join();

    return second_open_success;
}

// -----------------------------------------------------------------------------
// 测试 2: 多线程高并发无锁原子累加 vs 自旋锁累加性能压测
// -----------------------------------------------------------------------------
bool test_atomic_and_spinlock_stress() {
    print_separator("Test 2: High-Concurrency Atomic & Spinlock Stress Test");

    int fd = ::open(kDevicePath, O_RDWR);
    if (fd < 0) {
        std::cerr << "  [FAIL] Failed to open " << kDevicePath << '\n';
        return false;
    }

    // 清零统计数据
    ::ioctl(fd, SYNC_IOC_RESET_STATS, 0);

    const unsigned int num_threads = std::max(4u, std::thread::hardware_concurrency());
    const int ops_per_thread = 10000;
    const int expected_total = static_cast<int>(num_threads) * ops_per_thread;

    std::cout << "  [INFO] Spawning " << num_threads << " threads, each doing "
              << ops_per_thread << " atomic & spinlock increments...\n"
              << "  [INFO] Expected final counter value: " << expected_total << '\n';

    std::atomic<bool> start_flag{ false };
    std::vector<std::thread> workers;
    workers.reserve(num_threads);

    auto start_time = std::chrono::high_resolution_clock::now();

    for (unsigned int i = 0; i < num_threads; ++i) {
        workers.emplace_back([&, i]() {
            int thread_fd = ::open(kDevicePath, O_RDWR);
            assert(thread_fd >= 0);

            // 等待起跑枪响，确保所有线程同时突发并发访问
            while (!start_flag.load(std::memory_order_relaxed)) {
                std::this_thread::yield();
            }

            for (int k = 0; k < ops_per_thread; ++k) {
                int32_t val = 1;
                ::ioctl(thread_fd, SYNC_IOC_ATOMIC_ADD, &val);

                uint64_t spin_val = 1;
                ::ioctl(thread_fd, SYNC_IOC_SPIN_ADD, &spin_val);
            }

            ::close(thread_fd);
        });
    }

    // 发令枪响！
    start_flag.store(true, std::memory_order_release);

    for (auto& t : workers) {
        t.join();
    }

    auto end_time = std::chrono::high_resolution_clock::now();
    auto elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(end_time - start_time).count();

    // 回读验证统计结果
    sync_device_stats stats{};
    if (::ioctl(fd, SYNC_IOC_GET_STATS, &stats) < 0) {
        std::cerr << "  [FAIL] Failed to get stats\n";
        ::close(fd);
        return false;
    }

    std::cout << "  [INFO] Completed in " << elapsed_ms << " ms ("
              << (expected_total * 2 * 1000ULL / (elapsed_ms > 0 ? elapsed_ms : 1))
              << " ops/sec)\n";
    std::cout << "  [RESULT] Atomic Counter: " << stats.atomic_counter
              << " (expected: " << expected_total << ")\n";
    std::cout << "  [RESULT] Spinlock Counter: " << stats.spinlock_updates
              << " (expected: " << expected_total << ")\n";

    ::close(fd);

    if (stats.atomic_counter == expected_total &&
        stats.spinlock_updates == static_cast<uint64_t>(expected_total)) {
        std::cout << "  [PASS] Zero data loss! Perfect thread-safety verified across all cores.\n";
        return true;
    }

    std::cerr << "  [FAIL] Counter mismatch! Race condition detected!\n";
    return false;
}

// -----------------------------------------------------------------------------
// 测试 3: 互斥锁 (Mutex) 共享缓冲区防踩踏与数据撕裂压测
// -----------------------------------------------------------------------------
bool test_mutex_buffer_anti_tearing() {
    print_separator("Test 3: Mutex Shared Buffer Anti-Tearing Stress Test");

    const int num_writers = 4;
    const int num_readers = 4;
    const int cycles_per_thread = 2000;

    std::atomic<bool> running{ true };
    std::atomic<uint64_t> total_checks{ 0 };
    std::atomic<uint64_t> tearing_errors{ 0 };

    std::cout << "  [INFO] Running " << num_writers << " writers and "
              << num_readers << " readers concurrently for "
              << cycles_per_thread << " cycles...\n";

    std::vector<std::thread> threads;

    // 写线程：向共享缓冲区写入全为特定字符的 256 字节块 (如全'A', 全'B'...)
    for (int w = 0; w < num_writers; ++w) {
        threads.emplace_back([&, w]() {
            int fd = ::open(kDevicePath, O_RDWR);
            assert(fd >= 0);

            char fill_char = static_cast<char>('A' + w);
            char payload[256];
            std::memset(payload, fill_char, sizeof(payload));

            for (int i = 0; i < cycles_per_thread; ++i) {
                ::lseek(fd, 0, SEEK_SET);
                ssize_t ret = ::write(fd, payload, sizeof(payload));
                (void)ret;
                std::this_thread::yield();
            }

            ::close(fd);
        });
    }

    // 读线程：并发读取缓冲区并校验：每一字节必须全部相同！绝不能出现前半段'A'后半段'B'的数据撕裂
    for (int r = 0; r < num_readers; ++r) {
        threads.emplace_back([&]() {
            int fd = ::open(kDevicePath, O_RDONLY);
            assert(fd >= 0);

            char buf[256];
            for (int i = 0; i < cycles_per_thread; ++i) {
                ::lseek(fd, 0, SEEK_SET);
                ssize_t n = ::read(fd, buf, sizeof(buf));
                if (n == sizeof(buf)) {
                    char first = buf[0];
                    bool torn = false;
                    for (int k = 1; k < 256; ++k) {
                        if (buf[k] != first) {
                            torn = true;
                            break;
                        }
                    }
                    if (torn) {
                        tearing_errors.fetch_add(1, std::memory_order_relaxed);
                    }
                    total_checks.fetch_add(1, std::memory_order_relaxed);
                }
                std::this_thread::yield();
            }

            ::close(fd);
        });
    }

    for (auto& t : threads) {
        t.join();
    }

    std::cout << "  [INFO] Total buffer integrity checks performed: " << total_checks.load() << '\n';
    std::cout << "  [INFO] Data tearing / buffer corruption errors: " << tearing_errors.load() << '\n';

    if (tearing_errors.load() == 0 && total_checks.load() > 0) {
        std::cout << "  [PASS] Zero data tearing observed! Mutex fully protected the critical section.\n";
        return true;
    }

    std::cerr << "  [FAIL] Data tearing detected! Mutex failed to isolate concurrent accesses!\n";
    return false;
}

int main() {
    std::cout << ">>> [Project 05] Kernel Sync & Concurrency Stress Test Suite <<<\n";

    bool p1 = test_exclusive_open();
    bool p2 = test_atomic_and_spinlock_stress();
    bool p3 = test_mutex_buffer_anti_tearing();

    print_separator("Final Summary");
    std::cout << "  Test 1 (Exclusive Open / atomic_cmpxchg) : " << (p1 ? "PASS" : "FAIL") << '\n';
    std::cout << "  Test 2 (Atomic & Spinlock Stress Test)   : " << (p2 ? "PASS" : "FAIL") << '\n';
    std::cout << "  Test 3 (Mutex Buffer Anti-Tearing Test) : " << (p3 ? "PASS" : "FAIL") << '\n';

    if (p1 && p2 && p3) {
        std::cout << "\n>>> ALL PROJECT 05 TESTS PASSED SUCCESSFULLY! <<<\n";
        return 0;
    }

    std::cerr << "\n>>> SOME TESTS FAILED! <<<\n";
    return 1;
}
