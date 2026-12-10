# FITS / DNG Image Viewer

> **Qt6 / C++ 重写版**：功能与下方 Python/Tkinter 版对齐，并增加自包含的 edssdk MTF 一键拉伸、Bayer/灰度直方图与鼠标悬浮像素读数，
> 可打包成 Ubuntu `.deb`。构建、测试、安装方法见 [qt6/README.md](qt6/README.md)。

一个基于 Tkinter 的 FITS / DNG 图像查看工具，支持：

- 点击 `Open Image`、拖入、或用 `Ctrl+V` 粘贴路径打开 `.fits/.fit/.fts/.dng` 文件
- 显示二维 FITS 原始图像、三通道 RGB FITS（`NAXIS3=3`）、以及 DNG 的原始 Bayer 数据
- 根据 FITS 头中的 `BAYERPAT`、或 DNG 中 LibRaw 报告的 CFA 排列（支持 RGGB、BGGR、GRBG、GBRG）执行 2×2 Debayer
- 显示 RGB 直方图，固定 256 bins
- `File Header` 标签页列出文件头关键词：FITS 逐个 HDU 的 header 卡片（关键词 / 值 / 注释），DNG 的 TIFF 主 IFD、原始数据 SubIFD 与 EXIF 标签
- DNG 默认只显示 ActiveArea；勾选 `Full raw frame` 可查看含遮蔽边框的完整感光面数据，并用红框标出 ActiveArea
- 直方图纵轴切换 Log / Linear，默认 Log
- `Range` 量程档位：Auto / 8 / 10 / 12 / 14 / 16 位 / Float 0–1
- `Auto enlarge`：默认把画面放大到填满窗口；取消勾选后小图按 1:1 原始像素显示，大图仍自动缩小适配
- 鼠标滚轮以光标为中心缩放（0.05×–32×，每格 1.2 倍），双击左键回到适配窗口的视图；按住鼠标左键拖动平移。状态栏显示当前实际显示比例

安装依赖：

```bash
python -m pip install -r requirements.txt
```

运行：

```bash
python fits_viewer.py
# 或启动后自动打开指定文件
python fits_viewer.py your_image.fits
```

运行测试：

```bash
python -m pytest -q test_fits_viewer.py
```

`tkinterdnd2` 是可选增强依赖。如果系统安装失败，工具仍可通过 `Open Image` 按钮打开文件。

## 关于量程档位

FITS 头里**没有**标识传感器位深的字段：`BITPIX` 描述的是存储格式（`16` = 无符号 16 位容器，
`-32` = 32 位浮点），12/14/16 位传感器的数据都可能存在同一个 `BITPIX=16` 容器里。
所以工具栏提供 `Range` 手动档位：

- **Auto**（默认）：浮点且最大值 ≤ 1.0 判为 Float 0–1，否则取能容纳实际最大值的最小档位。
  注意暗场等没有饱和像素的图可能被判低一档，此时手动指定即可。
- **手动档位**：8 / 10 / 12 / 14 / 16 位、Float 0–1。

选定档位后，该档满量程映射到显示的 0–255，直方图 256 个 bin 均分该量程。
**超出档位上限的像素不会丢弃，而是并入最高一档（bin 255）并在显示上饱和**，
所以调窄档位时可以从 bin 255 的计数直接看出有多少像素过曝。

## 关于拖放

拖放整个窗口都是接收区域（不只是图像画布）。数据来源两种格式都支持：`file://` URI 和裸路径。

在 GNOME/Wayland 会话下，Nautilus 拖到 XWayland 应用（本工具、VS Code、Chrome 等）
存在上游的间歇性问题，偶尔要多拖一两次才识别。如果遇到，可用这两种等价方式：

- `Ctrl+V`：文件管理器里 `Ctrl+C` 复制后，在窗口内按 `Ctrl+V` 打开
- 命令行参数：`python fits_viewer.py your_image.dng`

调试日志默认开启，四个拖放入口的完整事件（`data`/`types`/`action` 等）会打到 stderr。不需要时可以关掉：

```bash
FITSVIEW_DEBUG_DND=0 python fits_viewer.py
```
