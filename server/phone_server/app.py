"""HTTP 接口（DESIGN §5）。"""

from __future__ import annotations

import hmac
import os
from enum import Enum
from pathlib import Path

from fastapi import Depends, FastAPI, Header, HTTPException, Query, Request, UploadFile
from fastapi.responses import FileResponse

import tpk
from phone_server.store import AppStore, Build, DuplicateVersion

DEFAULT_MAX_UPLOAD = 256 * 1024 * 1024


class Arch(str, Enum):
    aarch64 = "aarch64"
    x86_64 = "x86_64"


def create_app(storage_dir: str | os.PathLike, db_path: str | os.PathLike, token: str | None,
               max_upload: int = DEFAULT_MAX_UPLOAD) -> FastAPI:
    """token 为空时拒绝所有上传。"""
    store = AppStore(storage_dir, db_path)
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
            "downloadUrl": str(request.url_for("download", app_id=b.id).include_query_params(arch=b.arch)),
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
        except DuplicateVersion as e:
            raise HTTPException(409, str(e)) from None
        except tpk.PackageError as e:
            raise HTTPException(400, str(e)) from None
        return describe(request, build)

    @app.get("/api/v1/apps/{app_id}")
    def app_detail(request: Request, app_id: str, arch: Arch) -> dict:
        return describe(request, latest_one(app_id, arch))

    @app.get("/api/v1/apps/{app_id}/download", name="download")
    def download(app_id: str, arch: Arch) -> FileResponse:
        b = latest_one(app_id, arch)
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
    return create_app(storage, db, token)
