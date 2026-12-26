# 素材登记

系统界面里用到的所有图片、图标、字体、壁纸，以及它们的来源和许可证。规则（DESIGN.md §3.2）：只用自制或开源素材，不用 Apple 的素材。新增素材时在这里加一行。

## 本仓库自制

以下素材是本项目自己做的，跟随仓库的许可证。

| 素材 | 位置 | 说明 |
|---|---|---|
| 商店图标 | `launcher/app/qml/icons/store.svg` | 工单 04 手写的 SVG：蓝色渐变底，购物袋加对勾 |
| Hello 示例图标 | `apps/hello/icon.png` | 工单 02 由程序生成：橙色渐变底，白色圆环 |
| 应用模板图标 | `apps/_template/icon.png` | 由程序（PIL）生成：紫到蓝的渐变底，白色圆角方框加一个加号。生成的新应用默认用它，正式发布前应换掉 |
| 设置应用图标 | `apps/settings/icon.png` | 由程序（PIL）生成：灰蓝渐变底，白色齿轮 |
| WiFi 信号强度图标 | `apps/settings/icons/signal-*.svg` | 由程序生成的 SVG，0–3 格 |
| 设置应用占位头像 | `apps/settings/assets/avatar-placeholder.png` | 由程序（PIL）生成。本机存在 `assets/local/avatar.png` 时改用那一张 |
| 语音助手图标、阴影图片 | `apps/assistant/icon.png`、`apps/assistant/images/` | 由程序（PIL）生成：蓝色渐变底，白色声波；圆形和圆角矩形的柔和阴影 |
| 天气应用图标 | `apps/weather/icon.png` | 由程序（PIL）生成：蓝色渐变底，黄色太阳，前面一朵白云 |
| 默认壁纸 | `launcher/app/qml/Wallpaper.qml` | 由 QML 代码生成：竖向渐变，叠加几个半透明圆，没有图片文件 |
| 状态栏图标（WiFi、有线、电池、充电闪电、插头） | `launcher/app/qml/StatusBar.qml` | 用 Canvas 代码绘制，没有图片文件 |
| 毛玻璃、圆角图标遮罩 | `launcher/app/qml/FrostedGlass.qml`、`RoundedMask.qml` | 自写的 GLSL 着色器 |
| 应用无图标时的占位图标 | `launcher/app/qml/AppIcon.qml` | 灰色圆角方块加应用名首字 |

## 第三方开源素材

| 素材 | 位置 | 来源 | 许可证 |
|---|---|---|---|
| Ionicons 7.4.0：wifi、volume-low、volume-high、sunny、refresh、information-circle-outline、lock-closed、chevron-back、chevron-forward | `apps/settings/icons/`（除 `signal-*.svg` 以外的 SVG） | <https://ionic.io/ionicons>，取自 npm 包 `ionicons@7.4.0` 的 `dist/svg/`；只改了颜色和尺寸，部分改了文件名 | MIT，全文在 `apps/settings/icons/IONICONS-LICENSE` |
| Lucide 1.96.0：mic、settings、wifi、wifi-off、x、chevron-left、refresh-cw、audio-lines、rotate-cw、circle-alert、zap | `apps/assistant/icons/` | <https://lucide.dev>，取自 npm 包 `lucide-static@1.96.0`；只把线条颜色改成白色 | ISC，部分图标源自 Feather（MIT），全文在 `apps/assistant/icons/LUCIDE-LICENSE` |
| QWeather Icons 1.8.0：和风天气代码 1xx、3xx、4xx、5xx、9xx 的实心版 | `apps/weather/icons/weather/` | <https://github.com/qwd/Icons>，取自 npm 包 `qweather-icons@1.8.0` 的 `icons/*-fill.svg`；只把颜色改成白色，文件名去掉 `-fill` | MIT，全文在 `apps/weather/icons/weather/QWEATHER-ICONS-LICENSE` |
| Lucide 1.96.0：map-pin、compass、wind、droplets、sunrise、sunset、circle-alert、check、search、x | `apps/weather/icons/` | <https://lucide.dev>，取自 npm 包 `lucide-static@1.96.0`；只把线条颜色改成白色 | ISC，部分图标源自 Feather（MIT），全文在 `apps/weather/icons/LUCIDE-LICENSE` |
| Inter 4.1：Regular、SemiBold | `apps/assistant/fonts/` | <https://github.com/rsms/inter/releases/tag/v4.1> 的 `extras/ttf/`，未修改 | SIL OFL 1.1，全文在 `apps/assistant/fonts/INTER-LICENSE.txt` |

## 不进仓库的素材

`apps/settings/assets/local/avatar.png` 是作者的头像，版权不属于本项目，不适用仓库的许可证，已被 `.gitignore` 排除。在有这个文件的机器上构建和打包，安装包里会包含它；公开分发安装包前应先移走。

## 系统提供（不随本项目分发）

字体由 Buildroot 根文件系统和宿主机系统提供，除语音助手和天气外，界面里没有指定字体，由 fontconfig 选择。天气在板子上用思源黑体 CN，在宿主机上用 Noto Sans CJK SC。

| 素材 | 来源 | 许可证 |
|---|---|---|
| DejaVu Sans（板子上的默认西文字体） | Buildroot `dejavu` 包，`/usr/share/fonts/dejavu` | Bitstream Vera 许可证及其公有领域部分（DejaVu 的修改） |
| 思源黑体 Source Han Sans CN（板子上的中文字体） | Buildroot 包，`/usr/share/fonts/source-han-sans-cn` | SIL Open Font License 1.1 |
| Liberation、Font Awesome | Buildroot 自带，`/usr/share/fonts`，界面目前没有用到 | SIL OFL 1.1 |
