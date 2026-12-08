# 构建与打包

目标为步步高 9288S，采用 S1C33 GNU33 ABI 和 D300 包格式。`sdk/` 固定到 `b5101489ac9524f5e75e3ca9115bf69a36861906`。构建使用 SDK 的 Windows LLVM 工具链，工具链源码基于 `autch/llvm-s1c33` 提交 `f6e7f2d31f56b80e74f116f96f6fac5ffb126cf7`，带 SDK 的 GNU33 ABI 补丁。[固定 SDK 提交](https://github.com/HelloClyde/BBK9288S-sdk/commit/b5101489ac9524f5e75e3ca9115bf69a36861906)

## 从源码构建

```powershell
git submodule update --init sdk
python sdk/tools/bootstrap.py
python build.py
python tools/package_release.py
```

若 GitHub CLI 尚未登录，先运行 `gh auth login`。也可下载 SDK 发布页中 `dependencies.lock.json` 列出的工具链和组件模拟器 ZIP，再运行 `python sdk/tools/bootstrap.py --from-dir '<下载目录>'`。两种方式均由 SDK 核对锁定的 SHA-256。[SDK 依赖附件](https://github.com/HelloClyde/BBK9288S-sdk/releases/tag/build-deps-20261130)

`build.py` 默认使用仓库内的 `sdk/` 和它的 `.deps/toolchain`。本机已有 SDK 或工具链时，可用 `--sdk`、`--toolchain` 或 `BBK9288S_SDK`、`BBK9288S_TOOLCHAIN` 指定。生成 `dist/图片浏览.exe` 和 `build/native/build-report.json`。打包会核对报告中的 SDK 提交、版本和 EXE 散列。

## 交付文件

`python tools/package_release.py` 将 `PICVIEW.EXE`、`BBK9288S-picture-viewer-<版本>.zip` 和 `SHA256SUMS.txt` 写入 `dist/`。ZIP 包含设备安装路径、简要说明和许可文件。EXE 内部标题为「图片浏览」，分类为「娱乐」。

## 主机测试和字形再生成

主机测试需要 GCC 和 Pillow，生成测试图并检查解码像素、预览缩放、拖动边界以及损坏图片打开失败后的状态。

```powershell
python -m pip install Pillow==12.3.0
python tools/test.py
```

启动图标和界面字形子集已随源码保存。更新素材可用 `python tools/generate_assets.py <Fusion-Pixel-12px-比例字宽-BDF-ZIP>`，选择 v2026.11.10 的 `fusion-pixel-font-12px-proportional-bdf-v2026.11.10.zip`，依赖同版 Pillow。[字体发布页](https://github.com/TakWolf/fusion-pixel-font/releases/tag/2026.11.10)

## GitHub Actions

`main`、PR 和手动触发运行主机测试和 Windows D300 构建检查。推送与 `VERSION` 一致的 `v` 标签时，从同一次构建生成并上传 Release 资产。只有标签发布 job 有写入权限，带后缀的版本标记为预发布。
