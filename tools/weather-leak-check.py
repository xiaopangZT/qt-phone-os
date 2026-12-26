#!/usr/bin/env python3
"""检查和风密钥有没有混进暂存区、本分支的提交（相对 main）或安装包。

用法：tools/weather-leak-check.py [安装包.tpk ...]
提交前不带参数运行；上传前带上要上传的安装包。

要搜索的内容从 docs/app-specs/ 里的密钥文件读取。只输出通过或不通过，以及出问题的文件名，
不打印密钥内容。退出码：0 通过，1 不通过（读不到凭据、git 出错也算不通过）。
"""

from __future__ import annotations

import argparse
import base64
import gzip
import io
import re
import subprocess
import sys
import tarfile
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "docs" / "app-specs"
KEY_FILE = SOURCE / "ed25519-private.pem"
INFO_FILE = SOURCE / "qweather.txt"
SIM_CONFIG = ROOT / "build-host" / "sim" / "config" / "weather"

# PKCS#8 里 Ed25519 私钥的固定前缀，后面是 32 字节私钥
ED25519_PREFIX = bytes.fromhex("302e020100300506032b657004220420")
ZLIB_HEADER = re.compile(rb"\x78[\x01\x5e\x9c\xda]")
# libcrypto 里也有 "PRIVATE KEY" 字样，所以必须连着 BEGIN 才算 PEM 私钥
PEM_MARKER = re.compile(rb"BEGIN [A-Z0-9 ]*PRIVATE KEY")


class CheckError(Exception):
    """检查没法进行，按不通过处理。消息里不能有密钥内容。"""


def read_private_key() -> bytes:
    try:
        text = KEY_FILE.read_text("ascii")
    except (OSError, UnicodeError):
        raise CheckError(f"读不到私钥文件 {KEY_FILE.relative_to(ROOT)}") from None
    # 标记拆开写，否则这个脚本自己就通不过检查
    m = re.fullmatch(r"\s*-----BEGIN (?:PRIVATE KEY)-----\s(.*)-----END (?:PRIVATE KEY)-----\s*", text, re.S)
    try:
        der = base64.b64decode("".join(m[1].split()), validate=True) if m else b""
    except ValueError:
        der = b""
    if not der.startswith(ED25519_PREFIX) or len(der) != len(ED25519_PREFIX) + 32:
        raise CheckError(f"{KEY_FILE.relative_to(ROOT)} 不是 PEM 格式的 Ed25519 私钥")
    return der


def read_info() -> dict[str, str]:
    try:
        lines = INFO_FILE.read_text("utf-8-sig").splitlines()
    except (OSError, UnicodeError):
        raise CheckError(f"读不到凭据文件 {INFO_FILE.relative_to(ROOT)}") from None
    info = {k.strip(): v.strip() for k, sep, v in (line.partition("=") for line in lines) if sep}
    missing = [k for k in ("kid", "sub", "host") if not info.get(k)]
    if missing:
        raise CheckError(f"{INFO_FILE.relative_to(ROOT)} 缺少 {'、'.join(missing)}")
    return info


class Scanner:
    def __init__(self):
        der = read_private_key()
        info = read_info()
        seed = der[len(ED25519_PREFIX):]
        texts = [base64.b64encode(der).decode(), base64.b64encode(seed).decode().rstrip("="),
                 base64.urlsafe_b64encode(seed).decode().rstrip("="), seed.hex()]
        texts += [info[k] for k in ("kid", "sub", "iss", "host") if info.get(k)]
        # QStringLiteral 在可执行文件里是 UTF-16；域名和十六进制不分大小写，所以统一按小写比较
        self._needles = [t.lower().encode(enc) for t in texts for enc in ("utf-8", "utf-16-le")]
        self._seed = seed

    def leaks(self, data: bytes) -> bool:
        lower = data.lower()
        return self._seed in data or PEM_MARKER.search(data) is not None or any(n in lower for n in self._needles)

    def leaks_compressed(self, data: bytes) -> bool:
        """rcc 会用 zlib 压缩 qrc 里的文件，直接搜可执行文件搜不到，所以把每一段 zlib 数据都解开再搜。

        交叉工具链的 rcc 只支持 zlib；宿主机的 rcc 可以用 zstd，这里不支持，但只有交叉编译的包才上传。
        """
        view = memoryview(data)
        for m in ZLIB_HEADER.finditer(data):
            try:
                if self.leaks(zlib.decompressobj().decompress(view[m.start():])):
                    return True
            except zlib.error:
                pass  # 只是碰巧长得像 zlib 头
        return False


def git(*args: str, stdin: bytes | None = None) -> bytes:
    r = subprocess.run(["git", "-C", str(ROOT), *args], input=stdin, capture_output=True)
    if r.returncode != 0:
        raise CheckError(f"git {args[0]} 执行失败")
    return r.stdout


