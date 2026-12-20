#!/bin/sh
# 启动应用商店服务器。配置全走环境变量，见 README.md。
set -e
cd "$(dirname "$0")"
if [ -z "$PHONE_SERVER_TOKEN" ]; then
  echo "warning: PHONE_SERVER_TOKEN 未设置，所有上传都会被拒绝" >&2
fi
PYTHONPATH="$PWD/../tools${PYTHONPATH:+:$PYTHONPATH}" exec uv run uvicorn --factory phone_server.app:app_from_env \
  --host "${PHONE_SERVER_HOST:-0.0.0.0}" --port "${PHONE_SERVER_PORT:-8000}" "$@"
