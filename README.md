# FITS Image Viewer

一个基于 Tkinter 的 FITS 图像查看工具，支持：

- 点击 `Open FITS` 或拖入 `.fits/.fit/.fts` 文件
- 显示二维 FITS 原始图像
- 根据 FITS 头中的 `BAYERPAT`（支持 RGGB、BGGR、GRBG、GBRG）执行 2×2 Debayer
- 显示 RGB 直方图，固定 256 bins
- 直方图纵轴切换 Log / Linear，默认 Log
- 鼠标滚轮缩放，按住鼠标左键拖动查看大图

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

`tkinterdnd2` 是可选增强依赖。如果系统安装失败，工具仍可通过 `Open FITS` 按钮打开文件。
