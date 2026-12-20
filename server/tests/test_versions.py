"""工单 10：版本管理（保留策略、按版本下载、版本历史、下架）。"""

from conftest import TOKEN, make_tpk, upload

APP = "com.xpang.hello"
ARCH = {"arch": "aarch64"}


def test_download_specific_version_code(client):
    v1 = make_tpk(version_code=1, version="1.0.0")
    v2 = make_tpk(version_code=2, version="1.1.0")
    upload(client, v1)
    upload(client, v2)

    r = client.get(f"/api/v1/apps/{APP}/download", params={**ARCH, "versionCode": 1})
    assert r.status_code == 200
    assert r.content == v1
    assert client.get(f"/api/v1/apps/{APP}/download", params=ARCH).content == v2
    assert client.get(f"/api/v1/apps/{APP}/download",
                      params={**ARCH, "versionCode": 7}).status_code == 404


def test_detail_lists_version_history_newest_first_for_its_arch(client):
    v1 = make_tpk(version_code=1, version="1.0.0")
    v3 = make_tpk(version_code=3, version="1.2.0")
    upload(client, v1)
    upload(client, v3)
    upload(client, make_tpk(version_code=2, version="1.1.0-x86", arch="x86_64"))

    detail = client.get(f"/api/v1/apps/{APP}", params=ARCH).json()
    assert detail["versionCode"] == 3
    history = detail["versions"]
    assert [(v["versionCode"], v["version"]) for v in history] == [(3, "1.2.0"), (1, "1.0.0")]
    assert set(history[0]) == {"versionCode", "version", "size", "sha256", "uploadedAt", "downloadUrl"}
    assert history[1]["size"] == len(v1)
    assert "T" in history[1]["uploadedAt"]
    assert client.get(history[1]["downloadUrl"]).content == v1


def test_listed_download_url_is_pinned_to_its_version(client):
    v1 = make_tpk(version_code=1)
    upload(client, v1)
    listed = client.get("/api/v1/apps", params=ARCH).json()[0]

    upload(client, make_tpk(version_code=2))
    assert client.get(listed["downloadUrl"]).content == v1


def history(client, arch="aarch64"):
    r = client.get(f"/api/v1/apps/{APP}", params={"arch": arch})
    return [v["versionCode"] for v in r.json()["versions"]] if r.status_code == 200 else []


def test_upload_beyond_five_versions_prunes_oldest_metadata_and_files(client, tmp_path):
    upload(client, make_tpk(version_code=1, arch="x86_64"))
    for vc in range(1, 7):
        assert upload(client, make_tpk(version_code=vc)).status_code == 201

    assert history(client) == [6, 5, 4, 3, 2]
    assert client.get(f"/api/v1/apps/{APP}/download",
                      params={**ARCH, "versionCode": 1}).status_code == 404
    storage = tmp_path / "storage" / APP
    assert not (storage / "1" / "aarch64.tpk").exists()
    assert not (storage / "1" / "aarch64.png").exists()
    # 各架构分别计数：x86_64 唯一的版本 1 不受影响
    assert history(client, "x86_64") == [1]
    assert (storage / "1" / "x86_64.tpk").exists()


def test_keep_versions_is_configurable_and_older_uploads_are_rejected(tmp_path):
    from fastapi.testclient import TestClient
    from phone_server.app import create_app

    app = create_app(storage_dir=tmp_path / "s", db_path=tmp_path / "db", token=TOKEN, keep_versions=2)
    with TestClient(app) as c:
        for vc in (3, 4, 5):
            assert upload(c, make_tpk(version_code=vc)).status_code == 201
        assert history(c) == [5, 4]

        r = upload(c, make_tpk(version_code=3), force=True)
        assert r.status_code == 409
        assert "older" in r.json()["detail"]
        assert history(c) == [5, 4]
        # 窗口内的旧版本仍可 force 覆盖
        assert upload(c, make_tpk(version_code=4, version="1.0.0-rebuilt"), force=True).status_code == 201


def delete(client, path, token=TOKEN, **params):
    headers = {"Authorization": f"Bearer {token}"} if token else {}
    return client.delete(f"/api/v1/apps/{path}", headers=headers, params=params)


def test_delete_version_removes_it_on_all_arches_and_list_falls_back(client, tmp_path):
    v1 = make_tpk(version_code=1)
    upload(client, v1)
    upload(client, make_tpk(version_code=2))
    upload(client, make_tpk(version_code=2, arch="x86_64"))

    assert delete(client, f"{APP}/2").status_code == 204

    listed = client.get("/api/v1/apps", params=ARCH).json()
    assert [(a["id"], a["versionCode"]) for a in listed] == [(APP, 1)]
    assert client.get(listed[0]["downloadUrl"]).content == v1
    assert history(client) == [1]
    assert client.get("/api/v1/apps", params={"arch": "x86_64"}).json() == []
    assert not (tmp_path / "storage" / APP / "2").exists()


def test_delete_version_on_one_arch(client):
    upload(client, make_tpk(version_code=1))
    upload(client, make_tpk(version_code=1, arch="x86_64"))

    assert delete(client, f"{APP}/1", arch="x86_64").status_code == 204
    assert history(client) == [1]
    assert history(client, "x86_64") == []


def test_delete_requires_token_and_unknown_version_is_404(client):
    upload(client, make_tpk(version_code=1))

    assert delete(client, f"{APP}/1", token=None).status_code == 401
    assert delete(client, f"{APP}/1", token="wrong").status_code == 401
    assert delete(client, f"{APP}/9").status_code == 404
    assert delete(client, "com.xpang.nope/1").status_code == 404
    assert history(client) == [1]


def test_delete_whole_app_removes_every_version_and_arch(client, tmp_path):
    upload(client, make_tpk(app_id="com.xpang.other"))
    for vc in (1, 2):
        upload(client, make_tpk(version_code=vc))
    upload(client, make_tpk(version_code=1, arch="x86_64"))

    assert delete(client, f"{APP}", token=None).status_code == 401
    assert delete(client, f"{APP}").status_code == 204

    assert [a["id"] for a in client.get("/api/v1/apps", params=ARCH).json()] == ["com.xpang.other"]
    assert client.get("/api/v1/apps", params={"arch": "x86_64"}).json() == []
    assert client.get(f"/api/v1/apps/{APP}", params=ARCH).status_code == 404
    assert client.get(f"/api/v1/apps/{APP}/icon").status_code == 404
    assert not (tmp_path / "storage" / APP).exists()
    assert delete(client, f"{APP}").status_code == 404
