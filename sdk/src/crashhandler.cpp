#include "crashhandler.h"

#include <csignal>
#include <cstdlib>
#include <cstring>
#include <execinfo.h>
#include <initializer_list>
#include <unistd.h>

namespace {

void writeStr(const char *s)
{
    ssize_t r = ::write(STDERR_FILENO, s, strlen(s));
    (void)r;
}

void onFatalSignal(int sig)
{
    // 只用异步信号安全的调用；backtrace 已在安装时预热过
    writeStr("\n*** phone-sdk: fatal signal ");
    char num[8];
    int n = 0;
    for (int v = sig; v > 0 && n < 7; v /= 10)
        num[n++] = char('0' + v % 10);
    while (n > 0) {
        char c = num[--n];
        ssize_t r = ::write(STDERR_FILENO, &c, 1);
        (void)r;
    }
    writeStr(" (");
    writeStr(strsignal(sig));
    writeStr("), backtrace:\n");
    void *frames[64];
    const int count = backtrace(frames, 64);
    backtrace_symbols_fd(frames, count, STDERR_FILENO);
    writeStr("*** end of backtrace\n");
    // 恢复默认处理并重新触发，保持原来的退出状态（Launcher 据此判断崩溃）
    ::signal(sig, SIG_DFL);
    ::raise(sig);
}

} // namespace

namespace Phone {

void installCrashHandler()
{
    static char altStack[64 * 1024];
    stack_t ss {};
    ss.ss_sp = altStack;
    ss.ss_size = sizeof altStack;
    sigaltstack(&ss, nullptr);  // 栈溢出时也能运行处理函数

    void *warm[1];
    backtrace(warm, 1);  // 预先加载 libgcc，避免在信号处理函数里 dlopen

    struct sigaction sa {};
    sa.sa_handler = onFatalSignal;
    sa.sa_flags = SA_ONSTACK | SA_RESETHAND;
    sigemptyset(&sa.sa_mask);
    for (int sig : { SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT })
        sigaction(sig, &sa, nullptr);
}

} // namespace Phone
