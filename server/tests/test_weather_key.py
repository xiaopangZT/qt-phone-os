"""和风密钥的两条命令：tools/weather-key.sh（放置）和 tools/weather-leak-check.py（泄露检查）。

脚本会被复制到临时 git 仓库里运行，密钥都是现场生成的假密钥。这个文件里不能出现任何真实密钥内容。
"""

import base64
import gzip
import io
import os
import shutil
import signal
import stat
import subprocess
import tarfile
import time
import zlib
from pathlib import Path

import pytest

TOOLS = Path(__file__).resolve().parents[2] / "tools"

KID, SUB, ISS, HOST = "FAKEKID123", "FAKESUB456", "FAKEISS789", "fakehost99.re.example.com"
CREDENTIALS = f"kid={KID}\nsub={SUB}\niss={ISS}\nhost={HOST}\n"


class Repo:
    """带一个 main 提交、当前在功能分支上的临时仓库。"""

    def __init__(self, root: Path):
        self.root = root
        self.source = root / "docs" / "app-specs"
        self.source.mkdir(parents=True)
        (root / "tools").mkdir()
        for name in ("weather-key.sh", "weather-leak-check.py"):
            shutil.copy(TOOLS / name, root / "tools" / name)
        self.pem = self.source / "ed25519-private.pem"
        subprocess.run(["openssl", "genpkey", "-algorithm", "ed25519", "-out", self.pem], check=True)
        self.key_body = self.pem.read_text().splitlines()[1]
        self.info = self.source / "qweather.txt"
        self.info.write_text(CREDENTIALS)
        self.git("init", "-q", "-b", "main")
        self.git("config", "user.name", "t")
        self.git("config", "user.email", "t@example.com")
        (root / ".gitignore").write_text("/build-*/\n/docs/app-specs/\n")
        self.commit("初始提交")
        self.git("checkout", "-q", "-b", "feature")

    def git(self, *args):
        return subprocess.run(["git", "-C", self.root, *args], check=True, capture_output=True, text=True).stdout

    def write(self, path, content):
        p = self.root / path
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_bytes(content if isinstance(content, bytes) else content.encode())

    def commit(self, message):
        self.git("add", "-A")
        self.git("commit", "-q", "--allow-empty", "-m", message)

    def secrets(self):
        return [self.key_body, KID, SUB, ISS, HOST]

    def run(self, tool, *args, env=None):
        r = subprocess.run([self.root / "tools" / tool, *map(str, args)], capture_output=True, text=True,
                           cwd="/", env={**os.environ, **(env or {})})
        for secret in self.secrets():
            assert secret not in r.stdout + r.stderr, "输出里有密钥"
        return r

    def check(self, *packages):
        return self.run("weather-leak-check.py", *packages)


@pytest.fixture
def repo(tmp_path):
    return Repo(tmp_path / "repo")


def assert_leak(result, where):
    assert result.returncode == 1, result.stdout + result.stderr
    assert "不通过" in result.stdout
    assert where in result.stdout


# ---- 泄露检查 ----

def test_clean_repo_passes(repo):
    repo.write("a.txt", "hello")
    repo.commit("加一个文件")
    repo.write("b.txt", "world")
    repo.git("add", "b.txt")
    r = repo.check()
    assert r.returncode == 0, r.stdout + r.stderr
    assert "不通过" not in r.stdout and "通过" in r.stdout


@pytest.mark.parametrize("secret", ["key", "kid", "sub", "iss", "host", "pem-marker"])
def test_staged_secret_is_found(repo, secret):
    text = {"key": repo.key_body, "kid": KID, "sub": SUB, "iss": ISS, "host": f"https://{HOST.upper()}/x",
            "pem-marker": "-----BEGIN " + "PRIVATE KEY-----"}[secret]
    repo.write("src/config.cpp", f'auto s = "{text}";')
    repo.git("add", "-A")
    assert_leak(repo.check(), "src/config.cpp")


