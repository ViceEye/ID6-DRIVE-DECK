# 第三方组件 / Third-party components

本项目自己的代码用 GPL-3.0-or-later 授权（[LICENSE](LICENSE)）。下面这些组件保留各自的许可证，许可证原文在各自的目录里。
Our own code is licensed under GPL-3.0-or-later ([LICENSE](LICENSE)). The components below keep their own licences; the full texts are in their folders.

| 组件 Component | 版本 Version | 许可证 Licence | 位置 Location | 用途 Used for |
|---|---|---|---|---|
| [RmlUi](https://github.com/mikke89/RmlUi) | 6.3 | MIT | 子模块 submodule `third_party/RmlUi/` | 界面布局和数据绑定，编进 `deck` / UI layout and data binding, built into `deck` |
| [FreeType](https://freetype.org/) | 2.14.3 (`VER-2-14-3`) | FreeType License (FTL) | 子模块 submodule `third_party/freetype/` | 字体光栅化，编进 `deck` / font rasterization, built into `deck` |
| [ID6 apps](https://github.com/inotbarnacle/ID6_apps_prerelease) | `60704f8`（v0.7.6） | MIT | 子模块 submodule `third_party/id6-apps/` | 插件头文件（入口插件）、MOST 诊断通道（编进 `deck-most`）、测试用的假 MOST / DME / plugin headers (entry plugin), the MOST diagnostic link (built into `deck-most`), fake MOST / DME for tests |
| [stb_image, stb_image_write](https://github.com/nothings/stb) | 2.34 / 1.19 | MIT 或公有领域 / MIT or public domain | `third_party/stb/` | PNG 读写，编进 `deck` / PNG input and output, built into `deck` |
| [Fusion Pixel Font](https://github.com/TakWolf/fusion-pixel-font) 12px proportional zh_hans | 2026.11.10 | SIL OFL 1.1（含 Ark Pixel、Cubic 11、Galmuri 的许可）/ SIL OFL 1.1 (with the Ark Pixel, Cubic 11 and Galmuri licences) | 子集 subset `ui-px/fonts/` | 界面字体 / UI font |

- 子模块钉在上面写的提交上，内容和上游完全一致。
  The submodules are pinned to the commits above and are unmodified upstream code.
- 字体子集 `ui-px/fonts/FusionPixel-Deck.ttf` 由 `tools/make_font_px.py` 从完整字体裁剪而来，许可证文件随字体一起分发，也会装到车上。完整字体不在仓库里，`scripts/fetch-font.sh` 按固定版本下载并校验 SHA-256，只有重新裁剪字体（`make font`）时才需要。
  The font subset `ui-px/fonts/FusionPixel-Deck.ttf` is cut from the full font by `tools/make_font_px.py`; its licence files travel with it, onto the car as well. The full font is not in the repository: `scripts/fetch-font.sh` downloads the pinned release and checks its SHA-256. Only re-cutting the font (`make font`) needs it.

## 不在仓库里的东西 / Not in this repository
编译和运行需要下面这些闭源组件，本仓库不包含、也不分发：
Building and running needs these proprietary parts, which this repository neither contains nor distributes:
- QNX Software Development Platform 6.5（交叉编译工具链的 Docker 镜像里有）/ (inside the cross-toolchain Docker image)；
- 车机上的宝马 HMI 框架库 `libAppFramework.A.so`、`libCoreFramework.A.so`，以及 QNX 系统库。由 `scripts/fetch-car-libs.sh` 从你自己的车上只读拷贝到 `car-libs/`，不进 git。
  The head unit's BMW HMI framework libraries and QNX system libraries, copied read-only from your own car into `car-libs/` by `scripts/fetch-car-libs.sh`, never committed.
