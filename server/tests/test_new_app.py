"""tools/new-app.py：从 apps/_template 生成新应用。"""

import os
import shutil
import subprocess
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
NEW_APP = REPO / "tools" / "new-app.py"
TEMPLATE_WORDS = ("com.example.apptemplate", "apptemplate", "App Template")


def new_app(*args, apps_dir):
    return subprocess.run([sys.executable, str(NEW_APP), *map(str, args), "--apps-dir", str(apps_dir)],
                          capture_output=True, text=True)


def test_generates_app_with_id_name_and_target_replaced(tmp_path):
    r = new_app("com.xpang.notes", "便签", apps_dir=tmp_path)
    assert r.returncode == 0, r.stderr

    app = tmp_path / "notes"
    names = sorted(str(p.relative_to(app)) for p in app.rglob("*") if p.is_file())
    assert {"CMakeLists.txt", "main.cpp", "main.qml", "qml.qrc", "icon.png", "README.md"} <= set(names)
    cmake = (app / "CMakeLists.txt").read_text()
    assert "ID com.xpang.notes" in cmake
    assert 'NAME "便签"' in cmake
    assert "add_executable(notes" in cmake
    for f in app.rglob("*"):
        if f.is_file() and f.suffix != ".png":
            text = f.read_text()
            for word in TEMPLATE_WORDS:
                assert word not in text, f"{word!r} left in {f.name}"
    assert (app / "icon.png").read_bytes() == (REPO / "apps" / "_template" / "icon.png").read_bytes()


import pytest


@pytest.mark.parametrize("args", [
    ("Com.Bad.ID", "x"),
    ("noDots", "x"),
    ("com.xpang.notes", 'quote"name'),
    ("com.xpang.notes", "x", "--dir", "Bad-Dir"),
    ("com.xpang.notes", "A;B"),
    ("com.xpang.notes", "${HOME}"),
    ("com.xpang.notes", "a@b"),
    ("com.xpang.notes", "two\nlines"),
    ("com.xpang.launcher", "x"),
    ("com.xpang.notes", "x", "--dir", "upload"),
    ("com.xpang.notes", "x", "--dir", "hello_upload"),
    ("com.xpang.notes", "x", "--dir", "tst_notes"),
], ids=["uppercase-id", "single-segment", "quote-in-name", "bad-dir", "semicolon-name", "dollar-name",
        "at-name", "newline-name", "reserved-launcher", "reserved-upload", "upload-suffix", "test-prefix"])
def test_invalid_arguments_fail_without_writing_anything(tmp_path, args):
    r = new_app(*args, apps_dir=tmp_path)
    assert r.returncode != 0
    assert r.stderr.strip()
    assert list(tmp_path.iterdir()) == []


def test_existing_directory_is_not_overwritten(tmp_path):
    (tmp_path / "notes").mkdir()
    (tmp_path / "notes" / "keep.txt").write_text("mine")

    r = new_app("com.xpang.notes", "便签", apps_dir=tmp_path)
    assert r.returncode != 0
    assert "exists" in r.stderr
    assert [p.name for p in (tmp_path / "notes").iterdir()] == ["keep.txt"]
    assert sorted(p.name for p in tmp_path.iterdir()) == ["notes"]


def test_dir_option_sets_directory_and_target(tmp_path):
    assert new_app("com.xpang.notes", "便签", "--dir", "my_notes", apps_dir=tmp_path).returncode == 0
    assert "add_executable(my_notes" in (tmp_path / "my_notes" / "CMakeLists.txt").read_text()


def test_generated_app_builds_standalone_and_packages(tmp_path):
    """防止模板随 SDK 变化而腐坏：生成 → 单独 cmake 构建 → stage 目录能通过 phonepkg 校验。"""
    if not shutil.which("cmake"):
        pytest.skip("cmake not installed")
    assert new_app("com.xpang.notes", "便签", apps_dir=tmp_path).returncode == 0
    build = tmp_path / "build"

    for cmd in (["cmake", "-S", tmp_path / "notes", "-B", build, f"-DPHONE_SDK_DIR={REPO / 'sdk'}"],
                ["cmake", "--build", build, "-j", str(os.cpu_count() or 2)]):
        r = subprocess.run(list(map(str, cmd)), capture_output=True, text=True)
        assert r.returncode == 0, r.stdout[-3000:] + r.stderr[-3000:]

    stage = build / "sim" / "apps" / "com.xpang.notes"
    assert (stage / "bin" / "notes").is_file()
    r = subprocess.run([sys.executable, str(REPO / "tools" / "phonepkg.py"), "validate", str(stage)],
                       capture_output=True, text=True)
    assert r.returncode == 0, r.stderr
    assert "com.xpang.notes" in r.stdout


def make_existing_app(apps_dir, dirname, target, app_id):
    (apps_dir / dirname).mkdir(parents=True)
    (apps_dir / dirname / "CMakeLists.txt").write_text(
        f"add_executable({target} main.cpp)\nphone_add_app({target}\n  ID {app_id}\n  NAME \"X\")\n")


def test_target_or_id_used_by_another_app_is_rejected(tmp_path):
    make_existing_app(tmp_path, "old", "notes", "com.xpang.old")
    r = new_app("com.xpang.fresh", "x", "--dir", "notes2", apps_dir=tmp_path)
    assert r.returncode == 0, r.stderr

    r = new_app("com.xpang.other", "x", "--dir", "notes", apps_dir=tmp_path)  # 目录不存在，但 target 已被 old 使用
    assert r.returncode != 0 and "notes" in r.stderr
    r = new_app("com.xpang.old", "x", "--dir", "old2", apps_dir=tmp_path)
    assert r.returncode != 0 and "com.xpang.old" in r.stderr
    assert sorted(p.name for p in tmp_path.iterdir()) == ["notes2", "old"]


def test_placeholders_are_replaced_in_one_pass(tmp_path):
    r = new_app("com.foo.apptemplate", "my apptemplate tool", "--dir", "foo", apps_dir=tmp_path)
    assert r.returncode == 0, r.stderr
    cmake = (tmp_path / "foo" / "CMakeLists.txt").read_text()
    assert "ID com.foo.apptemplate" in cmake
    assert 'NAME "my apptemplate tool"' in cmake
    assert "add_executable(foo" in cmake
