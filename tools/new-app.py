#!/usr/bin/env python3
"""从 apps/_template 生成一个新应用。只依赖标准库。

  tools/new-app.py <应用 id> <显示名> [--dir 目录名] [--apps-dir 目录]

  tools/new-app.py com.xpang.notes 便签          # 生成 apps/notes，可执行文件也叫 notes

目录名默认取 id 的最后一段，同时用作 CMake target 和可执行文件名。
顶层 CMakeLists.txt 会自动发现 apps/ 下的应用（跳过 _ 开头的目录），生成后直接构建即可。
"""

from __future__ import annotations

import argparse
import re
import shutil
import sys
import tempfile
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
TEMPLATE = REPO / "apps" / "_template"

# 模板里的占位字样 → 新应用的值。按顺序替换：id 包含 target 名，必须先换
TEMPLATE_ID = "com.example.apptemplate"
TEMPLATE_NAME = "App Template"
TEMPLATE_TARGET = "apptemplate"

ID_RE = re.compile(r"^[a-z0-9_]+(\.[a-z0-9_]+)+$")  # 与 appmanifest.cpp、PhoneApp.cmake 一致
TARGET_RE = re.compile(r"^[a-z_][a-z0-9_]*$")
# 显示名会进 CMake 的引号参数（; 分列表，$ 展开）、configure_file @ONLY（@）、JSON 和 QML 字符串
BAD_NAME_RE = re.compile(r'[\x00-\x1f\x7f";$@\\]')
# 和整个工程里已有的 CMake target 重名会让顶层配置失败；PhoneApp.cmake 还会为每个应用生成 <target>_package/_upload
RESERVED_TARGETS = {"launcher", "phonecore", "phonesdk", "upload", "phone_package"}
RESERVED_SUFFIXES = ("_package", "_upload")
RESERVED_PREFIXES = ("tst_",)
PLACEHOLDER_RE = re.compile("|".join(map(re.escape, [TEMPLATE_ID, TEMPLATE_NAME, TEMPLATE_TARGET])))
TEXT_SUFFIXES = {".txt", ".cpp", ".h", ".qml", ".qrc", ".md", ".js", ".json"}


def fail(message: str) -> None:
    raise SystemExit(f"new-app: {message}")


def existing_apps(apps_dir: Path) -> tuple[set[str], set[str]]:
    """apps/ 下已有应用（不含 _ . 开头的目录）的 target 名和 id。"""
    targets: set[str] = set()
    ids: set[str] = set()
    for lists in apps_dir.glob("*/CMakeLists.txt"):
        if lists.parent.name.startswith(("_", ".")):
            continue
        text = lists.read_text(encoding="utf-8", errors="replace")
        targets.update(re.findall(r"add_executable\(\s*([A-Za-z0-9_]+)", text))
        ids.update(re.findall(r"\bID\s+([a-z0-9_.]+)", text))
    return targets, ids


def generate(app_id: str, name: str, target: str, apps_dir: Path) -> Path:
    if not ID_RE.match(app_id):
        fail(f"invalid id '{app_id}': lowercase reverse-domain, e.g. com.xpang.notes")
    if not TARGET_RE.match(target):
        fail(f"invalid directory/target name '{target}': [a-z_][a-z0-9_]*, use --dir")
    if (target in RESERVED_TARGETS or target.endswith(RESERVED_SUFFIXES)
            or target.startswith(RESERVED_PREFIXES)):
        fail(f"'{target}' clashes with a build target of the project, use --dir")
    if not name.strip() or BAD_NAME_RE.search(name):
        fail('name must be non-empty, one line, without " ; $ @ \\')
    dest = apps_dir / target
    if dest.exists():
        fail(f"{dest} already exists")
    targets, ids = existing_apps(apps_dir)
    if target in targets:
        fail(f"target '{target}' is already used by another app, use --dir")
    if app_id in ids:
        fail(f"id '{app_id}' is already used by another app")

    # 先在旁边生成好再整体改名，失败时不留下半个目录
    apps_dir.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=apps_dir, prefix=".new-app-") as tmp:
        work = Path(tmp) / target
        shutil.copytree(TEMPLATE, work)
        for f in sorted(work.rglob("*")):
            if f.is_file() and f.suffix in TEXT_SUFFIXES:
                # 一次替换完：分几遍 replace 会把前一遍写进去的 id、名称再改一次
                mapping = {TEMPLATE_ID: app_id, TEMPLATE_NAME: name, TEMPLATE_TARGET: target}
                text = PLACEHOLDER_RE.sub(lambda m: mapping[m.group(0)], f.read_text(encoding="utf-8"))
                f.write_text(text, encoding="utf-8")
        work.rename(dest)
    return dest


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(prog="new-app", description="从 apps/_template 生成新应用")
    parser.add_argument("id", help="应用 id，反向域名，例如 com.xpang.notes")
    parser.add_argument("name", help="显示名，例如 便签")
    parser.add_argument("--dir", help="目录名和 CMake target 名，默认取 id 的最后一段")
    parser.add_argument("--apps-dir", type=Path, default=REPO / "apps", help=argparse.SUPPRESS)
    args = parser.parse_args(argv)

    dest = generate(args.id, args.name, args.dir or args.id.rsplit(".", 1)[-1], args.apps_dir)
    print(f"created {dest}")
    print(f"next: cmake --build --preset host && tools/run-host.sh --launch {args.id}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
