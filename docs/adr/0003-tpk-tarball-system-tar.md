# ADR 0003：应用包用 .tpk（tar.gz），在设备上用系统 tar 解压

**状态**：已采纳

**背景**：sysroot 里没有 libarchive。板子上 busybox 自带的 tar 支持 `-z`。

**决策**：
- 包格式是 tar.gz，扩展名用 `.tpk`。
- Launcher 先校验 SHA256，再用 QProcess 调用 `tar -xzf` 把包解压到 `apps/.staging/<id>`。
- 解压完成后校验 manifest，然后用 rename 原子地替换掉旧目录。
- 解压前先用 `tar -tzf` 列出包内文件，拒绝绝对路径和带 `..` 的路径。

**理由**：
- 不引入新的依赖，也不需要重新编译系统镜像。
- 用 Python 的 tarfile 模块打包很方便。
