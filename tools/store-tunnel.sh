#!/bin/sh
# 让板子通过 SSH 反向隧道访问开发机（WSL）上的商店服务器。
# WSL 是 NAT 网络，板子直接访问不到；隧道把板子的 127.0.0.1:<远端端口> 转发到开发机的服务器端口。
# 板子的 phone.conf 里 [store] serverUrl=http://127.0.0.1:8000。
#
# 用法：tools/store-tunnel.sh [本机服务器端口，默认 8000] [板子端口，默认 8000]
# 前台运行，Ctrl-C 结束；断线后自动重连。
LOCAL_PORT=${1:-8000}
REMOTE_PORT=${2:-8000}
HOST=${PHONE_BOARD:-tspi}
while :; do
  echo "tunnel: $HOST:127.0.0.1:$REMOTE_PORT -> 127.0.0.1:$LOCAL_PORT" >&2
  ssh -N -o ExitOnForwardFailure=yes -o ServerAliveInterval=15 -o ServerAliveCountMax=3 \
      -R "127.0.0.1:$REMOTE_PORT:127.0.0.1:$LOCAL_PORT" "$HOST"
  echo "tunnel: disconnected, retrying in 3 s" >&2
  sleep 3
done
