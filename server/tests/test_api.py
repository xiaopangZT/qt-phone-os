import hashlib

import pytest

from conftest import ICON, make_tpk, upload


def test_uploaded_app_is_listed_for_its_arch_with_size_and_sha256(client):
    data = make_tpk(arch="aarch64")

    r = upload(client, data)
    assert r.status_code == 201

    apps = client.get("/api/v1/apps", params={"arch": "aarch64"}).json()
    assert len(apps) == 1
    app = apps[0]
    assert app["id"] == "com.xpang.hello"
    assert app["name"] == "Hello"
    assert app["version"] == "1.0.0"
    assert app["versionCode"] == 1
    assert app["arch"] == "aarch64"
    assert app["size"] == len(data)
    assert app["sha256"] == hashlib.sha256(data).hexdigest()
    assert app["signature"] is None
    assert client.get("/api/v1/apps", params={"arch": "x86_64"}).json() == []


def test_detail_returns_latest_version_for_arch(client):
    upload(client, make_tpk(version_code=1, version="1.0.0"))
    upload(client, make_tpk(version_code=2, version="1.1.0"))

    r = client.get("/api/v1/apps/com.xpang.hello", params={"arch": "aarch64"})
    assert r.status_code == 200
    assert r.json()["versionCode"] == 2
    assert r.json()["version"] == "1.1.0"


def test_detail_of_unknown_app_is_404(client):
    assert client.get("/api/v1/apps/com.xpang.nope", params={"arch": "aarch64"}).status_code == 404


def test_download_returns_exact_uploaded_bytes(client):
    data = make_tpk()
    upload(client, data)
    listed = client.get("/api/v1/apps", params={"arch": "aarch64"}).json()[0]

    r = client.get(listed["downloadUrl"])
    assert r.status_code == 200
    assert r.content == data
    assert hashlib.sha256(r.content).hexdigest() == listed["sha256"]


def test_download_only_serves_requested_arch(client):
    upload(client, make_tpk(arch="x86_64"))
    r = client.get("/api/v1/apps/com.xpang.hello/download", params={"arch": "aarch64"})
    assert r.status_code == 404


def test_icon_is_served_from_package(client):
    upload(client, make_tpk())
    listed = client.get("/api/v1/apps", params={"arch": "aarch64"}).json()[0]

    assert client.get(listed["iconUrl"]).content == ICON
    assert client.get("/api/v1/apps/com.xpang.hello/icon").content == ICON


def test_upload_without_token_is_401(client):
    assert upload(client, make_tpk(), token=None).status_code == 401
    assert client.get("/api/v1/apps", params={"arch": "aarch64"}).json() == []


def test_upload_with_wrong_token_is_401(client):
    assert upload(client, make_tpk(), token="wrong").status_code == 401


def test_server_without_configured_token_rejects_all_uploads(tmp_path):
    from fastapi.testclient import TestClient
    from phone_server.app import create_app

    app = create_app(storage_dir=tmp_path / "s", db_path=tmp_path / "db", token=None)
    with TestClient(app) as c:
        assert upload(c, make_tpk(), token="").status_code == 401
        assert upload(c, make_tpk(), token="anything").status_code == 401


def test_duplicate_version_code_is_409_and_keeps_original(client):
    original = make_tpk(version="1.0.0")
    upload(client, original)

    r = upload(client, make_tpk(version="1.0.0-rebuilt"))
    assert r.status_code == 409
    assert client.get("/api/v1/apps/com.xpang.hello/download", params={"arch": "aarch64"}).content == original


def test_same_version_code_on_other_arch_is_not_a_duplicate(client):
    upload(client, make_tpk(arch="aarch64"))
    assert upload(client, make_tpk(arch="x86_64")).status_code == 201


def test_force_overwrites_existing_version(client):
    upload(client, make_tpk(version="1.0.0"))
    rebuilt = make_tpk(version="1.0.0-rebuilt")

    r = upload(client, rebuilt, force=True)
    assert r.status_code == 201

    detail = client.get("/api/v1/apps/com.xpang.hello", params={"arch": "aarch64"}).json()
    assert detail["version"] == "1.0.0-rebuilt"
    assert detail["sha256"] == hashlib.sha256(rebuilt).hexdigest()
    assert client.get(detail["downloadUrl"]).content == rebuilt


@pytest.mark.parametrize("data", [
    b"not a tarball",
    make_tpk(manifest_override={"id": "Bad.ID", "name": "x", "version": "1", "versionCode": 1,
                                "exec": "bin/hello", "arch": "aarch64"}),
    make_tpk(manifest_override={"id": "com.x.y", "name": "x", "version": "1", "versionCode": 0,
                                "exec": "bin/hello", "arch": "aarch64"}),
    make_tpk(manifest_override={"id": "com.x.y", "name": "x", "version": "1", "versionCode": 1,
                                "exec": "bin/hello", "arch": "armv7"}),
    make_tpk(manifest_override={"id": "com.x.y", "name": "x", "version": "1", "versionCode": 1,
                                "exec": "../hello", "arch": "aarch64"}),
    make_tpk(manifest_override={"id": "com.x.y", "name": "x", "version": "1", "versionCode": 1,
                                "exec": "bin/missing", "arch": "aarch64"}),
    make_tpk(extra_members=[("../evil", b"x")]),
    make_tpk(extra_members=[("/etc/evil", b"x")]),
], ids=["not-tar", "bad-id", "versioncode-0", "bad-arch", "exec-escapes", "exec-missing",
        "dotdot-member", "absolute-member"])
def test_invalid_package_is_400_and_not_listed(client, data):
    r = upload(client, data)
    assert r.status_code == 400
    assert client.get("/api/v1/apps", params={"arch": "aarch64"}).json() == []


def test_list_requires_known_arch(client):
    assert client.get("/api/v1/apps", params={"arch": "mips"}).status_code == 422
