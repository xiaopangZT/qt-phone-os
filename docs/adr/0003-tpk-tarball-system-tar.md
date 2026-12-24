# ADR 0003：应用包用 .tpk（tar.gz），在设备上用系统 tar 解压

**状态**：已采纳

**背景**：sysroot 里没有 libarchive。板子上 busybox 自带的 tar 支持 `-z`。

**决策**：
- 包格式是 tar.gz，扩展名用 `.tpk`。
- Launcher 先校验 SHA256，再用 QProcess 调用 `tar -xzf` 把包解压到 `apps/.staging/<id>`。
- 解压完成后校验 manifest，对所有文件和目录执行 fsync，然后用 rename 原子地替换掉旧目录，再对 `apps/` 执行 fsync。只改名不 fsync 时，安装后几十秒内断电会留下 0 字节的文件，应用从桌面消失（2026-12-24 真机出现过）。
- 解压前由 Launcher 自己读 tar 头（zlib 解压 + 解析 ustar/GNU/pax 头，`launcher/core/tarindex.cpp`）列出包内条目，拒绝绝对路径、带 `..` 的路径、指向包外的符号链接和硬链接，以及设备文件等其他类型的条目。

**修订（工单 04）**：最初的方案是用 `tar -tzf` 列出路径再检查。在板子上实测发现 busybox tar 列出时会悄悄去掉开头的 `/` 和 `../`，硬链接在 `-tv` 输出里也显示成普通文件，所以 `tar -tzf` 的输出不能用来做安全检查。解压仍然交给系统 tar。

**理由**：
- 不引入新的依赖，也不需要重新编译系统镜像。
- 用 Python 的 tarfile 模块打包很方便。
