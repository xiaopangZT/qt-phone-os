#!/usr/bin/env python3
"""应用打包上传工具（DESIGN §4.5）。只依赖标准库，系统 python3 即可运行。

  phonepkg.py pack <stage 目录> [-o 输出.tpk]
  phonepkg.py validate <stage 目录 | 包.tpk>
  phonepkg.py upload <包.tpk> [--server URL] [--token TOKEN] [--force]
  phonepkg.py delete <应用 id> [versionCode] [--arch ARCH] [--server URL] [--token TOKEN]

服务器地址依次取：--server、环境变量 PHONE_SERVER_URL、配置文件、http://127.0.0.1:8000。
token 依次取：--token、环境变量 PHONE_UPLOAD_TOKEN、配置文件。
配置文件是 $XDG_CONFIG_HOME/phone/phonepkg.json（默认 ~/.config/phone/phonepkg.json），
内容形如 {"server": "http://192.168.31.10:8000", "token": "..."}。
"""

from __future__ import annotations

import argparse
import json
import os
import sys
import tempfile
import urllib.error
import urllib.parse
import urllib.request
import uuid
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import tpk  # noqa: E402

DEFAULT_SERVER = "http://127.0.0.1:8000"


def config_file() -> Path:
    base = os.environ.get("XDG_CONFIG_HOME") or Path.home() / ".config"
    return Path(base) / "phone" / "phonepkg.json"


def load_config() -> dict:
    path = config_file()
    if not path.is_file():
        return {}
    try:
        cfg = json.loads(path.read_text())
    except ValueError as e:
        raise SystemExit(f"phonepkg: bad config file {path}: {e}")
    return cfg if isinstance(cfg, dict) else {}


def package_name(manifest: tpk.Manifest) -> str:
    return f"{manifest.id}-{manifest.versionCode}-{manifest.arch}.tpk"


def cmd_pack(args) -> None:
    stage = Path(args.stage)
    manifest = tpk.parse_manifest((stage / "manifest.json").read_bytes()) \
        if (stage / "manifest.json").is_file() else None
    out = Path(args.output) if args.output else Path(package_name(manifest) if manifest else "app.tpk")
    package = tpk.pack(stage, out)
    m = package.manifest
    print(f"packed {m.id} {m.version} ({m.versionCode}, {m.arch}) -> {out}")


def cmd_validate(args) -> None:
    target = Path(args.target)
    if target.is_dir():
        # 打到临时文件再按包的规则读一遍，和服务器看到的完全一致
        with tempfile.TemporaryDirectory() as tmp:
            package = tpk.pack(target, Path(tmp) / "check.tpk")
    else:
        package = tpk.read_package(target)
    m = package.manifest
    print(f"ok: {m.id} {m.version} ({m.versionCode}, {m.arch})")


def _multipart(field: str, filename: str, data: bytes) -> tuple[bytes, str]:
    boundary = uuid.uuid4().hex
    head = (f"--{boundary}\r\n"
            f'Content-Disposition: form-data; name="{field}"; filename="{filename}"\r\n'
            "Content-Type: application/gzip\r\n\r\n").encode()
    tail = f"\r\n--{boundary}--\r\n".encode()
    return head + data + tail, f"multipart/form-data; boundary={boundary}"


def server_and_token(args) -> tuple[str, str]:
    cfg = load_config()
    server = (args.server or os.environ.get("PHONE_SERVER_URL") or cfg.get("server") or DEFAULT_SERVER).rstrip("/")
    token = args.token or os.environ.get("PHONE_UPLOAD_TOKEN") or cfg.get("token")
    if not token:
        raise SystemExit("phonepkg: no upload token: use --token, PHONE_UPLOAD_TOKEN or "
                         f"{config_file()}")
    return server, token


def send(req: urllib.request.Request, server: str, timeout: float, action: str, hints: dict[int, str] | None = None) -> bytes:
    """发请求，失败时以 HTTP 状态码和服务器给的 detail 退出。"""
    try:
        with urllib.request.urlopen(req, timeout=timeout) as resp:
            return resp.read()
    except urllib.error.HTTPError as e:
        detail = e.read().decode(errors="replace")
        try:
            detail = json.loads(detail).get("detail", detail)
        except (ValueError, AttributeError):
            pass
        raise SystemExit(f"phonepkg: {action} failed: HTTP {e.code}: {detail}{(hints or {}).get(e.code, '')}")
    except urllib.error.URLError as e:
        raise SystemExit(f"phonepkg: cannot reach {server}: {e.reason}")


def cmd_upload(args) -> None:
    server, token = server_and_token(args)
    path = Path(args.package)
    package = tpk.read_package(path)  # 先在本地挡掉坏包
    body, content_type = _multipart("file", path.name, path.read_bytes())
    url = f"{server}/api/v1/apps" + ("?force=1" if args.force else "")
    req = urllib.request.Request(url, data=body, method="POST", headers={
        "Content-Type": content_type,
        "Authorization": f"Bearer {token}",
    })
    info = json.loads(send(req, server, args.timeout, "upload", {409: " (use --force to overwrite)"}))
    m = package.manifest
    print(f"uploaded {m.id} {m.version} ({m.versionCode}, {m.arch}) to {server}: "
          f"{info['size']} bytes, sha256 {info['sha256']}")


def cmd_delete(args) -> None:
    server, token = server_and_token(args)
    app_id = urllib.parse.quote(args.app_id, safe="")
    path = f"/api/v1/apps/{app_id}" + (f"/{args.version_code}" if args.version_code is not None else "")
    query = f"?arch={urllib.parse.quote(args.arch)}" if args.arch else ""
    req = urllib.request.Request(server + path + query, method="DELETE",
                                 headers={"Authorization": f"Bearer {token}"})
    send(req, server, args.timeout, "delete")
    what = args.app_id + (f" versionCode {args.version_code}" if args.version_code is not None else " (all versions)")
    print(f"deleted {what}" + (f" ({args.arch})" if args.arch else "") + f" from {server}")


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(prog="phonepkg", description="打包、校验、上传 .tpk 应用包")
    sub = parser.add_subparsers(dest="command", required=True)

    p = sub.add_parser("pack", help="把 stage 目录打成 .tpk")
    p.add_argument("stage")
    p.add_argument("-o", "--output", help="输出路径，默认 <id>-<versionCode>-<arch>.tpk")
    p.set_defaults(func=cmd_pack)

    p = sub.add_parser("validate", help="校验 stage 目录或 .tpk")
    p.add_argument("target")
    p.set_defaults(func=cmd_validate)

    p = sub.add_parser("upload", help="上传 .tpk 到服务器")
    p.add_argument("package")
    p.add_argument("--server")
    p.add_argument("--token")
    p.add_argument("--force", action="store_true", help="覆盖服务器上相同 versionCode 的包")
    p.add_argument("--timeout", type=float, default=120)
    p.set_defaults(func=cmd_upload)

    p = sub.add_parser("delete", help="从服务器下架某个版本或整个应用")
    p.add_argument("app_id")
    p.add_argument("version_code", nargs="?", type=int, help="不给时下架整个应用")
    p.add_argument("--arch", help="只下架这个架构，默认全部")
    p.add_argument("--server")
    p.add_argument("--token")
    p.add_argument("--timeout", type=float, default=30)
    p.set_defaults(func=cmd_delete)

    args = parser.parse_args(argv)
    try:
        args.func(args)
    except tpk.PackageError as e:
        print(f"phonepkg: {e}", file=sys.stderr)
        return 1
    except OSError as e:
        print(f"phonepkg: {e}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
