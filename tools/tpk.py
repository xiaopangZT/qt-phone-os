"""`.tpk` 应用包格式（tar.gz，见 ADR 0003、DESIGN §4）。

只依赖标准库：打包工具 phonepkg.py 和服务器共用这一份校验逻辑。
manifest 规则与 launcher/core/appmanifest.cpp 保持一致。
"""

from __future__ import annotations

import gzip
import io
import json
import os
import re
import tarfile
import zlib
from dataclasses import dataclass
from pathlib import Path

ARCHES = ("aarch64", "x86_64")
# 包里只收这些顶层内容（DESIGN §4.1）
PACKAGE_DIRS = ("bin", "lib", "res")

_ID_RE = re.compile(r"^[a-z0-9_]+(\.[a-z0-9_]+)+$")


class PackageError(ValueError):
    """manifest 或包内容不合法。"""


def is_valid_id(app_id: str) -> bool:
    return len(app_id) <= 128 and _ID_RE.fullmatch(app_id) is not None


def is_safe_relative_path(path: str) -> bool:
    if not path or path.startswith("/") or "\\" in path:
        return False
    return ".." not in path.split("/")


def _string(m: dict, key: str, required: bool) -> str:
    v = m.get(key)
    if v is None:
        if required:
            raise PackageError(f"missing field '{key}'")
        return ""
    if not isinstance(v, str):
        raise PackageError(f"field '{key}' must be a string")
    if required and not v.strip():
        raise PackageError(f"field '{key}' must not be empty")
    return v


def _int(m: dict, key: str, required: bool, minimum: int) -> int | None:
    v = m.get(key)
    if v is None:
        if required:
            raise PackageError(f"missing field '{key}'")
        return None
    # JSON 里的 1.0 在 Qt 里也算整数；bool 在 Python 里是 int 的子类，要排除
    if isinstance(v, bool) or not isinstance(v, (int, float)) or v != int(v) or v < minimum:
        raise PackageError(f"field '{key}' must be an integer >= {minimum}")
    return int(v)


@dataclass(frozen=True)
class Manifest:
    id: str
    name: str
    version: str
    versionCode: int
    exec: str
    arch: str
    icon: str = ""
    minSystemVersion: int | None = None
    description: str = ""

    def to_dict(self) -> dict:
        d = {
            "id": self.id,
            "name": self.name,
            "version": self.version,
            "versionCode": self.versionCode,
            "exec": self.exec,
            "icon": self.icon,
            "arch": self.arch,
            "description": self.description,
        }
        if self.minSystemVersion is not None:
            d["minSystemVersion"] = self.minSystemVersion
        return d


def parse_manifest(raw: bytes) -> Manifest:
    try:
        m = json.loads(raw)
    except (ValueError, UnicodeDecodeError) as e:
        raise PackageError(f"invalid JSON: {e}") from None
    if not isinstance(m, dict):
        raise PackageError("manifest must be a JSON object")
    manifest = Manifest(
        id=_string(m, "id", True),
        name=_string(m, "name", True),
        version=_string(m, "version", True),
        versionCode=_int(m, "versionCode", True, 1),
        exec=_string(m, "exec", True),
        icon=_string(m, "icon", False),
        arch=_string(m, "arch", True),
        minSystemVersion=_int(m, "minSystemVersion", False, 0),
        description=_string(m, "description", False),
    )
    if not is_valid_id(manifest.id):
        raise PackageError(f"invalid id '{manifest.id}'")
    if not is_safe_relative_path(manifest.exec):
        raise PackageError(f"unsafe exec path '{manifest.exec}'")
    if manifest.icon and not is_safe_relative_path(manifest.icon):
        raise PackageError(f"unsafe icon path '{manifest.icon}'")
    if manifest.arch not in ARCHES:
        raise PackageError(f"unknown arch '{manifest.arch}'")
    return manifest


@dataclass(frozen=True)
class Package:
    manifest: Manifest
    icon: bytes | None


def _member_name(member: tarfile.TarInfo) -> str:
    name = member.name
    while name.startswith("./"):
        name = name[2:]
    return name.rstrip("/")


