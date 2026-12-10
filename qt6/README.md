# FITS / DNG Image Viewer — Qt6 / C++ 版

这是仓库中 `fits_viewer.py` 的 Qt6 + C++ 重写版本，功能与 Python/Tkinter 版对齐，
并额外提供 edssdk MTF 拉伸和 Ubuntu `.deb` 安装包。Python 版保持原样，两个版本可以并存。

## 功能对照

| 功能 | Python/Tkinter 版 | Qt6/C++ 版 |
| --- | --- | --- |
| 打开 FITS / DNG | ✅ | ✅ |
| 拖放打开整个窗口 | ✅（tkinterdnd2） | ✅（Qt 原生 drag & drop） |
| `Ctrl+V` 粘贴文件路径 / `file://` URI | ✅ | ✅ |
| 命令行打开文件 | ✅ | ✅ |
| 二维 FITS、三通道 RGB FITS（平面优先/通道优先） | ✅ | ✅ |
| DNG 原始 Bayer 数据（LibRaw/rawpy） | ✅ | ✅（LibRaw） |
| RGGB / BGGR / GRBG / GBRG 2×2 Debayer（前后可切换） | ✅（单向） | ✅（可来回切换） |
| edssdk MTF 拉伸（一键切换、再次点击还原） | ❌ | ✅ |
| Bayer 原始帧按 CFA 分 R/G/B 统计直方图 | ❌ | ✅ |
| Debayer 后按转色 RGB 像素统计直方图 | ✅ | ✅ |
| 灰度图直方图单列显示 Gray | ❌ | ✅ |
| 直方图横/纵坐标刻度、数值标签与网格 | ❌ | ✅ |
| RGB 直方图、固定 256 bins、Log/Linear | ✅ | ✅ |
| 直方图数据表（Bin/Range/R/G/B，灰度图仅 Gray） | ✅（重复三列） | ✅ |
| FITS 头（逐 HDU、关键词/值/注释） | ✅ | ✅ |
| DNG TIFF 标签（IFD0、SubIFD、Exif） | ✅（Pillow） | ✅（内置 TIFF 解析） |
| DNG ActiveArea / Full raw frame / 红框 | ✅ | ✅ |
| Range 档位（Auto/8/10/12/14/16 位/Float 0–1） | ✅ | ✅ |
| Auto enlarge、滚轮以光标为中心缩放、拖动平移、双击复位 | ✅ | ✅ |
| 状态栏显示尺寸、Bayer 排列、ActiveArea、显示比例 | ✅ | ✅ |
| 鼠标悬浮显示像素坐标与值（灰度/RGB、MTF 显示值） | ❌ | ✅ |
| 只绘制可见视口，缩放不重采样整幅图 | ✅ | ✅ |
| Ubuntu `.deb` 安装包 | ❌ | ✅ |

## 构建依赖（Ubuntu 24.04）

```bash
sudo apt install -y \
    build-essential cmake ninja-build pkg-config \
    qt6-base-dev libcfitsio-dev libraw-dev
```

- Qt 6.2+（开发与测试使用 6.4.2）
- cfitsio 4.x（FITS 读写）
- LibRaw 0.21+（DNG 解码；缺失时 CMake 会关闭 DNG 支持，FITS 仍可用）
- MTF 所需的 edssdk 代码已经内嵌在 `qt6/third_party/edssdk`，构建时不需要外部
  edssdk 仓库或库文件；deb 内是编译后的代码，安装时也没有 edssdk 依赖。

## 构建与运行

```bash
cd qt6
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build

# 运行
./build/fitsviewer
# 或直接打开文件
./build/fitsviewer ../20260902-142604_FreeShoot_01.fit
```

构建完成后可执行文件为 `qt6/build/fitsviewer`。

## 跨平台 CI（Linux / macOS / Windows）

| 平台 | workflow | 产物 |
| --- | --- | --- |
| Linux x64 | [linux.yml](../.github/workflows/linux.yml) | `fitsviewer-linux-deb`、`fitsviewer-linux-appimage`、`fitsviewer-linux-rpm` |
| macOS | [macos.yml](../.github/workflows/macos.yml) | `fitsviewer-macos`（`.app` 的 zip） |
| Windows x64 | [windows.yml](../.github/workflows/windows.yml) | `fitsviewer-windows-x64`（exe + DLL） |

Linux 分成三个 job：

- `build-deb`：Ubuntu 24.04 runner，构建并 `cpack -G DEB`
- `build-appimage`：Ubuntu 22.04 runner（更低的 glibc 基线），用 `linuxdeploy` + Qt 插件打包 AppImage
- `build-rpm`：Fedora 容器，`cpack -G RPM`，产物可用 `dnf`/`yum` 安装

