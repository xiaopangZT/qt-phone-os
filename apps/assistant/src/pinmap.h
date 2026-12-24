#pragma once

#include <QString>

// 泰山派 RK3566 40 针排针上可以给用户用的引脚和总线。
// 只列允许的（白名单）：GPIO3_C1 是屏幕复位脚，I2C0/I2C1 上是电源芯片和触摸屏，都不能碰。
struct PinInfo
{
    const char *name;
    int header;               // 排针编号
    const char *pwmPlatform;  // 能输出 PWM 时的平台设备名，否则为 nullptr
};

namespace PinMap {

const PinInfo *find(const QString &name);
// 引脚不可用时说明原因；可用返回空
QString rejectReason(const QString &name);
// GPIO3_A1 → bank 3，line 1
bool parse(const QString &name, int *bank, int *line);

} // namespace PinMap
