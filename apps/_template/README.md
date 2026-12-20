# App Template

由 `tools/new-app.py` 从 `apps/_template` 生成。

## 目录

| 文件 | 作用 |
|---|---|
| `CMakeLists.txt` | `phone_add_app()` 声明 id、名称、版本、图标；新增源文件加到 `add_executable` 里 |
| `main.cpp` | 入口：`Phone::Application`，注册 C++ 后端，加载 `qrc:/main.qml` |
| `notestore.h/.cpp` | C++ 后端示例（数据持久化到 `dataDir`），换成自己的业务类 |
| `main.qml` | 界面，根元素必须是 `AppWindow`（`import Phone.Sdk 1.0`） |
| `qml.qrc` | 新增的 QML 文件、图片要加进来 |
| `icon.png` | 256×256 PNG，桌面和商店都用它；换成自己的图标后在 `docs/ASSETS.md` 登记来源 |

## 约定

- **版本**：每次发布，`VERSION_CODE` 必须加 1（商店只比较它）；`VERSION` 是给人看的。
- **界面**：逻辑分辨率 1080×1240，竖屏，1:1 对应物理像素。`AppWindow` 的内容区已经避开底部手势条和软键盘。
- **数据**：只写 `phoneApp.dataDir`（C++ 里是 `app.dataDir()`）。更新应用时保留，卸载时删除。应用目录（`phoneApp.appDir`）是只读的，更新时会被整体替换。
- **系统服务**：QML 里用 `phoneSystem`（回桌面、打开其他应用、Toast、系统信息），调用结果是异步的，见 `sdk/include/phone/system.h` 和 `apps/hello/main.qml`。
- **输入**：输入框获得焦点会自动弹出软键盘，不需要自己处理（ADR 0008）。
- **日志**：`qDebug()` / `console.log()` 的输出在板子的 `/opt/phone/logs/<appId>.log`；崩溃时那里有调用栈。

## 构建与运行

```bash
# 宿主机：顶层构建会自动包含 apps/ 下的应用，构建后 tools/run-host.sh 的桌面上就能看到
cmake --build --preset host
tools/run-host.sh --scale 0.6 --launch com.example.apptemplate

# 板子：直接拷过去（Launcher 自动发现），或者打包上传到商店
cmake --build --preset rk3566
scp -O -r build-rk3566/sim/apps/com.example.apptemplate tspi:/opt/phone/apps/
PHONE_UPLOAD_TOKEN=... cmake --build --preset rk3566 --target apptemplate_upload
```