Linux 安装方式：

```bash
# Debian / Ubuntu
sudo apt install ./fitsviewer_*.deb

# Fedora / RHEL / Rocky / AlmaLinux
sudo dnf install ./fitsviewer-*.rpm
# 或
sudo yum localinstall ./fitsviewer-*.rpm

# AppImage
chmod +x fitsviewer-*.AppImage
./fitsviewer-*.AppImage
# 没有 FUSE 时：
./fitsviewer-*.AppImage --appimage-extract-and-run
```
macOS 使用 Homebrew Qt/cfitsio/LibRaw，构建 `.app` 后用 `macdeployqt` + `dylibbundler`
把 Qt 和第三方 dylib 收进 bundle，再做 ad-hoc codesign。

macOS 下载的 zip 解压后可直接运行 `fitsviewer.app`；由于是 ad-hoc 签名，首次打开可能需要在
“系统设置 → 隐私与安全性”中允许，或执行：

```bash
xattr -dr com.apple.quarantine fitsviewer.app
```

本地 macOS 构建：

```bash
brew install cmake ninja qt cfitsio libraw pkg-config
cd qt6
export PKG_CONFIG_PATH="$(brew --prefix cfitsio)/lib/pkgconfig:$(brew --prefix libraw)/lib/pkgconfig"
cmake -S . -B build-macos -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_PREFIX_PATH="$(brew --prefix qt);$(brew --prefix cfitsio);$(brew --prefix libraw)"
cmake --build build-macos --parallel
ctest --test-dir build-macos --output-on-failure
```

## Windows 构建（MSYS2 / GitHub Actions）

仓库已加入 [.github/workflows/windows.yml](../.github/workflows/windows.yml)：

- 在 `windows-latest` runner 上用 MSYS2 UCRT64 构建 x64 版本
- 安装 `mingw-w64-ucrt-x86_64-{gcc,cmake,ninja,pkgconf,qt6-base,qt6-tools,cfitsio,libraw,ntldd}`
- 构建后运行 CTest，再用 `windeployqt` + `ntldd -R` 收集 Qt/cfitsio/LibRaw 及其 MinGW DLL
- 产物上传为 artifact：`fitsviewer-windows-x64`
- 触发方式：push/PR 修改 `qt6/**`，或手动 `workflow_dispatch`

下载 artifact 解压后运行：

```text
fitsviewer-windows-x64/
├── bin/fitsviewer.exe
├── bin/Qt6*.dll
├── bin/platforms/qwindows.dll
└── README.md
```

注意 Windows 版不是单文件 exe，必须保留 Qt 插件和 DLL；edssdk MTF 源码已经内嵌在
`third_party/edssdk`，CI 不需要私有 edssdk 仓库。

本地 Windows/MSYS2 构建：

```bash
pacman -S --needed \
  mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-ninja \
  mingw-w64-ucrt-x86_64-pkgconf mingw-w64-ucrt-x86_64-qt6-base mingw-w64-ucrt-x86_64-qt6-tools \
  mingw-w64-ucrt-x86_64-cfitsio mingw-w64-ucrt-x86_64-libraw

cd qt6
cmake -S . -B build-win -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build-win --parallel
ctest --test-dir build-win --output-on-failure
```

## 测试

```bash
ctest --test-dir build --output-on-failure
```

测试由四组 Qt Test 组成，全部在 `QT_QPA_PLATFORM=offscreen` 下运行：

- `test_algorithms`：Debayer、归一化、直方图、Bayer 排列、ActiveArea、缩放/视口几何、
  元数据格式化、FITS 卡片解析。
- `test_loaders`：运行时生成小型 FITS（二维 Bayer、平面优先 RGB、扩展 HDU），并校验
  仓库里的真实 `.fit` / `.dng` 样例；样例不存在时自动跳过。
- `test_mtf`：把 MTF 适配层的输出与直接调用 edssdk `eds_rgb48_to_rgb24_mtf` 的结果
  逐字节比较，覆盖 RGB、灰度复制和 Float 0–1。
- `test_ui`：离屏构建完整窗口、加载图像、Debayer 前后切换、切换 MTF/Range/Full raw
  frame、检查 Bayer 分通道/灰度单列直方图、模拟鼠标悬浮检查像素坐标/值，并把截图
  保存到 `build/ui-*.png`。

真实样例的像素值和直方图计数已与 Python 版使用的 astropy/rawpy 结果逐项核对。

## 打包成 Ubuntu .deb

```bash
cd qt6
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
cd build
cpack -G DEB
```

