# 08. 阻塞 / 非阻塞 I/O、多路复用（epoll）与异步通知驱动

本项目对应学习路线第八阶段：**让驱动不再“傻等或让应用层死循环轮询”，而是完整实现 Linux 下的四种标准 I/O 通知模型（非阻塞、阻塞等待队列、epoll 多路复用、SIGIO 异步信号）。**

---

## 一、这个项目到底干了啥？（人话版）

假设驱动是一个**“快递驿站窗口（`/dev/io_notify`）”**，里面暂时没有你的快递（缓冲区为空），应用程序去取快递（调用 `read`）时，有 4 种完全不同的取件方式：

1. **非阻塞 I/O（`O_NONBLOCK`）**：跑到窗口看一眼，没件就**立刻转身走人**（返回 `-EAGAIN`），绝不站在窗口干等。
2. **阻塞 I/O（等待队列 `wait_queue`）**：没件就**直接在窗口旁边的长椅上睡觉**（`wait_event_interruptible` 挂起进程，不占 CPU）；等快递员把件送进来（`write`），驿站老板立刻喊一声把你叫醒（`wake_up_interruptible`），拿了件再走。
3. **多路复用（`epoll`）**：你同时在等 100 家不同驿站的快递，自己没法同时在 100 个窗口睡觉，于是雇一个**总调度员（`epoll_wait`）**帮你盯着所有窗口（驱动的 `poll_wait`），哪个窗口来件了就叫你去拿哪个。
4. **异步通知（`SIGIO`）**：你在驿站留了手机号（`fcntl` 设置 `F_SETOWN` 和 `FASYNC`），然后自己回家该干嘛干嘛；等快递一到，驿站**主动给你打电话发信号（`kill_fasync` 发送 `SIGIO`）**，你的信号处理函数收到通知后再来取件。

---

## 二、程序具体做了什么？（驱动 + 测试程序）

### 1. 内核驱动（[io_notify_driver.c](file:///home/Lekong/LinuxDriver/08_blocking_epoll_fasync/driver/io_notify_driver.c)）做了什么
* **注册设备**：生成 `/dev/io_notify`，内部维护一个 4KB 流式缓冲区 `buf`（由 `mutex` 保护）、一个读等待队列 `read_wq` 和一个异步信号队列 `fasync_queue`。
* **`io_notify_read`（阻塞/非阻塞读）**：
  * 若缓冲区为空且带 `O_NONBLOCK` 标志，直接返回 `-EAGAIN`；
  * 若为阻塞模式，释放互斥锁并调用 `wait_event_interruptible(dev->read_wq, ...)` 睡眠等待；
  * 有数据后将数据拷贝到用户态，并把缓冲区剩余字节前移（流式消费）。
* **`io_notify_write`（写入并双路通知）**：
  * 把用户写入的数据存进缓冲区；
  * 调用 `wake_up_interruptible(&dev->read_wq)` 唤醒正在阻塞 `read()` 或 `epoll_wait()` 的进程；
  * 调用 `kill_fasync(&dev->fasync_queue, SIGIO, POLL_IN)` 向开启了 `FASYNC` 的进程推送 `SIGIO` 信号。
* **`io_notify_poll`（对接 `epoll`）**：
  * 调用 `poll_wait(file, &dev->read_wq, wait)` 把等待队列挂到内核 `poll_table` 上；
  * 若有数据返回 `EPOLLIN | EPOLLRDNORM`（可读），缓冲区未满返回 `EPOLLOUT | EPOLLWRNORM`（可写）。
* **`io_notify_fasync`（异步信号登记与清理）**：
  * 通过 `fasync_helper()` 管理订阅 `SIGIO` 的文件描述符，并在 `release()` 关闭文件时自动注销，防止向已关闭的 fd 发信号。

### 2. 用户态测试程序（[main.cpp](file:///home/Lekong/LinuxDriver/08_blocking_epoll_fasync/user/main.cpp)）做了什么
测试程序按顺序执行 **4 项端到端验证**：
* **Test 1（非阻塞读验证）**：用 `O_RDWR | O_NONBLOCK` 打开空设备并立即 `read()`，验证返回 `-1` 且 `errno == EAGAIN`。
* **Test 2（阻塞等待与唤醒验证）**：子线程以阻塞方式调用 `read()` 挂起等待；主线程故意延迟 `100ms` 再写入 `"Hello_Blocking_IO"`，验证子线程被准确唤醒并完整读出该字符串。
* **Test 3（`epoll` 多路复用验证）**：创建 `epoll_create1` 实例并将 `/dev/io_notify` 加入监听（`EPOLLIN`）；写线程延迟 `80ms` 写入 `"Epoll_Event_Data"`，验证 `epoll_wait()` 及时触发并返回就绪事件后成功读取。
* **Test 4（`SIGIO` 异步通知验证）**：绑定 `SIGIO` 信号处理函数，通过 `fcntl(fd, F_SETOWN, getpid())` 和 `FASYNC` 订阅通知；写线程延迟 `80ms` 写入 `"Async_SIGIO_Msg"`，验证信号处理函数收到异步通知并顺利读出数据。

---

## 三、四种 I/O 模型核心 API 速查表

| I/O 模型 | 用户态关键调用 | 内核驱动关键接口 / API | 典型场景 |
| :--- | :--- | :--- | :--- |
| **非阻塞 I/O** | `open(..., O_NONBLOCK)` | 判断 `file->f_flags & O_NONBLOCK`，返回 `-EAGAIN` | 轮询试探、不愿卡住当前线程 |
| **阻塞 I/O** | 普通 `read()` | `wait_event_interruptible()` / `wake_up_interruptible()` | 独立线程专心等一个设备 |
| **多路复用 (`epoll`)** | `epoll_create1` / `epoll_wait` | `.poll` 回调 + `poll_wait()` | **高并发网关同时监听成百上千个设备** |
| **异步通知 (`SIGIO`)** | `signal(SIGIO, ...)` + `fcntl(FASYNC)` | `.fasync` (`fasync_helper`) + `kill_fasync(..., SIGIO, POLL_IN)` | 数据到来时由内核发信号主动打断进程 |

---

## 四、目录结构

```text
08_blocking_epoll_fasync/
├── CMakeLists.txt
├── README.md
├── driver/
│   ├── CMakeLists.txt
│   ├── Makefile
│   ├── io_notify_driver.h            # 设备名与缓冲区大小定义
│   └── io_notify_driver.c            # 阻塞/非阻塞/poll/fasync 驱动源码
└── user/
    ├── CMakeLists.txt
    └── main.cpp                      # C++ 四模式全链路测试程序
```

---

## 五、编译与运行

### 1. 本机 WSL2 编译
```bash
make -C 08_blocking_epoll_fasync/driver
g++ -std=c++17 -Wall -Wextra -O2 -pthread -I08_blocking_epoll_fasync/driver \
    08_blocking_epoll_fasync/user/main.cpp -o 08_blocking_epoll_fasync/user/build/io_notify_test
```

### 2. QEMU ARM 虚拟机验证
```bash
/home/Lekong/LinuxDriver/qemu/run.sh
```
进入 QEMU 控制台后运行：
```bash
insmod /io_notify_driver.ko
/io_notify_test_arm
rmmod io_notify_driver
```
