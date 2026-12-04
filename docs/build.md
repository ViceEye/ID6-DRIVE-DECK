# 编译

[English](build.en.md)

在 Mac（Apple Silicon 或 Intel）或 Linux 上编译。车机上的程序在 Docker 里交叉编译。

## 需要准备什么
| 用途 | 需要 |
|---|---|
| 第三方源码 | `git submodule update --init`（RmlUi、FreeType、ID6 apps，钉在固定提交） |
| 本机编译和测试 | CMake 3.16 以上、Ninja、支持 C++17 的编译器、Python 3 |
| `make view`（窗口预览） | SDL2（Mac：`brew install sdl2`） |
| 重新生成字体、入口插件的资源 | Python 包 Pillow 和 fontTools：`python3 -m venv .venv && .venv/bin/pip install -r requirements.txt` |
| 改代码后排版（`make format`） | clang-format 和 Black，固定版本：`.venv/bin/pip install -r requirements-dev.txt` |
| 给车机编译 | Docker，以及两个 QNX 6.5 交叉编译镜像（见下文） |
| 给车机编译 | 从你自己车上拷贝的库文件（见下文） |

### QNX 交叉编译镜像
用 [luka-dev/qnx65-armv7-toolchain](https://github.com/luka-dev/qnx65-armv7-toolchain) 自己构建两个镜像：

```bash
./host-scripts/qnx-run.sh build 8.5
```

```bash
./host-scripts/qnx-run.sh build 4.9
```

- 在那个仓库的目录里运行。
- 得到 `qnx65-armv7-toolchain:8.5` 和 `qnx65-armv7-toolchain:4.9` 两个镜像。界面程序用 GCC 8.5（C++17），入口插件和读数程序用 GCC 4.9，入口插件要和车机的 C++ 运行库兼容。
- 镜像里带有 QNX 6.5 SDK，它是闭源的。本仓库不提供，也不分发用它编出来的镜像。

### 车上的库文件
入口插件要链接车机上的宝马 HMI 框架库。编完后还要拿车上的 libc、libm、libsocket、libstdc++ 核对：程序用到的每个符号车上都得有。
这些库只从你自己的车上只读拷贝，放在 `car-libs/`，这个目录不会提交进 git。

1. 先按 [install.md](install.md) 第 2 步登录车机。
2. 运行：

```bash
scripts/fetch-car-libs.sh
```

- 它在车机上只执行 `uname`、`test`、`ls`、`cat`，不改任何东西。
- 它会告诉你框架库是不是本项目测试过的那个版本。
- 它还会列出车上已装插件的 Etch 连接器编号。入口插件用 108，不能和别的插件冲突。

## 设置
把 `local.env.example` 复制成 `local.env` 再按需修改，这个文件不会提交。常用的几项：

| 设置 | 默认值 | 说明 |
|---|---|---|
| `CAR_LIBS` | `car-libs` | 车上库文件的位置 |
| `QNX_IMAGE` / `QNX_IMAGE_49` | `qnx65-armv7-toolchain:8.5` / `:4.9` | 交叉编译镜像 |
| `PYTHON` | `.venv/bin/python`，没有就用 `python3` | 装了 Pillow、fontTools 的 Python |
| `SPEED_UNIT` | `kmh` | 车机上启动时的车速单位，`kmh` 或 `mph` |

环境变量的优先级高于 `local.env`。相对路径按仓库根目录算。

## 常用命令
| 命令 | 做什么 |
|---|---|
| `make host` | 编译本机版本到 `build/host/` |
| `make test` | 跑本机能跑的全部测试，不需要车和 Docker 镜像 |
| `make view` | 打开窗口，用模拟的行车数据预览 |
| `make snapshots` | 把每个页面画成 `build/shots/*.png`，并和 `tests/golden/snapshots.txt` 对比 |
| `make qnx` | 交叉编译界面程序 |
| `make reader` | 交叉编译读数程序 |
| `make entry` | 编译入口插件 |
| `make package` | 打包到 `dist/`，安装脚本用的就是它 |
| `make all` | test + qnx + reader + entry + package |
| `make format` | 按统一格式排版 C/C++（clang-format）和 Python（Black），见下文「代码格式」 |
| `make font` | 改了界面文字后重新生成字体子集。需要完整字体，先运行 `scripts/fetch-font.sh` 下载（约 49 MB，校验 SHA-256） |
| `make sim` | 在 QEMU 里运行的 QNX 6.5 上跑测试和截图（可选，见下文） |

交叉编译完，脚本会拿车上的库核对每个导入符号，缺一个就报错停下。
`make package` 发现源码比编出来的程序新，会拒绝打包，避免把旧程序装上车。

## 代码格式
C/C++ 的格式写在 `.clang-format`，Python 的写在 `pyproject.toml`（Black）。两个工具的版本钉在 `requirements-dev.txt`，同一版本排出来的结果完全一样。

- 改完代码运行 `make format`。只检查、不改文件：`scripts/format.sh --check`。
- 用 VS Code 的话，打开仓库时按提示装推荐的插件「C/C++」（微软）和「Black Formatter」。`.vscode/settings.json` 已经让它们用 `.venv` 里的同一版本工具，保存时自动排版。
- 需要按列对齐的表格（比如 `reader/deck_most.c` 的请求表）用 `clang-format off` / `clang-format on` 注释包起来，格式化时不动。

## 测试
`make test` 包括：
- 光栅化覆盖测试；
- 300 步随机操作下，增量重画和全屏重画逐像素一致；
- 画面静止时不唤醒、不重画；
- 每个页面的截图哈希和基准一致；
- LayerManager 处理（对着假的 `LayerManagerControl`）；
- 控制端口；
- 入口插件的判断逻辑；
- 读数程序（对着 ID6 apps 的假 MOST 通道和假 DME）；
- 界面 + 读数 + 假 DME 联调；
- 安装脚本（对着假车机）；
- SSH 工具（对着假 docker）。

改了界面以后，截图哈希会不一致。先打开 `build/shots/` 里的 PNG 确认画面是你想要的，再运行下面的命令更新基准：

```bash
scripts/check-snapshots.sh --update
```

## 在 QEMU 里跑 QNX（可选）
`make sim` 在 QEMU 模拟的 QNX 6.5（Cortex-A15）上运行交叉编译出来的程序：跑 `deck-tests`、三种情况下的 CPU 测试，再画截图，并和 Mac 上的截图哈希比较。不需要车。
需要在 `local.env` 里设置：
- `QEMU_BIN`：qemu-system-arm；
- `QNX_QEMU_BOOT`：工具链仓库的 `tests/qemu` 目录。

模拟器比真机慢很多，CPU 百分比不能当真。能参考的是「醒几次、画几帧、静止时是不是 0」。