产物为：

```text
qt6/build/fitsviewer_1.4.0_amd64.deb
```

安装：

```bash
sudo apt install ./fitsviewer_1.4.0_amd64.deb
```

安装后可以从应用菜单启动 “FITS / DNG Image Viewer”，或直接运行：

```bash
fitsviewer
```

卸载：

```bash
sudo apt remove fitsviewer
```

包的依赖由 `dpkg-shlibdeps` 自动生成，通常包括 `libqt6widgets6t64`、`libqt6concurrent6t64`、
`libcfitsio10t64`、`libraw23t64` 等；安装时会由 apt 自动补齐。edssdk 的 MTF 代码已编译进
可执行文件，不是运行时依赖。

查看包内容/依赖：

```bash
dpkg-deb --info fitsviewer_1.4.0_amd64.deb
dpkg-deb --contents fitsviewer_1.4.0_amd64.deb
```

安装布局：

```text
/usr/bin/fitsviewer
/usr/share/applications/fitsviewer.desktop
/usr/share/icons/hicolor/{16,22,24,32,48,64,128,256}x.../apps/fitsviewer.png
/usr/share/doc/fitsviewer/README.md
```

## 命令行选项

```text
fitsviewer [file]

--screenshot <path>   渲染窗口到 PNG 后退出（可配合 QT_QPA_PLATFORM=offscreen 做无头检查）
--size <WxH>          --screenshot 使用的窗口尺寸，例如 1280x820
--debayer             启动时对 Bayer 图像执行 Debayer
--full-frame          启动时显示含遮蔽边框的完整原始帧（DNG）
--mtf                 启动时应用 edssdk MTF 拉伸
--help / --version
```

无头截图示例：

```bash
QT_QPA_PLATFORM=offscreen ./build/fitsviewer \
    --screenshot /tmp/fitsview.png --size 1280x820 \
    ../20260902-142604_FreeShoot_01.fit
```

## 代码结构

```text
qt6/
├── CMakeLists.txt              # 构建、测试、安装与 CPack DEB 配置
├── resources.qrc               # 窗口图标资源
├── packaging/                  # .desktop、hicolor 图标
├── third_party/edssdk/         # 内嵌的 edssdk MTF/直方图 C 源与最小类型 shim
├── src/
│   ├── ImageTypes.h            # ImageData / FrameView / ActiveArea / MetadataRow
│   ├── ImageAlgorithms.*       # 归一化、直方图、Debayer、几何、元数据格式化
│   ├── MtfStretch.*            # edssdk MTF 适配：RGB48 转换、采样统计、LUT 应用
│   ├── FitsLoader.*            # cfitsio 读取 FITS、80 列卡片解析
│   ├── TiffReader.*            # DNG/TIFF IFD0/SubIFD/Exif 标签与 ActiveArea
│   ├── DngLoader.*             # LibRaw 解码、黑电平/白电平缩放、非 Bayer 回退
│   ├── Loader.*                # 按扩展名分发
│   ├── ImageView.*             # QAbstractScrollArea 图像视口、缩放/平移/红框
│   ├── HistogramWidget.*       # 自绘 RGB 直方图（Log/Linear）
│   ├── TableModels.*           # 直方图表格与文件头表格模型
│   ├── MainWindow.*            # 工具栏、分栏、拖放/粘贴/打开流程
│   └── main.cpp                # 入口、命令行、离屏截图
└── tests/                      # Qt Test 单元/集成/UI 测试
```

## 实现要点

- **数据布局**：FITS 的 `(3, H, W)` 平面优先数据在读取时交错成 `(H, W, 3)`；DNG 的
  ActiveArea 裁剪使用 `FrameView` 非拥有视图，不复制整幅原始帧。
- **显示**：`ImageView` 只绘制可见 tile。缩小时先用 2 的幂做预缩小并缓存，最终用
  `QPainter::drawImage` 采样；放大时用最近邻，保持像素原貌。
- **量程**：与 Python 版相同，`Auto` 根据数据峰值推断；超出量程的像素饱和到 255，
  并在直方图最高 bin 中累计，不丢弃。
- **DNG**：LibRaw 的 `raw_image` 全帧 + DNG `ActiveArea` 标签；读取不到标签时回退到
  LibRaw 的 `top_margin/left_margin`。黑电平按 `cblack`/`black` 处理，白电平用
  `color.maximum`。
- **DNG 非 Bayer**：LibRaw 的 `dcraw_process` 输出 16-bit sRGB，再缩放到查看器统一的
  0–16383 空间，对应 Python 版 `raw.postprocess` 分支。