def test_secret_in_commits_is_found_even_after_removal(repo):
    repo.write("old.txt", f"x {SUB} y")
    repo.commit("误提交")
    repo.git("rm", "-q", "old.txt")
    repo.commit("删掉")
    assert_leak(repo.check(), "old.txt")


def test_secret_in_commit_message_is_found(repo):
    repo.commit(f"换成新的 {KID}")
    r = repo.check()
    assert_leak(r, repo.git("rev-parse", "--short=10", "HEAD").strip())


def test_secret_in_file_name_is_found_but_not_printed(repo):
    repo.write(f"dir/{KID}.txt", "x")
    repo.git("add", "-A")
    assert_leak(repo.check(), "不显示")  # Repo.run 会检查输出里没有密钥
    repo.commit("提交")
    assert_leak(repo.check(), "dir")


def test_binary_and_utf16_content_is_searched(repo):
    repo.write("a.bin", b"\0\1\2" + HOST.encode("utf-16-le") + b"\0")
    repo.git("add", "-A")
    assert_leak(repo.check(), "a.bin")
    der = base64.b64decode(repo.key_body)
    repo.write("a.bin", b"\0\1" + der[16:] + b"\2")  # 只有 32 字节私钥本体
    repo.git("add", "-A")
    assert_leak(repo.check(), "a.bin")


def test_only_commits_not_on_main_are_searched(repo):
    repo.git("checkout", "-q", "main")
    repo.write("old.txt", KID)
    repo.commit("main 上的提交")
    repo.git("checkout", "-q", "-B", "feature")
    assert repo.check().returncode == 0


def test_missing_main_branch_fails(repo):
    repo.git("branch", "-D", "main")
    assert_leak(repo.check(), "main")


# ---- 读不到凭据时不能误报为通过 ----

@pytest.mark.parametrize("name", ["ed25519-private.pem", "qweather.txt"])
def test_missing_credential_file_fails(repo, name):
    (repo.source / name).unlink()
    assert_leak(repo.check(), name)


@pytest.mark.parametrize("key", ["kid", "sub", "host"])
def test_incomplete_credentials_fail(repo, key):
    repo.info.write_text("".join(l for l in CREDENTIALS.splitlines(True) if not l.startswith(key)))
    assert_leak(repo.check(), key)


def test_iss_is_optional(repo):
    repo.info.write_text(CREDENTIALS.replace(f"iss={ISS}\n", ""))
    assert repo.check().returncode == 0


@pytest.mark.parametrize("content", ["", "not a key", "-----BEGIN PUBLIC KEY-----\nAAAA\n-----END PUBLIC KEY-----\n"])
def test_invalid_private_key_fails(repo, content):
    repo.pem.write_text(content)
    assert_leak(repo.check(), "ed25519-private.pem")


@pytest.mark.parametrize("line", [f'kid="{KID}"', f"kid={KID} # 备注", f"host=https://{HOST}/", f"ISS={ISS}",
                                  f"iss: {ISS}", "iss=", f"kid={KID}"])
def test_unrecognized_credential_line_fails(repo, line):
    """写法不认识时，搜索的就不是真正的密钥，所以必须报错（最后一项是重复的字段）。"""
    key = line[:4].lower().rstrip("=:")
    repo.info.write_text("".join(l for l in CREDENTIALS.splitlines(True) if not l.startswith(key)) + line + "\n"
                         + (line if line == f"kid={KID}" else ""))
    assert_leak(repo.check(), "qweather.txt 第")


def test_comments_and_blank_lines_in_credentials_are_allowed(repo):
    repo.info.write_text("# 和风凭据\n\n" + CREDENTIALS.replace("=", " = "))
    assert repo.check().returncode == 0


# ---- 换了写法的密钥 ----

def b64url(data):
    return base64.urlsafe_b64encode(data).decode().rstrip("=")


