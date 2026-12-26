**English** | [简体中文](README.zh-CN.md)

# Qt Phone OS

A phone-style system for embedded Linux boards, built on **Qt 5.15**. The launcher is itself a Wayland compositor: it provides the home screen, status bar, dock, multitasking view and an app store. Every app runs as its own process, and apps are installed from a small self-hosted store server.

It is developed and verified on an **RK3566** board (Taishanpi, Buildroot). Nothing in the launcher, SDK or server is tied to that chip: any aarch64 or x86_64 Linux board with Qt 5.15 (QtQuick, QtWayland Compositor, QtRemoteObjects, Qt Virtual Keyboard) and a display stack that Qt can use should be portable. Board-specific parts are the files in `deploy/` and the toolchain preset.

- **Screen**: 1080×1240 portrait panel with touch input (the logical resolution is defined in the launcher theme)
- **Stack**: Qt 5.15, CMake, FastAPI
- **Build presets**: `host` (x86_64, runs in a window on WSLg for development) and `rk3566` (aarch64, cross-compiled for the reference board)

## Features

- Multi-page icon grid, frosted-glass dock, status bar (time, network, battery) and a gesture bar
- Multitasking cards with live previews; background keep-alive with a configurable limit
- Built-in app store: browse, install, update and uninstall; the server address is editable in the store settings
- Crash and startup-timeout handling, per-app rotating logs
- Soft keyboard (Qt Virtual Keyboard) for apps and for the launcher itself
- System service for apps over QtRemoteObjects: go home, launch another app, show a toast, read system info
- Store server with version history (last 5 versions per app and architecture by default), token-protected upload and takedown

## Repository layout

