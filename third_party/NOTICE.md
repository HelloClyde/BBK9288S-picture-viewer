# 第三方组件

安装包中随附解码器许可和字形授权文件。[解码器许可](LICENSES.txt) · [Pngle MIT](pngle/LICENSE) · [字形授权](../assets/Fusion-Pixel-OFL.txt)

- **TJpgDec R0.03，ChaN。** 在 `tjpgd/` 中保留原始版权和授权声明。启用 8 位灰度输出与原生降采样，应用作者发布的 2023 年灰度剪裁补丁，并在读取 JPEG 段时检查长度。[TJpgDec](https://elm-chan.org/fsw/tjpgd/) · [补丁](https://elm-chan.org/fsw/tjpgd/patches.html)
- **Pngle v1.1.0，kikuchan，MIT。** 源码包含其附带的 miniz，许可见 `pngle/LICENSE` 和 `pngle/miniz.c`。在此构建中关闭浮点伽马校正，跳过背景色块，检查 IDAT 流结尾，并用条件回绕替代扫描线内的取余运算。[Pngle v1.1.0](https://github.com/kikuchan/pngle/tree/v1.1.0)
- **stb_image v2.34，公共领域或 MIT。** 使用提交 `6b5799bae8a1fe3792691ef4b72ae26434c3e799`，许可见文件末尾。用于 GIF 首帧和渐进式等 JPEG 变体。将 JPEG 位流读取中的循环移位改为独立提取和移位，以适配 S1C33 编译器，并修正渐进式扫描遇到结束标记后跳过剩余缓存位的问题。[stb_image.h](https://github.com/nothings/stb/blob/6b5799bae8a1fe3792691ef4b72ae26434c3e799/stb_image.h)
- **Fusion Pixel Font，TakWolf，SIL OFL 1.1。** `src/ui_font.h` 包含 v2026.11.10 的 12 像素简体中文版界面字形子集。授权见 `assets/Fusion-Pixel-OFL.txt`。[Fusion Pixel Font v2026.11.10](https://github.com/TakWolf/fusion-pixel-font/releases/tag/2026.11.10)
