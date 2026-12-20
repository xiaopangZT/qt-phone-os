"""phonepkg.py 端到端：打包 → 上传到真实启动的服务器 → 下载 → 比对 SHA256。"""

import hashlib
import json
import os
import socket
import subprocess
import sys
import tarfile
import time
import urllib.error
import urllib.request
from pathlib import Path

import pytest

SERVER_DIR = Path(__file__).resolve().parent.parent
TOOLS_DIR = SERVER_DIR.parent / "tools"
PHONEPKG = TOOLS_DIR / "phonepkg.py"
TOKEN = "e2e-token"


def free_port():
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


@pytest.fixture
def server(tmp_path):
    port = free_port()
    env = dict(os.environ,
               PYTHONPATH=os.pathsep.join([str(SERVER_DIR), str(TOOLS_DIR)]),
               PHONE_SERVER_TOKEN=TOKEN,
               PHONE_SERVER_STORAGE=str(tmp_path / "storage"),
               PHONE_SERVER_DB=str(tmp_path / "apps.db"))
    proc = subprocess.Popen(
        [sys.executable, "-m", "uvicorn", "--factory", "phone_server.app:app_from_env",
         "--host", "127.0.0.1", "--port", str(port), "--log-level", "warning"],
        env=env, cwd=SERVER_DIR)
    url = f"http://127.0.0.1:{port}"
    try:
        deadline = time.monotonic() + 15
        while True:
            try:
                urllib.request.urlopen(f"{url}/api/v1/apps?arch=x86_64", timeout=1)
                break
            except OSError:
                if proc.poll() is not None or time.monotonic() > deadline:
                    raise RuntimeError("server did not start")
                time.sleep(0.1)
        yield url
    finally:
        proc.terminate()
        proc.wait(timeout=10)


def make_stage(root: Path, version_code=1, **overrides) -> Path:
    """模拟 phone_add_app 的输出布局。"""
    stage = root / "com.xpang.hello"
    (stage / "bin").mkdir(parents=True)
    manifest = {"id": "com.xpang.hello", "name": "Hello", "version": "1.0.0",
                "versionCode": version_code, "exec": "bin/hello", "icon": "icon.png",
                "arch": "x86_64", "minSystemVersion": 1, "description": "示例应用"}
    manifest.update(overrides)
    (stage / "manifest.json").write_text(json.dumps(manifest))
    (stage / "icon.png").write_bytes(b"\x89PNG fake")
    exe = stage / "bin" / "hello"
    exe.write_bytes(b"\x7fELF fake")
    exe.chmod(0o755)
    (stage / "res").mkdir()
    (stage / "res" / "data.txt").write_text("hello")
    (stage / "build-junk.o").write_bytes(b"junk")
    return stage


def phonepkg(*args, token=TOKEN, home=None):
    env = {k: v for k, v in os.environ.items() if not k.startswith("PHONE_")}
    if token is not None:
        env["PHONE_UPLOAD_TOKEN"] = token
    if home is not None:
        env["HOME"] = str(home)
        env.pop("XDG_CONFIG_HOME", None)
    return subprocess.run([sys.executable, str(PHONEPKG), *map(str, args)],
                          env=env, capture_output=True, text=True)


def test_pack_upload_download_roundtrip(server, tmp_path):
    stage = make_stage(tmp_path / "apps")
    out = tmp_path / "hello.tpk"

    r = phonepkg("pack", stage, "-o", out)
    assert r.returncode == 0, r.stderr
    r = phonepkg("upload", out, "--server", server)
    assert r.returncode == 0, r.stderr

    local_sha = hashlib.sha256(out.read_bytes()).hexdigest()
    with urllib.request.urlopen(f"{server}/api/v1/apps/com.xpang.hello/download?arch=x86_64") as resp:
        downloaded = resp.read()
    assert hashlib.sha256(downloaded).hexdigest() == local_sha

    with tarfile.open(out) as tar:
        names = sorted(m.name for m in tar)
        exe = tar.getmember("bin/hello")
    assert names == ["bin", "bin/hello", "icon.png", "manifest.json", "res", "res/data.txt"]
    assert exe.mode & 0o111