- **MTF 拉伸**：复用内嵌在 `third_party/edssdk` 的 edssdk `eds_rgb_stretch.c` /
  `eds_histogram.c`（源码来自 edssdk commit `4f0a0c9`，仅将完整 `eds_types.h`
  换成最小 shim）。按当前
  `Range` 把 float 样本映射到 8/10/12/14/16-bit 原生 DN（Float 0–1 映射到 16-bit），
  灰度帧复制成 RGB 后统计。edssdk 对每通道用 4096-bin 直方图求 median/MAD，生成
  shadows/highlights/midtones，再构建 3 张 LUT 并分块并行应用。默认参数为
  `target_background=0.25`、`clipping_point=-2.8`、`min_mad=1.0`。
- **MTF 切换**：按钮按下后显示拉伸图，直方图同步切换为拉伸后的 8-bit 统计；再次点击
  从缓存的原始显示恢复，Range/缩放/平移状态不变。MTF 状态在状态栏显示 `| MTF`，
  鼠标悬停状态栏可查看每通道的 shadows/highlights/midtones。
- **直方图模式**：未 Debayer 的 Bayer 帧按 2×2 CFA 排列把样本分到 R/G/B（ActiveArea
  裁剪时使用平移后的 pattern）；Debayer 后按转色后的 RGB 像素统计；二维 FITS 没有
  `BAYERPAT` 时视为真正的灰度图，表格只显示一列 `Gray`，曲线也只画一条灰线。
  MTF 作用在 Bayer 原始帧上时仍按 CFA 分 R/G/B，作用在灰度图上时保持 Gray 单列。
- **Debayer 切换**：按钮改为可勾选状态，点击进入 Debayer 后视图，再次点击回到
  Bayer 原始帧；状态栏在 `Bayer RGGB` 与 `Debayered RGB` 之间切换。Full raw frame
  变化时会基于新裁剪重新 Debayer，MTF 开启时也会在新视图上重新计算。
- **直方图刻度**：横轴显示 0、1/4、1/2、3/4、满量程五档 level 刻度；纵轴 Log 模式
  使用 1/10/100/1k/... 的对数十倍刻度，Linear 模式使用 0 到最大计数的线性刻度，
  并绘制对应网格、刻度线和轴标题 `level`/`count`。
- **像素读数**：`ImageView` 开启鼠标跟踪，把视口坐标 + 滚动偏移换算成当前帧的
  0-based 像素坐标；底部状态栏右侧显示 `x=..., y=... | gray=...` 或
  `R=... G=... B=...`。MTF 模式下追加 `MTF=(r,g,b)` 的 8-bit 显示值；DNG
  ActiveArea 裁剪时悬停提示中给出完整原始帧坐标。缩放、平移、Debayer、Full raw
  frame、Range、MTF 切换后都会重新映射。

## 与 Python 版的差异

- 界面由 Tkinter 换成 Qt 6 Widgets，布局和样式略有不同，但功能入口一致。
- FITS 头解析对 `HIERARCH` 与 `CONTINUE` 长字符串未做合并；普通卡片、COMMENT/HISTORY、
  字符串/逻辑/数值/复数元组的显示与 Python 版一致。
- 拖放调试日志（`FITSVIEW_DEBUG_DND`）不再输出；Qt 原生拖放不需要该调试开关。
- 加载、Debayer 与 MTF 仍在 UI 线程完成，但会显示等待光标；样例 8K RGB FITS 普通
  显示约 2 秒、峰值内存约 1 GB，开启 MTF 后约 4.3 秒、峰值内存约 1.2 GB；8K DNG
  Debayer+MTF 约 3 秒、峰值内存约 0.5 GB。MTF 分块并行应用，8K 帧的拖放/缩放仍只
  绘制可见 tile。

## 界面截图

真实样例 `20260902-142604_FreeShoot_01.fit`：

![FITS 样例](docs/screenshot-fits.png)

Bayer 原始帧按 CFA 分 R/G/B 统计（横纵坐标带刻度）：

![Bayer 直方图](docs/screenshot-bayer-hist.png)

灰度图直方图只显示 Gray 一列：

![灰度直方图](docs/screenshot-gray-hist.png)

DNG 完整原始帧模式（红框为 ActiveArea）：

![DNG Full raw frame](docs/screenshot-dng-full.png)

edssdk MTF 拉伸（真实 FITS 样例，状态栏显示 `| MTF`）：

![MTF 拉伸](docs/screenshot-mtf.png)

鼠标悬浮像素读数（底部状态栏右侧显示坐标和灰度值）：

![像素读数](docs/screenshot-hover.png)
