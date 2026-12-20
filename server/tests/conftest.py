import io
import json
import tarfile

import pytest
from fastapi.testclient import TestClient

from phone_server.app import create_app

TOKEN = "test-token"
ICON = b"\x89PNG\r\n\x1a\nfake-icon"


def make_tpk(app_id="com.xpang.hello", version_code=1, arch="aarch64", version="1.0.0",
             manifest_override=None, extra_members=()):
    """在内存里拼一个 .tpk，供服务器测试上传。"""
    manifest = {
        "id": app_id,
        "name": "Hello",
        "version": version,
        "versionCode": version_code,
        "exec": "bin/hello",
        "icon": "icon.png",
        "arch": arch,
        "minSystemVersion": 1,
        "description": "示例应用",
    }
    if manifest_override is not None:
        manifest = manifest_override
    buf = io.BytesIO()
    with tarfile.open(fileobj=buf, mode="w:gz") as tar:
        def add(name, data, mode=0o644):
            info = tarfile.TarInfo(name)
            info.size = len(data)
            info.mode = mode
            tar.addfile(info, io.BytesIO(data))
        add("manifest.json", json.dumps(manifest).encode())
        add("icon.png", ICON)
        add("bin/hello", b"\x7fELF fake", 0o755)
        for name, data in extra_members:
            add(name, data)
    return buf.getvalue()


@pytest.fixture
def client(tmp_path):
    app = create_app(storage_dir=tmp_path / "storage", db_path=tmp_path / "apps.db", token=TOKEN)
    with TestClient(app) as c:
        yield c


def upload(client, data, token=TOKEN, force=False):
    headers = {"Authorization": f"Bearer {token}"} if token else {}
    params = {"force": "1"} if force else {}
    return client.post("/api/v1/apps", params=params, headers=headers,
                       files={"file": ("app.tpk", data, "application/gzip")})
