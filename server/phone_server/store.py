"""应用仓库：元数据存 SQLite，包存 storage/<id>/<versionCode>/<arch>.tpk。"""

from __future__ import annotations

import hashlib
import os
import shutil
import sqlite3
import tempfile
import time
from contextlib import closing
from dataclasses import dataclass
from pathlib import Path
from typing import BinaryIO

import tpk

_SCHEMA = """
CREATE TABLE IF NOT EXISTS builds (
    id               TEXT    NOT NULL,
    version_code     INTEGER NOT NULL,
    arch             TEXT    NOT NULL,
    name             TEXT    NOT NULL,
    version          TEXT    NOT NULL,
    exec             TEXT    NOT NULL,
    min_system_version INTEGER,
    description      TEXT    NOT NULL,
    has_icon         INTEGER NOT NULL,
    size             INTEGER NOT NULL,
    sha256           TEXT    NOT NULL,
    signature        TEXT,
    uploaded_at      REAL    NOT NULL,
    PRIMARY KEY (id, version_code, arch)
)
"""


class DuplicateVersion(Exception):
    """同一应用、同一架构的 versionCode 已存在。"""


class OutdatedVersion(Exception):
    """比保留的版本都旧：收下也会立刻被清理掉。"""


@dataclass(frozen=True)
class Build:
    """某个应用某个版本在某个架构上的一个包。"""
    id: str
    versionCode: int
    arch: str
    name: str
    version: str
    exec: str
    minSystemVersion: int | None
    description: str
    hasIcon: bool
    size: int
    sha256: str
    signature: str | None
    uploadedAt: float


DEFAULT_KEEP_VERSIONS = 5