@pytest.mark.parametrize("form", ["jwt", "xxd-pem", "c-array-seed", "wrapped-body", "base64-of-pem", "gzip", "zlib"])
def test_reencoded_secret_is_found(repo, form):
    pem, seed = repo.pem.read_bytes(), base64.b64decode(repo.key_body)[16:]
    c_array = lambda data: ",\n  ".join(", ".join(f"0x{b:02x}" for b in data[i:i + 12])
                                         for i in range(0, len(data), 12)).encode()
    data = {
        # 凭据标识不是这一份的 JWT 也要拦下
        "jwt": ".".join([b64url(b'{"alg":"EdDSA","kid":"OTHER"}'), b64url(b'{"sub":"OTHER","iat":1}'),
                         b64url(bytes(range(64)))]).encode(),
        "xxd-pem": c_array(pem),
        "c-array-seed": c_array(seed),
        "wrapped-body": f'"{repo.key_body[:30]}"\n  "{repo.key_body[30:]}"'.encode(),
        "base64-of-pem": base64.encodebytes(b"x" + pem),
        "gzip": gzip.compress(pem),
        "zlib": b"abcd" + zlib.compress(b"text " * 50 + KID.encode()),
    }[form]
    repo.write("a.dat", data)
    repo.git("add", "-A")
    assert_leak(repo.check(), "a.dat")
    repo.commit("提交")
    assert_leak(repo.check(), "a.dat")


def test_wrapped_secret_containing_0x_is_found(repo):
    """搜 C 数组时会去掉 0x，不能因此漏掉本身含有 0x 的密钥。"""
    repo.info.write_text(CREDENTIALS.replace(KID, "FAKE0xKID123"))
    repo.write("a.txt", '"FAKE0xK"\n"ID123"')
    repo.git("add", "-A")
    assert_leak(repo.check(), "a.txt")


# ---- 密钥源文件必须被忽略 ----

def test_key_files_not_ignored_fail(repo):
    (repo.root / ".gitignore").write_text("/build-*/\n")
    assert_leak(repo.check(), "docs/app-specs/ed25519-private.pem")


def test_force_added_key_file_fails(repo):
    repo.git("add", "-f", "docs/app-specs/qweather.txt")
    r = repo.check()
    assert_leak(r, "没有被 git 忽略")


# ---- 安装包 ----

def make_tpk(path, files):
    with tarfile.open(path, "w:gz") as tar:
        for name, data in files.items():
            info = tarfile.TarInfo(name)
            info.size = len(data)
            tar.addfile(info, io.BytesIO(data))
    return path


def test_clean_package_passes(repo, tmp_path):
    # libcrypto 里也有这段文字，不能误报
    lib = b"\x7fELF" + bytes(1000) + b"-----BEGIN %s-----\0PRIVATE KEY\0"
    tpk = make_tpk(tmp_path / "app.tpk", {"manifest.json": b"{}", "bin/weather": lib})
    r = repo.check(tpk)
    assert r.returncode == 0, r.stdout


def test_secret_in_any_package_file_is_found(repo, tmp_path):
    clean = make_tpk(tmp_path / "clean.tpk", {"manifest.json": b"{}"})
    for name, data in {"manifest.json": SUB.encode(),
                       "bin/weather": b"\x7fELF\0" + HOST.encode("utf-16-le") + bytes(50),
                       "res/key.pem": repo.pem.read_bytes()}.items():
        tpk = make_tpk(tmp_path / "bad.tpk", {"lib/ok.so": b"ok", name: data})
        r = repo.check(clean, tpk)
        assert_leak(r, name)
        assert "bad.tpk" in r.stdout and "clean.tpk" not in r.stdout


def test_secret_compressed_by_rcc_is_found(repo, tmp_path):
    """rcc 会把 qrc 里的文件用 zlib 压缩后放进可执行文件（4 字节长度 + zlib 流）。"""
    qml = (b"Item { width: 10 }\n" * 100) + f'property string h: "{HOST}"'.encode()
    packed = len(qml).to_bytes(4, "big") + zlib.compress(qml, 9)
    tpk = make_tpk(tmp_path / "a.tpk", {"bin/weather": b"\x7fELF" + b"x\x9c junk" * 20 + packed + bytes(100)})
    assert_leak(repo.check(tpk), "bin/weather")


