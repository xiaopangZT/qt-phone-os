# 素材登记

系统界面里用到的所有图片、图标、字体、壁纸，以及它们的来源和许可证。规则（DESIGN.md §3.2）：只用自制或开源素材，不用 Apple 的素材。新增素材时在这里加一行。

## 本仓库自制

以下素材是本项目自己做的，跟随仓库的许可证。

| 素材 | 位置 | 说明 |
|---|---|---|
| 商店图标 | `launcher/app/qml/icons/store.svg` | 工单 04 手写的 SVG：蓝色渐变底，购物袋加对勾 |
| Hello 示例图标 | `apps/hello/icon.png` | 工单 02 由程序生成：橙色渐变底，白色圆环 |
| 应用模板图标 | `apps/_template/icon.png` | 由程序（PIL）生成：紫到蓝的渐变底，白色圆角方框加一个加号。生成的新应用默认用它，正式发布前应换掉 |
| 默认壁纸 | `launcher/app/qml/Wallpaper.qml` | 由 QML 代码生成：竖向渐变，叠加几个半透明圆，没有图片文件 |
| 状态栏图标（WiFi、有线、电池、充电闪电、插头） | `launcher/app/qml/StatusBar.qml` | 用 Canvas 代码绘制，没有图片文件 |
| 毛玻璃、圆角图标遮罩 | `launcher/app/qml/FrostedGlass.qml`、`RoundedMask.qml` | 自写的 GLSL 着色器 |
| 应用无图标时的占位图标 | `launcher/app/qml/AppIcon.qml` | 灰色圆角方块加应用名首字 |

## 系统提供（不随本项目分发）

字体由 Buildroot 根文件系统和宿主机系统提供，界面里没有指定字体，由 fontconfig 选择。

| 素材 | 来源 | 许可证 |
|---|---|---|
| DejaVu Sans（板子上的默认西文字体） | Buildroot `dejavu` 包，`/usr/share/fonts/dejavu` | Bitstream Vera 许可证及其公有领域部分（DejaVu 的修改） |
| 思源黑体 Source Han Sans CN（板子上的中文字体） | Buildroot 包，`/usr/share/fonts/source-han-sans-cn` | SIL Open Font License 1.1 |
| Liberation、Font Awesome | Buildroot 自带，`/usr/share/fonts`，界面目前没有用到 | SIL OFL 1.1 |
