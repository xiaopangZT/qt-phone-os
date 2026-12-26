#!/bin/sh
# 把和风密钥从 docs/app-specs/ 放到宿主机仿真环境或板子上，每个环境只需放一次。
# 放在 <系统根目录>/config/weather/，更新和卸载应用都不会动它；不再使用时手动删除。
#
# 用法：tools/weather-key.sh host|tspi
# 密钥只走标准输入，不出现在命令行参数和输出里。换密钥后再运行一次即可覆盖。
ROOT=$(cd "$(dirname "$0")/.." && pwd) || exit 1
SOURCE=$ROOT/docs/app-specs
BOARD=${PHONE_BOARD:-tspi}

[ $# -eq 1 ] || set -- ""
case $1 in
  host) PHONE_ROOT=$ROOT/build-host/sim ;;
  tspi) PHONE_ROOT=/opt/phone ;;
  *) echo "用法：tools/weather-key.sh host|tspi" >&2; exit 2 ;;
esac

python3 "$ROOT/tools/weather-leak-check.py" --credentials-only >&2 || exit 1

# 在目标机器上执行（板子上是 busybox），从标准输入读 tar。
# 先完整写进临时目录再改名，中途失败时原来的密钥不受影响。
INSTALL='
set -e
mkdir -p "$PHONE_ROOT/config"
umask 077
# 上次断电或被强行杀掉时留下的临时目录
rm -rf "$PHONE_ROOT"/config/.weather.*
dir=$PHONE_ROOT/config/weather
tmp=$(mktemp -d "$PHONE_ROOT/config/.weather.XXXXXX")
trap "rm -rf \"$tmp\"" EXIT
trap "exit 1" HUP INT TERM
tar -xo -f - -C "$tmp"
[ -s "$tmp/ed25519-private.pem" ] && [ -s "$tmp/qweather.txt" ]
chmod 600 "$tmp"/*
sync
mkdir -p "$dir"
chmod 700 "$dir"
mv -f "$tmp/ed25519-private.pem" "$tmp/qweather.txt" "$dir/"
sync
'

send() { tar -chf - -C "$SOURCE" ed25519-private.pem qweather.txt; }

if [ "$1" = host ]; then
  send | PHONE_ROOT=$PHONE_ROOT sh -c "$INSTALL"
  status=$?
else
  send | ssh -o ConnectTimeout=5 -o BatchMode=yes "$BOARD" "PHONE_ROOT=$PHONE_ROOT; $INSTALL"
  status=$?
  [ $status -ne 255 ] || echo "连不上板子 $BOARD，密钥没有放上去" >&2
fi
if [ $status -ne 0 ]; then
  echo "放置没有完成，请排除问题后重新运行" >&2
  exit 1
fi
echo "密钥已放到 $1：$PHONE_ROOT/config/weather/"
