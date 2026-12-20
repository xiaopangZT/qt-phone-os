# 12: 合成器提供系统软键盘

**What to build:** 用户在任何应用（包括 hello）里点输入框，屏幕底部会弹出系统软键盘，输入的文字进入该输入框。输入框失去焦点或用户收起键盘后，键盘消失。Launcher 自己的输入框（比如商店设置页）也使用同一个键盘。方案见 ADR 0008。

**Blocked by:** 02

**Status:** wontfix

- [ ] Launcher 以 `QT_IM_MODULE=qtvirtualkeyboard` 运行：在 S50phone 和 `tools/run-host.sh` 中都要设置
- [ ] 合成器启用 `TextInputManager`（text-input-unstable-v2）；InputPanel 显示在应用窗口和手势条之上
- [ ] 应用的输入框获得焦点时弹出键盘，失去焦点时收起；输入的文字（含中文拼音，如果板子上有拼音插件）能进入应用
- [ ] 键盘弹出时，应用的输入框不被遮挡。实现方式可选：
  - 合成器把应用窗口的可用区域缩小（重新 configure）
  - 合成器把窗口整体上移
  - 通过 SDK 告知应用键盘高度
- [ ] hello 的输入框可以在 WSLg 和板子上实际输入文字。宿主机需要安装 `qml-module-qtquick-layouts` 和 `qml-module-qt-labs-folderlistmodel`，写进 CLAUDE.md
- [ ] 在 WSLg 和板子上手动验证：点输入框 → 键盘弹出 → 输入 → 上滑回桌面后键盘消失

## Comments

- 2026-12-20: 不做了。前提不成立：客户端的那条日志只是警告，应用自带软键盘在板子上实测可用（参考 custom_weather）。最终方案见 ADR 0008（应用进程内键盘）。
