#!/bin/sh
# 在 WSLg 中以窗口模式运行 Launcher（host 构建）。用法：tools/run-host.sh [--scale 0.6] [其他 launcher 参数]
set -e
REPO=$(cd "$(dirname "$0")/.." && pwd)
BIN="$REPO/build-host/launcher/app/launcher"
SIM_ROOT="$REPO/build-host/sim"
[ -x "$BIN" ] || { echo "先构建：cmake --preset host && cmake --build --preset host" >&2; exit 1; }

export DISPLAY=${DISPLAY:-:0}
# WSLg 下嵌套 wayland 后端无法初始化 EGL，xcb 更稳定
export QT_QPA_PLATFORM=${QT_QPA_PLATFORM:-xcb}
export XDG_RUNTIME_DIR=${PHONE_XDG_RUNTIME_DIR:-/tmp/phone-runtime-$(id -u)}
mkdir -p "$XDG_RUNTIME_DIR" && chmod 700 "$XDG_RUNTIME_DIR"
unset WAYLAND_DISPLAY

[ $# -eq 0 ] && set -- --scale 0.6
exec "$BIN" --root "$SIM_ROOT" "$@"
