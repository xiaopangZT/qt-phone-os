#pragma once

#include <algorithm>

// 主界面和列表共用的刷新规则
constexpr int kRefreshSecs = 30 * 60;  // 自动刷新的间隔，也是遇到 429 后等的时间
constexpr int kStaleSecs = 60 * 60;    // 超过这么久没更新算旧：主界面显示更新时间，列表不显示温度

// 断网或服务器出错时，连续失败 failures 次（从 1 开始）后隔多久重试
inline int retryDelaySecs(int failures)
{
    constexpr int delays[] = { 60, 2 * 60, 5 * 60, kRefreshSecs };
    return delays[std::clamp(failures, 1, 4) - 1];
}
