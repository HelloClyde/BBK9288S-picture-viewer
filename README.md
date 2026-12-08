# 步步高 9288S 图片浏览

面向 9288S 的 D300 下载应用，使用系统文件选择器打开 JPG/JPEG、PNG、常见非压缩 BMP 和 GIF 首帧，以屏幕原生的 16 级灰阶预览。

![图片浏览首页](docs/screenshots/home.png) ![16 灰阶预览和工具栏](docs/screenshots/preview-png.png) ![隐藏工具栏](docs/screenshots/preview-fullscreen.png)

画面截取自 9288S 原厂固件模拟器。

## 安装和使用

将安装 ZIP 中的 `系统/程序/PICVIEW.EXE` 复制到设备的 `A:\系统\程序\`，退出 USB 磁盘模式后从「娱乐」启动「图片浏览」。首次安装后若列表尚未刷新，正常重启设备。安装包由下文的构建命令生成在 `dist/`。

1. 点「打开图片」选图。应用会记住本次运行中上次打开的目录。
2. 单击画面或按机身「确定」可切换工具栏。点 `−` 或 `+` 放大镜缩放，放大后按住画面拖动，或用方向键移动。
3. 点「适屏」恢复居中预览，点「打开」换图，点「返回」或按机身「退出」返回首页。

## 构建

在 Windows x64 上用 Python 3.11+、Git、GitHub CLI 和固定的 [BBK9288S SDK](https://github.com/HelloClyde/BBK9288S-sdk) 构建。

```powershell
git submodule update --init sdk
python sdk/tools/bootstrap.py
python build.py
python tools/package_release.py
```

经过主机测试和原厂固件模拟器验证。真机验证目前覆盖上一构建和测试图片的传输回读。[构建与打包](docs/BUILDING.md) · [验证记录](docs/VERIFICATION.md) · [来源与许可](NOTICE.md)