def read_objects(shas: list[str]):
    """依次产出每个 git 对象的 (类型, 内容)。"""
    out = git("cat-file", "--batch", stdin="".join(s + "\n" for s in shas).encode())
    pos = 0
    for sha in shas:
        end = out.index(b"\n", pos)
        header = out[pos:end].decode().split()
        if len(header) != 3:
            raise CheckError("读不到 git 对象")
        size = int(header[2])
        yield header[1], out[end + 1:end + 1 + size]
        pos = end + 1 + size + 1


def check_staged(scanner: Scanner) -> list[str]:
    fields = git("diff", "--cached", "--raw", "-z", "--no-renames", "--no-abbrev", "--diff-filter=d").split(b"\0")
    entries = []
    for meta, path in zip(fields[::2], fields[1::2]):
        _, mode, _, sha, status = meta.decode().split()
        if status == "U":
            raise CheckError("暂存区有未解决的冲突")
        if mode != "160000":  # 子模块只有提交号，没有内容
            entries.append((sha, path))
    problems = []
    for (_, path), (_, data) in zip(entries, read_objects([sha for sha, _ in entries])):
        if scanner.leaks(data) or scanner.leaks(path):
            problems.append(f"暂存区：{show(scanner, path)}")
    return problems


def check_commits(scanner: Scanner) -> list[str]:
    """搜索不在 main 上的全部 git 对象：提交（含提交信息）、目录（含文件名）和文件内容。"""
    try:
        git("rev-parse", "--verify", "--quiet", "main^{commit}")
    except CheckError:
        raise CheckError("找不到 main 分支，没法确定要检查哪些提交") from None
    entries = [line.partition(b" ") for line in git("rev-list", "--objects", "main..HEAD").splitlines()]
    problems = []
    for (sha, _, path), (kind, data) in zip(entries, read_objects([e[0].decode() for e in entries])):
        if not scanner.leaks(data):
            continue
        if kind == "commit":
            problems.append(f"提交 {sha.decode()[:10]}：提交信息")
        elif kind == "tree":
            problems.append(f"本分支的提交：{show(scanner, path) or '根目录'} 里的文件名")
        else:
            problems.append(f"本分支的提交：{show(scanner, path)}")
    return problems


def check_ignored() -> list[str]:
    """密钥文件（本机的源文件和仿真目录里的副本）都要被 git 忽略；已经加进 git 的也算没有忽略。"""
    problems = []
    for path in [KEY_FILE, INFO_FILE, *(SIM_CONFIG / f.name for f in (KEY_FILE, INFO_FILE))]:
        r = subprocess.run(["git", "-C", str(ROOT), "check-ignore", "-q", str(path)], capture_output=True)
        if r.returncode != 0:
            problems.append(f"{path.relative_to(ROOT)} 没有被 git 忽略")
    return problems


def check_package(scanner: Scanner, package: Path) -> list[str]:
    try:
        raw = gzip.decompress(package.read_bytes())
        with tarfile.open(fileobj=io.BytesIO(raw)) as tar:
            files = [(m.name, tar.extractfile(m).read()) for m in tar if m.isreg()]
    except (OSError, EOFError, zlib.error, tarfile.TarError):
        raise CheckError(f"打不开安装包 {package.name}") from None
    if not files:
        raise CheckError(f"安装包 {package.name} 里没有文件")
    problems = []
    for name, data in files:
        encoded = name.encode("utf-8", "surrogateescape")
        if scanner.leaks(encoded) or scanner.leaks(data) or scanner.leaks_compressed(data):
            problems.append(f"{package.name}：{show(scanner, encoded)}")
    if not problems and scanner.leaks(raw):  # 目录名、链接、包尾的多余数据等
        problems.append(f"{package.name}：文件以外的部分")
    return problems


def show(scanner: Scanner, path: bytes) -> str:
    return "（文件名里有密钥，不显示）" if scanner.leaks(path) else path.decode("utf-8", "replace")


def main() -> int:
    parser = argparse.ArgumentParser(description="检查和风密钥有没有混进暂存区、本分支的提交或安装包")
    parser.add_argument("packages", nargs="*", type=Path, metavar="安装包.tpk")
    parser.add_argument("--credentials-only", action="store_true",
                        help="只检查密钥文件是否齐全、格式是否正确（weather-key.sh 用）")
    args = parser.parse_args()
    try:
        scanner = Scanner()
        if args.credentials_only:
            return 0
        problems = check_ignored() + check_staged(scanner) + check_commits(scanner)
        for package in args.packages:
            problems += check_package(scanner, package)
    except CheckError as e:
        problems = [str(e)]
    for p in problems:
        print(f"  {p}")
    print("泄露检查：不通过" if problems else "泄露检查：通过")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
