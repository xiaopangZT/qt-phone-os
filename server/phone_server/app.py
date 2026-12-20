"""HTTP 接口（DESIGN §5）。"""

from __future__ import annotations

import hmac
import os
from datetime import datetime, timezone
from enum import Enum
from pathlib import Path

from fastapi import Depends, FastAPI, Header, HTTPException, Query, Request, UploadFile
from fastapi.responses import FileResponse

import tpk
from phone_server.store import DEFAULT_KEEP_VERSIONS, AppStore, Build, DuplicateVersion, OutdatedVersion

DEFAULT_MAX_UPLOAD = 256 * 1024 * 1024


class Arch(str, Enum):
    aarch64 = "aarch64"
    x86_64 = "x86_64"


def create_app(storage_dir: str | os.PathLike, db_path: str | os.PathLike, token: str | None,
               max_upload: int = DEFAULT_MAX_UPLOAD, keep_versions: int = DEFAULT_KEEP_VERSIONS) -> FastAPI:
    """token 为空时拒绝所有上传和下架。"""
    store = AppStore(storage_dir, db_path, keep_versions)
    app = FastAPI(title="Phone App Store")

    def require_token(authorization: str | None = Header(default=None)) -> None:
        scheme, _, given = (authorization or "").partition(" ")
        if not token or scheme.lower() != "bearer" or not hmac.compare_digest(given.encode(), token.encode()):
            raise HTTPException(401, "invalid or missing token", headers={"WWW-Authenticate": "Bearer"})

    def describe(request: Request, b: Build) -> dict:
        return {
            "id": b.id,
            "name": b.name,
            "version": b.version,
            "versionCode": b.versionCode,
            "exec": b.exec,
            "arch": b.arch,
            "minSystemVersion": b.minSystemVersion,
            "description": b.description,
            "size": b.size,
            "sha256": b.sha256,
            "signature": b.signature,
            "iconUrl": str(request.url_for("icon", app_id=b.id).include_query_params(arch=b.arch)) if b.hasIcon else None,
            "downloadUrl": download_url(request, b),
        }

    def download_url(request: Request, b: Build) -> str:
        return str(request.url_for("download", app_id=b.id)
                   .include_query_params(arch=b.arch, versionCode=b.versionCode))

    def history_item(request: Request, b: Build) -> dict:
        return {
            "versionCode": b.versionCode,
            "version": b.version,
            "size": b.size,
            "sha256": b.sha256,
            "uploadedAt": datetime.fromtimestamp(b.uploadedAt, timezone.utc).isoformat(timespec="seconds"),
            "downloadUrl": download_url(request, b),
        }

    def latest_one(app_id: str, arch: Arch) -> Build:
        builds = store.latest(arch.value, app_id)
        if not builds:
            raise HTTPException(404, f"no {arch.value} build of '{app_id}'")
        return builds[0]

    @app.get("/api/v1/apps")
    def list_apps(request: Request, arch: Arch) -> list[dict]:
        return [describe(request, b) for b in store.latest(arch.value)]

    @app.post("/api/v1/apps", status_code=201, dependencies=[Depends(require_token)])
    def upload_app(request: Request, file: UploadFile, force: bool = False) -> dict:
        try:
            build = store.add(file.file, force=force, max_size=max_upload)
        except (DuplicateVersion, OutdatedVersion) as e:
            raise HTTPException(409, str(e)) from None
        except tpk.PackageError as e:
            raise HTTPException(400, str(e)) from None
        return describe(request, build)

    @app.get("/api/v1/apps/{app_id}")
    def app_detail(request: Request, app_id: str, arch: Arch) -> dict:
        detail = describe(request, latest_one(app_id, arch))
        detail["versions"] = [history_item(request, b) for b in store.versions(app_id, arch.value)]
        return detail

    @app.delete("/api/v1/apps/{app_id}", status_code=204, dependencies=[Depends(require_token)])
    def delete_app(app_id: str, arch: Arch | None = None) -> None:
        if not store.delete(app_id, arch=arch.value if arch else None):
            raise HTTPException(404, f"no build of '{app_id}'" + (f" ({arch.value})" if arch else ""))

    @app.delete("/api/v1/apps/{app_id}/{version_code}", status_code=204, dependencies=[Depends(require_token)])
    def delete_version(app_id: str, version_code: int, arch: Arch | None = None) -> None:
        if not store.delete(app_id, version_code, arch.value if arch else None):
            raise HTTPException(404, f"'{app_id}' has no versionCode {version_code}"
                                     + (f" ({arch.value})" if arch else ""))

    @app.get("/api/v1/apps/{app_id}/download", name="download")
    def download(app_id: str, arch: Arch, versionCode: int | None = None) -> FileResponse:
        if versionCode is None:
            b = latest_one(app_id, arch)
        else:
            b = next((v for v in store.versions(app_id, arch.value) if v.versionCode == versionCode), None)
            if b is None:
                raise HTTPException(404, f"no {arch.value} build of '{app_id}' versionCode {versionCode}")
        return FileResponse(store.package_path(b), media_type="application/gzip",
                            filename=f"{b.id}-{b.versionCode}-{b.arch}.tpk",
                            headers={"X-Sha256": b.sha256})

    @app.get("/api/v1/apps/{app_id}/icon", name="icon")
    def icon(app_id: str, arch: Arch | None = None) -> FileResponse:
        b = latest_one(app_id, arch) if arch else store.newest(app_id)
        if b is None or not b.hasIcon:
            raise HTTPException(404, f"no icon for '{app_id}'")
        return FileResponse(store.icon_path(b), media_type="image/png")

    return app


def app_from_env() -> FastAPI:
    """uvicorn 入口：从环境变量读配置（见 server/README.md）。"""
    here = Path(__file__).resolve().parent.parent
    storage = Path(os.environ.get("PHONE_SERVER_STORAGE", here / "storage"))
    db = Path(os.environ.get("PHONE_SERVER_DB", here / "apps.db"))
    token = os.environ.get("PHONE_SERVER_TOKEN") or None
    keep = int(os.environ.get("PHONE_SERVER_KEEP_VERSIONS") or DEFAULT_KEEP_VERSIONS)
    return create_app(storage, db, token, keep_versions=keep)
