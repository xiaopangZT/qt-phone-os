#pragma once

namespace Phone {

// 致命信号（SIGSEGV/SIGBUS/SIGILL/SIGFPE/SIGABRT）时把调用栈写到 stderr，再按原信号退出。
// stderr 由 Launcher 收集到日志里。
void installCrashHandler();

} // namespace Phone