def test_secret_in_package_file_name_is_found(repo, tmp_path):
    assert_leak(repo.check(make_tpk(tmp_path / "a.tpk", {f"res/{KID}": b"x"})), "不显示")


@pytest.mark.parametrize("content", [None, b"", b"not a package", gzip.compress(b"\0" * 10240)])
def test_unreadable_or_empty_package_fails(repo, tmp_path, content):
    tpk = tmp_path / "a.tpk"
    if content is not None:
        tpk.write_bytes(content)
    assert_leak(repo.check(tpk), "a.tpk")


def test_secret_in_package_name_is_not_printed(repo, tmp_path):
    broken = tmp_path / f"{KID}.tpk"
    broken.write_bytes(b"broken")
    assert_leak(repo.check(broken), "不显示")
    assert_leak(repo.check(make_tpk(broken, {"a": b"1"})), "不显示")


def test_truncated_package_fails(repo, tmp_path):
    tpk = make_tpk(tmp_path / "a.tpk", {"a": b"1", "bin/x": os.urandom(20000)})
    tpk.write_bytes(tpk.read_bytes()[:-5000])
    assert_leak(repo.check(tpk), "a.tpk")


# ---- 放置密钥 ----

def mode(path):
    return stat.S_IMODE(path.stat().st_mode)


@pytest.fixture
def board(tmp_path):
    """假的 ssh：在本地执行发给板子的命令，把 /opt/phone 换成临时目录。返回 (系统根目录, 环境变量)。"""
    root = tmp_path / "board"
    root.mkdir()
    bin_dir = tmp_path / "bin"
    bin_dir.mkdir()
    ssh = bin_dir / "ssh"
    ssh.write_text(f"""#!/bin/sh
echo "$*" >> {tmp_path}/ssh.log
[ -n "$FAKE_SSH_DOWN" ] && {{ echo "ssh: connect timed out" >&2; exit 255; }}
for last; do :; done
script=$(printf '%s' "$last" | sed 's#/opt/phone#{root}#g')
if [ -n "$FAKE_SSH_CUT" ]; then head -c 700 | sh -c "$script"; else sh -c "$script"; fi
""")
    ssh.chmod(0o755)
    return root, {"PATH": f"{bin_dir}:{os.environ['PATH']}"}


def assert_placed(repo, config):
    assert sorted(p.name for p in config.iterdir()) == ["ed25519-private.pem", "qweather.txt"]
    assert (config / "ed25519-private.pem").read_bytes() == repo.pem.read_bytes()
    assert (config / "qweather.txt").read_bytes() == repo.info.read_bytes()
    assert mode(config) == 0o700
    assert [mode(p) for p in config.iterdir()] == [0o600, 0o600]


def test_place_on_host(repo):
    repo.pem.chmod(0o644)  # 源文件权限不对也要收紧
    r = repo.run("weather-key.sh", "host")
    assert r.returncode == 0, r.stderr
    assert_placed(repo, repo.root / "build-host/sim/config/weather")
    assert repo.check().returncode == 0


def test_place_on_board_keeps_other_config_and_hides_secrets_from_command_line(repo, board, tmp_path):
    root, env = board
    (root / "config").mkdir()
    (root / "config" / "phone.conf").write_text("[store]\n")
    r = repo.run("weather-key.sh", "tspi", env=env)
    assert r.returncode == 0, r.stderr
    assert_placed(repo, root / "config/weather")
    assert (root / "config" / "phone.conf").read_text() == "[store]\n"
    log = (tmp_path / "ssh.log").read_text()
    assert not [s for s in repo.secrets() if s in log]