def test_pack_is_reproducible(tmp_path):
    stage = make_stage(tmp_path / "apps")
    a, b = tmp_path / "a.tpk", tmp_path / "b.tpk"
    assert phonepkg("pack", stage, "-o", a).returncode == 0
    os.utime(stage / "bin" / "hello", (0, 12345))
    assert phonepkg("pack", stage, "-o", b).returncode == 0
    assert a.read_bytes() == b.read_bytes()


def test_pack_rejects_invalid_manifest(tmp_path):
    stage = make_stage(tmp_path / "apps", arch="armv7")
    r = phonepkg("pack", stage, "-o", tmp_path / "x.tpk")
    assert r.returncode != 0
    assert "arch" in r.stderr
    assert not (tmp_path / "x.tpk").exists()


def test_validate_checks_stage_dir_and_package(tmp_path):
    stage = make_stage(tmp_path / "apps")
    out = tmp_path / "hello.tpk"
    assert phonepkg("validate", stage).returncode == 0
    phonepkg("pack", stage, "-o", out)
    assert phonepkg("validate", out).returncode == 0

    (stage / "bin" / "hello").unlink()
    r = phonepkg("validate", stage)
    assert r.returncode != 0
    assert "bin/hello" in r.stderr


def test_upload_duplicate_fails_unless_forced(server, tmp_path):
    out = tmp_path / "hello.tpk"
    phonepkg("pack", make_stage(tmp_path / "apps"), "-o", out)
    assert phonepkg("upload", out, "--server", server).returncode == 0

    r = phonepkg("upload", out, "--server", server)
    assert r.returncode != 0
    assert "409" in r.stderr
    assert phonepkg("upload", out, "--server", server, "--force").returncode == 0


def test_upload_with_bad_token_fails(server, tmp_path):
    out = tmp_path / "hello.tpk"
    phonepkg("pack", make_stage(tmp_path / "apps"), "-o", out)
    r = phonepkg("upload", out, "--server", server, token="wrong")
    assert r.returncode != 0
    assert "401" in r.stderr


def test_upload_reads_server_and_token_from_config_file(server, tmp_path):
    out = tmp_path / "hello.tpk"
    phonepkg("pack", make_stage(tmp_path / "apps"), "-o", out)
    home = tmp_path / "home"
    (home / ".config" / "phone").mkdir(parents=True)
    (home / ".config" / "phone" / "phonepkg.json").write_text(
        json.dumps({"server": server, "token": TOKEN}))

    r = phonepkg("upload", out, token=None, home=home)
    assert r.returncode == 0, r.stderr


def detail(server, app_id="com.xpang.hello", arch="x86_64"):
    try:
        with urllib.request.urlopen(f"{server}/api/v1/apps/{app_id}?arch={arch}") as resp:
            return json.load(resp)
    except urllib.error.HTTPError as e:
        assert e.code == 404
        return None


def test_delete_version_then_whole_app(server, tmp_path):
    for vc in (1, 2):
        out = tmp_path / f"hello-{vc}.tpk"
        phonepkg("pack", make_stage(tmp_path / f"apps{vc}", version_code=vc), "-o", out)
        assert phonepkg("upload", out, "--server", server).returncode == 0

    r = phonepkg("delete", "com.xpang.hello", "2", "--server", server)
    assert r.returncode == 0, r.stderr
    assert [v["versionCode"] for v in detail(server)["versions"]] == [1]

    r = phonepkg("delete", "com.xpang.hello", "2", "--server", server)
    assert r.returncode != 0
    assert "404" in r.stderr

    assert phonepkg("delete", "com.xpang.hello", "--server", server, token="wrong").returncode != 0
    assert phonepkg("delete", "com.xpang.hello", "--server", server).returncode == 0
    assert detail(server) is None