class AppStore:
    def __init__(self, storage_dir: str | os.PathLike, db_path: str | os.PathLike,
                 keep_versions: int = DEFAULT_KEEP_VERSIONS):
        """keep_versions：每个应用在每个架构上保留的版本数，上传时清理更旧的。"""
        if keep_versions < 1:
            raise ValueError("keep_versions must be >= 1")
        self.keep_versions = keep_versions
        self.storage_dir = Path(storage_dir)
        self.db_path = Path(db_path)
        self.storage_dir.mkdir(parents=True, exist_ok=True)
        self.db_path.parent.mkdir(parents=True, exist_ok=True)
        with closing(self._connect()) as db, db:
            db.execute(_SCHEMA)

    def _connect(self) -> sqlite3.Connection:
        db = sqlite3.connect(self.db_path)
        db.row_factory = sqlite3.Row
        return db

    def _dir(self, app_id: str, version_code: int) -> Path:
        return self.storage_dir / app_id / str(version_code)

    def package_path(self, build: Build) -> Path:
        return self._dir(build.id, build.versionCode) / f"{build.arch}.tpk"

    def icon_path(self, build: Build) -> Path:
        return self._dir(build.id, build.versionCode) / f"{build.arch}.png"

    def add(self, stream: BinaryIO, force: bool = False, max_size: int | None = None) -> Build:
        """收下一个上传的包，并清理该应用该架构超出保留数量的旧版本。

        包不合法抛 tpk.PackageError，版本重复且没 force 抛 DuplicateVersion，
        比保留的版本都旧（不论 force）抛 OutdatedVersion。"""
        tmp_dir = self.storage_dir / ".incoming"
        tmp_dir.mkdir(exist_ok=True)
        fd, tmp_name = tempfile.mkstemp(dir=tmp_dir, suffix=".tpk")
        tmp = Path(tmp_name)
        try:
            digest = hashlib.sha256()
            size = 0
            with os.fdopen(fd, "wb") as out:
                while chunk := stream.read(1 << 20):
                    size += len(chunk)
                    if max_size is not None and size > max_size:
                        raise tpk.PackageError(f"package larger than {max_size} bytes")
                    digest.update(chunk)
                    out.write(chunk)
            package = tpk.read_package(tmp)
            m = package.manifest
            build = Build(
                id=m.id, versionCode=m.versionCode, arch=m.arch, name=m.name, version=m.version,
                exec=m.exec, minSystemVersion=m.minSystemVersion, description=m.description,
                hasIcon=package.icon is not None, size=size, sha256=digest.hexdigest(),
                signature=None, uploadedAt=time.time(),
            )
            with closing(self._connect()) as db, db:
                db.execute("BEGIN IMMEDIATE")  # 查重和写入放在同一个写事务里
                exists = db.execute(
                    "SELECT 1 FROM builds WHERE id=? AND version_code=? AND arch=?",
                    (build.id, build.versionCode, build.arch)).fetchone()
                if exists and not force:
                    raise DuplicateVersion(f"{build.id} versionCode {build.versionCode} ({build.arch}) already exists")
                newer = db.execute(
                    "SELECT COUNT(*) FROM builds WHERE id=? AND arch=? AND version_code>?",
                    (build.id, build.arch, build.versionCode)).fetchone()[0]
                if newer >= self.keep_versions:
                    raise OutdatedVersion(
                        f"{build.id} versionCode {build.versionCode} ({build.arch}) is older than "
                        f"the {self.keep_versions} retained versions")
                self._dir(build.id, build.versionCode).mkdir(parents=True, exist_ok=True)
                icon = self.icon_path(build)
                if package.icon is not None:
                    icon.write_bytes(package.icon)
                else:
                    icon.unlink(missing_ok=True)
                os.replace(tmp, self.package_path(build))
                db.execute(
                    "INSERT OR REPLACE INTO builds VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?)",
                    (build.id, build.versionCode, build.arch, build.name, build.version, build.exec,
                     build.minSystemVersion, build.description, int(build.hasIcon), build.size,
                     build.sha256, build.signature, build.uploadedAt))
                pruned = db.execute(
                    "SELECT * FROM builds WHERE id = ? AND arch = ? ORDER BY version_code DESC LIMIT -1 OFFSET ?",
                    (build.id, build.arch, self.keep_versions)).fetchall()
                pruned = [_build(r) for r in pruned]
                self._remove(db, pruned)
            return build
        finally:
            tmp.unlink(missing_ok=True)

    def delete(self, app_id: str, version_code: int | None = None, arch: str | None = None) -> list[Build]:
        """下架：不给 version_code 删整个应用，不给 arch 删所有架构。返回删掉的包。"""
        sql, args = "SELECT * FROM builds WHERE id = ?", [app_id]
        if version_code is not None:
            sql += " AND version_code = ?"
            args.append(version_code)
        if arch is not None:
            sql += " AND arch = ?"
            args.append(arch)
        with closing(self._connect()) as db, db:
            db.execute("BEGIN IMMEDIATE")
            builds = [_build(r) for r in db.execute(sql, args).fetchall()]
            self._remove(db, builds)
        return builds

    def _remove(self, db: sqlite3.Connection, builds: list[Build]) -> None:
        """删元数据和文件。必须在 BEGIN IMMEDIATE 写事务里调用：文件也要在写锁内删，
        否则并发上传同一版本时，可能把对方刚写好的包删掉，或者把它刚建的目录删掉。"""
        db.executemany("DELETE FROM builds WHERE id = ? AND version_code = ? AND arch = ?",
                       [(b.id, b.versionCode, b.arch) for b in builds])
        for b in builds:
            self.package_path(b).unlink(missing_ok=True)
            self.icon_path(b).unlink(missing_ok=True)
            for d in (self._dir(b.id, b.versionCode), self.storage_dir / b.id):
                try:
                    d.rmdir()
                except OSError:
                    break  # 还有别的架构或版本

    def latest(self, arch: str, app_id: str | None = None) -> list[Build]:
        """每个应用在该架构上 versionCode 最大的那个包。"""
        sql = """
            SELECT * FROM builds b WHERE arch = ? AND version_code = (
                SELECT MAX(version_code) FROM builds WHERE id = b.id AND arch = b.arch)
        """
        args: list = [arch]
        if app_id is not None:
            sql += " AND id = ?"
            args.append(app_id)
        with closing(self._connect()) as db:
            rows = db.execute(sql + " ORDER BY id", args).fetchall()
        return [_build(r) for r in rows]

    def versions(self, app_id: str, arch: str) -> list[Build]:
        """该应用在该架构上的全部包，versionCode 从大到小。"""
        with closing(self._connect()) as db:
            rows = db.execute(
                "SELECT * FROM builds WHERE id = ? AND arch = ? ORDER BY version_code DESC",
                (app_id, arch)).fetchall()
        return [_build(r) for r in rows]

    def newest(self, app_id: str) -> Build | None:
        """不限架构，最近上传的最新版本（图标用）。"""
        with closing(self._connect()) as db:
            row = db.execute(
                "SELECT * FROM builds WHERE id = ? ORDER BY version_code DESC, uploaded_at DESC LIMIT 1",
                (app_id,)).fetchone()
        return _build(row) if row else None


def _build(row: sqlite3.Row) -> Build:
    return Build(
        id=row["id"], versionCode=row["version_code"], arch=row["arch"], name=row["name"],
        version=row["version"], exec=row["exec"], minSystemVersion=row["min_system_version"],
        description=row["description"], hasIcon=bool(row["has_icon"]), size=row["size"],
        sha256=row["sha256"], signature=row["signature"], uploadedAt=row["uploaded_at"],
    )