| Path | Contents |
|---|---|
| `launcher/` | Compositor, desktop, store UI, package management, unit tests |
| `sdk/` | `libphone-sdk`, `phone_add_app()` CMake helper, shared QML (`Phone.Sdk`), IPC definitions |
| `apps/` | Apps. `hello/` is a demo; `_template/` is the template used by `tools/new-app.py` |
| `server/` | FastAPI store server (managed with [uv](https://docs.astral.sh/uv/)) |
| `tools/` | `phonepkg.py` (pack / validate / upload / delete), `new-app.py`, `run-host.sh`, `tpk.py` |
| `deploy/` | Init script, default `phone.conf`, EGLFS/KMS config |
| `docs/` | `DESIGN.md` (architecture) and `adr/` (decision records) |

## Build

Requirements: CMake ≥ 3.16, a C++17 compiler and the Qt 5.15 development packages (Core, Gui, Network, Qml, Quick, Test, Wayland Compositor, Virtual Keyboard). For the host build you also need the QML modules `qml-module-qtquick-layouts` and `qml-module-qt-labs-folderlistmodel` (used by the on-screen keyboard). The weather app also needs `libssl-dev` and `libqt5sql5-sqlite`; its API key is not in this repository, see [`apps/weather/README.md`](apps/weather/README.md).

### Host (x86_64, for development)

```bash
cmake --preset host
cmake --build --preset host
ctest --preset host
```

The host system Qt usually has no RemoteObjects module. In that case the system service IPC is disabled automatically and `Phone::System` becomes a stub.

### Target device (aarch64, cross-compiled)

The `rk3566` preset expects a Buildroot-style toolchain at `/opt/tspi-rk3566-toolchain`. To target another board, add a preset to `CMakePresets.json` that points to your own toolchain file.

```bash
cmake --preset rk3566
cmake --build --preset rk3566
```

Besides the launcher, this builds every app under `apps/` for the target. Apps are discovered automatically: any `apps/<dir>/CMakeLists.txt` is included, except directories starting with `_` or `.`.

## Run on the host

```bash
tools/run-host.sh                                   # launcher in a window (WSLg), scale 0.6
tools/run-host.sh --scale 0.6 --launch <app-id>     # also open an app right after startup
```

The simulated system root is `build-host/sim`. Apps built with the host preset are staged in `build-host/sim/apps/` and show up on the desktop automatically. The window uses the mouse as a touch screen.

## Deploy to a device

The launcher expects this layout on the device:

```
/opt/phone/
  bin/launcher
  share/phone.conf.default, share/eglfs-kms.json
  config/phone.conf      # created from phone.conf.default on first start
  apps/<id>/             # installed apps (discovered automatically)
  data/<id>/             # per-app data, kept on update, removed on uninstall
  logs/                  # launcher.log and <id>.log (rotated at 1 MiB)
```

1. Stage the launcher files: `cmake --install build-rk3566 --prefix <stage-dir>` produces `bin/launcher`, `share/phone.conf.default` and `share/eglfs-kms.json`.
2. Copy the contents of `<stage-dir>` to `/opt/phone` on the device, by any file transfer method you like.
3. Install `deploy/S50phone` as `/etc/init.d/S50phone` (executable). It stops Weston if it is running, sets the Qt EGLFS/KMS environment, runs the launcher under a supervisor that restarts it one second after a crash, and appends output to `/opt/phone/logs/launcher.log`.
4. Start it with `/etc/init.d/S50phone start`. With a BusyBox or SysV-style init it also runs at boot from then on.
5. Optional, for the Settings app: install `deploy/S20phone-restore` in `/etc/init.d/` (executable) to restore brightness, speaker path and volume at boot.

The device needs a Qt 5.15 runtime with the EGLFS/KMS platform plugin and the modules listed above, and a font with CJK glyphs if you keep the Chinese UI strings. `share/eglfs-kms.json` pins the output to a specific connector and 1080×1240; edit it for your display. Notes specific to the reference board, such as the display-mode constraints, are in [`docs/DESIGN.md`](docs/DESIGN.md) §7 (in Chinese).

### Configuration

`/opt/phone/config/phone.conf` is an INI file. Missing or invalid values fall back to defaults.

| Key | Default | Meaning |
|---|---|---|
| `[system] root` | `/opt/phone` | Root directory for apps, data, logs and cache |
| `[system] logLevel` | `info` | `debug`, `info` or `warning` |
| `[store] serverUrl` | none (the shipped `phone.conf.default` uses `http://127.0.0.1:8000`) | Store server, e.g. `http://<server-ip>:8000`. Also editable in the store's Settings page, which writes it back to this file |
| `[desktop] dock` | `system.store` | Comma-separated app ids in the dock (at most 4) |
| `[lifecycle] backgroundLimit` | `4` | Apps kept alive in the background; the least recently used is stopped first |
| `[lifecycle] startupTimeoutMs` | `10000` | An app that shows no window within this time counts as a failed start |
| `[lifecycle] closeTimeoutMs`, `termTimeoutMs` | `3000` | When stopping an app: wait this long after the close request before SIGTERM, and after SIGTERM before SIGKILL |

## Creating an app

The commands below build and run the app **on your development machine** (the `host` preset, x86_64, in a WSLg window). They do not touch the device.

```bash
tools/new-app.py com.example.notes "Notes"                   # creates apps/notes from apps/_template
cmake --build --preset host                                  # picked up automatically
tools/run-host.sh --scale 0.6 --launch com.example.notes     # launcher window on the host, opens the app
```

An app is a directory with a `manifest.json`, an icon and an executable, packaged as a `.tpk` (a tar.gz). See [`apps/_template/README.md`](apps/_template/README.md) for the conventions (versioning, data directory, system service) and [`docs/DESIGN.md`](docs/DESIGN.md) §4 for the package format.

### Getting an app onto the device

Build it with the `rk3566` preset first (`cmake --build --preset rk3566`). Then either:

- **Copy it**: the staged app directory is `build-rk3566/sim/apps/<app-id>/`. Put it in `/opt/phone/apps/` on the device; the launcher discovers it without a restart.
- **Publish it to the store server** and install it from the store on the device:

  ```bash
  export PHONE_UPLOAD_TOKEN=<token>
  cmake --build --preset rk3566 --target <target>_upload    # one app
  cmake --build --preset rk3566 --target upload             # all apps
  ```

  The token is any string you choose. It must match the `PHONE_SERVER_TOKEN` the server was started with (see below), otherwise the upload is rejected with 401.

  Set the server address in `phone.conf` or in the store's Settings page. The device must be able to reach the server over the network.

## Store server

Requires Python ≥ 3.12 and uv.

```bash
cd server
uv sync
PHONE_SERVER_TOKEN=<choose-a-token> ./run.sh   # listens on 0.0.0.0:8000
uv run pytest
```

Take an app, or a single version, off the store:

```bash
tools/phonepkg.py delete com.example.notes [versionCode]
```

The same `PHONE_UPLOAD_TOKEN` is used for upload and takedown. See [`server/README.md`](server/README.md) for all settings. Never commit the token.

## Documentation

- [`docs/DESIGN.md`](docs/DESIGN.md): architecture and scope of phase one (in Chinese)
- [`docs/adr/`](docs/adr/): architecture decision records (in Chinese)
- [`apps/_template/README.md`](apps/_template/README.md): app development conventions
- [`server/README.md`](server/README.md): store server settings and API usage

## Status

Phase one (launcher, store, lifecycle, system service, server and tooling) is complete. Not included yet: lock screen, notification center, settings app, network provisioning, package signature verification and push updates.

## License

Released under the [MIT License](LICENSE). Qt itself is licensed separately (LGPL/GPL/commercial); see the Qt licensing terms if you redistribute binaries that link against it.
