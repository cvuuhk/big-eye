# big-eye

big-eye 是一个基于 C23、SDL3 和 Wayland 的轻量级无边框全屏图片查看器。

## 功能

- 支持 PNG、JPEG、JPEG XL、JPEG 2000、TIFF、WebP、GIF、BMP、TGA、HEIF/HEIC、AVIF/AVIFS、SVG
- 通过文件头识别真实图片格式，不依赖扩展名
- 全屏启动，通过 `SDL_WINDOW_HIGH_PIXEL_DENSITY` 适配 Wayland 高 DPI 与分数缩放
- 打开图片时自动加载同目录下的全部受支持图片，并按自然序排序
- 后台预取前一张与后五张图片，提高连续浏览速度
- 自动、实际尺寸、适合屏幕宽度三种视图模式
- 鼠标拖动、滚轮缩放、旋转、水平/垂直翻转，以及图片边界限制
- 可选 yazi 集成：由 yazi 启动时，退出后通过 `ya pub-to` 通知 yazi 更新选中的文件
- 安装桌面入口和图标，可作为默认图片查看器

## 构建

依赖：C23 编译器、Meson、Ninja、SDL3、libpng、libturbojpeg、libjxl、libopenjp2、libtiff、libwebp、libnsgif、libavif、librsvg、cairo。HEIF/HEIC 优先使用 libheif，未安装时回退到 FFmpeg libav*。

```sh
meson setup build
meson compile -C build
```

运行：

```sh
./build/big-eye test/image.png
```

可选构建选项：

```sh
# 关闭 yazi 集成
meson setup build -Dyazi=disabled

# 不安装 desktop 文件与图标
meson setup build -Ddesktop=false

# 安装
meson install -C build
```

## 操作

| 按键 | 功能 |
|---|---|
| `q` / 鼠标中键 | 退出 |
| `j` / `n` | 下一张 |
| `k` / `p` | 上一张 |
| 回车 / 左键双击 / `w` | 在自动与适合屏幕宽度之间切换 |
| `a` | 在自动与实际尺寸之间切换 |
| 鼠标滚轮 / 小键盘 `+` `-` / `[` `]` | 放大、缩小 |
| 鼠标左键拖动 | 在图片大于屏幕时拖动 |
| 鼠标右键（左/右半屏） | 上一张 / 下一张 |
| `h` / `l` | 逆时针 / 顺时针旋转 90° |
| `-` / `\` | 垂直 / 水平翻转 |
| `Backspace` / `/` / `0` / 小键盘 `0` / `.` | 重置缩放和位置 |

## 许可证

本项目采用 GPL-3.0-or-later 开源许可，详见 [LICENSE](LICENSE)。