def test_placing_again_replaces_old_key_and_tightens_permissions(repo):
    config = repo.root / "build-host/sim/config/weather"
    config.mkdir(parents=True, mode=0o755)
    (config / "qweather.txt").write_text("old")
    assert repo.run("weather-key.sh", "host").returncode == 0
    assert_placed(repo, config)


@pytest.mark.parametrize("target", ["host", "tspi"])
@pytest.mark.parametrize("break_it, message", [
    (lambda r: r.pem.unlink(), "ed25519-private.pem"),
    (lambda r: r.info.unlink(), "qweather.txt"),
    (lambda r: r.info.write_text(f"kid={KID}\nsub={SUB}\n"), "host"),
    (lambda r: r.pem.write_text("garbage"), "ed25519-private.pem"),
])
def test_bad_source_is_reported_and_nothing_is_written(repo, board, target, break_it, message):
    root, env = board
    break_it(repo)
    r = repo.run("weather-key.sh", target, env=env)
    assert r.returncode != 0
    assert message in r.stderr
    assert not (repo.root / "build-host").exists() and not list(root.iterdir())


def test_unreachable_board_is_reported(repo, board):
    root, env = board
    r = repo.run("weather-key.sh", "tspi", env={**env, "FAKE_SSH_DOWN": "1"})
    assert r.returncode != 0 and "连不上" in r.stderr
    assert not list(root.iterdir())


def test_interrupted_transfer_leaves_old_key_untouched(repo, board):
    root, env = board
    assert repo.run("weather-key.sh", "tspi", env=env).returncode == 0
    old = repo.info.read_bytes()
    repo.info.write_text(CREDENTIALS + "# 新的\n")
    r = repo.run("weather-key.sh", "tspi", env={**env, "FAKE_SSH_CUT": "1"})
    assert r.returncode != 0
    config = root / "config/weather"
    assert sorted(p.name for p in config.iterdir()) == ["ed25519-private.pem", "qweather.txt"]
    assert (config / "qweather.txt").read_bytes() == old


@pytest.mark.parametrize("sig", [signal.SIGINT, signal.SIGTERM, signal.SIGHUP, signal.SIGKILL])
def test_killed_placement_leaves_no_copy_behind(repo, tmp_path, sig):
    """中途被杀时清掉临时文件；SIGKILL 和断电来不及清，由下一次放置清掉。"""
    bin_dir = tmp_path / "slow"
    bin_dir.mkdir()
    (bin_dir / "sync").write_text(f"#!/bin/sh\ntouch {tmp_path}/reached\nsleep 10\n")
    (bin_dir / "sync").chmod(0o755)
    proc = subprocess.Popen([repo.root / "tools/weather-key.sh", "host"], start_new_session=True,
                            preexec_fn=lambda: signal.signal(signal.SIGINT, signal.SIG_DFL),  # 后台运行时会继承“忽略”
                            stderr=subprocess.DEVNULL, env={**os.environ, "PATH": f"{bin_dir}:{os.environ['PATH']}"})
    deadline = time.monotonic() + 10
    while not (tmp_path / "reached").exists() and time.monotonic() < deadline:
        time.sleep(0.02)
    config = repo.root / "build-host/sim/config"
    assert list(config.glob(".weather.*"))
    os.killpg(proc.pid, sig)
    assert proc.wait(10) != 0
    if sig == signal.SIGKILL:
        assert repo.run("weather-key.sh", "host").returncode == 0
    deadline = time.monotonic() + 5  # 子进程的清理可能比父进程退出稍晚
    while list(config.glob(".weather.*")) and time.monotonic() < deadline:
        time.sleep(0.02)
    assert not list(config.glob(".weather.*"))


@pytest.mark.parametrize("args", [[], ["nowhere"], ["host", "tspi"]])
def test_wrong_target_shows_usage(repo, args):
    r = repo.run("weather-key.sh", *args)
    assert r.returncode == 2 and "用法" in r.stderr