def _check_member(member: tarfile.TarInfo) -> str:
    name = _member_name(member)
    if not is_safe_relative_path(name):
        raise PackageError(f"unsafe path in package: '{member.name}'")
    if member.issym():
        target = member.linkname
        # 链接只能指向包内的相对路径
        base = os.path.dirname(name)
        resolved = os.path.normpath(os.path.join(base, target))
        if target.startswith("/") or resolved.startswith("..") or not is_safe_relative_path(resolved):
            raise PackageError(f"unsafe symlink in package: '{name}' -> '{target}'")
    elif not (member.isfile() or member.isdir()):
        raise PackageError(f"unsupported entry type in package: '{name}'")
    return name


def read_package(source: str | os.PathLike | io.BufferedIOBase) -> Package:
    """读取并校验 .tpk：所有路径安全、manifest 合法、exec 和 icon 在包里。"""
    try:
        if isinstance(source, (str, os.PathLike)):
            tar = tarfile.open(source, mode="r:gz")
        else:
            tar = tarfile.open(fileobj=source, mode="r:gz")
    except (tarfile.TarError, OSError, EOFError) as e:
        raise PackageError(f"not a tar.gz package: {e}") from None

    with tar:
        try:
            members = {}
            for member in tar:
                members[_check_member(member)] = member
        except (tarfile.TarError, OSError, EOFError, zlib.error) as e:
            raise PackageError(f"corrupt package: {e}") from None

        def read(name: str) -> bytes:
            member = members.get(name)
            if member is None or not member.isfile():
                raise PackageError(f"'{name}' missing from package")
            return tar.extractfile(member).read()

        manifest = parse_manifest(read("manifest.json"))
        exec_member = members.get(manifest.exec)
        if exec_member is None or not (exec_member.isfile() or exec_member.issym()):
            raise PackageError(f"exec '{manifest.exec}' missing from package")
        icon = read(manifest.icon) if manifest.icon else None
    return Package(manifest, icon)


def _package_entries(stage_dir: Path, manifest: Manifest) -> list[Path]:
    """stage 目录里要打进包的文件，按路径排序，保证输出可复现。"""
    entries = [stage_dir / "manifest.json"]
    if manifest.icon:
        icon = stage_dir / manifest.icon
        if not icon.is_file():
            raise PackageError(f"icon '{manifest.icon}' not found in {stage_dir}")
        entries.append(icon)
    for top in PACKAGE_DIRS:
        root = stage_dir / top
        if root.is_dir():
            entries.append(root)
            entries.extend(sorted(root.rglob("*")))
    return entries


def pack(stage_dir: str | os.PathLike, out_path: str | os.PathLike) -> Package:
    """把 stage 目录（manifest.json、icon、bin/、lib/、res/）打成 .tpk。

    时间戳、属主固定，相同输入得到相同字节，sha256 可复现。
    """
    stage_dir = Path(stage_dir)
    manifest_file = stage_dir / "manifest.json"
    if not manifest_file.is_file():
        raise PackageError(f"manifest.json not found in {stage_dir}")
    manifest = parse_manifest(manifest_file.read_bytes())
    exec_path = stage_dir / manifest.exec
    if not exec_path.is_file():
        raise PackageError(f"exec '{manifest.exec}' not found in {stage_dir}")
    if not os.access(exec_path, os.X_OK):
        raise PackageError(f"exec '{manifest.exec}' is not executable")

    out_path = Path(out_path)
    out_path.parent.mkdir(parents=True, exist_ok=True)
    tmp = out_path.with_name(out_path.name + ".part")
    with open(tmp, "wb") as raw:
        with gzip.GzipFile(filename="", mode="wb", fileobj=raw, mtime=0) as gz:
            with tarfile.open(fileobj=gz, mode="w", format=tarfile.GNU_FORMAT) as tar:
                for path in _package_entries(stage_dir, manifest):
                    info = tar.gettarinfo(str(path), arcname=path.relative_to(stage_dir).as_posix())
                    _check_member(info)
                    info.uid = info.gid = 0
                    info.uname = info.gname = "root"
                    info.mtime = 0
                    if not info.issym():
                        info.mode = 0o755 if info.isdir() or info.mode & 0o100 else 0o644
                    if info.isfile():
                        with open(path, "rb") as f:
                            tar.addfile(info, f)
                    else:
                        tar.addfile(info)
    os.replace(tmp, out_path)
    return read_package(out_path)
