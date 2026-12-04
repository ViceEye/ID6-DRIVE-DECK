# ID6 Drive Deck

[English](README.en.md)

给宝马 NBT Evo（iDrive 6）车机用的仪表板。iDrive 的车辆菜单里会多出一个 **Drive Deck** 入口，打开后显示发动机、燃油、动态等实时数据，像素风界面，用中控旋钮操作。
数据通过车机自己的 MOST 诊断通道**只读**读取，不需要外接 OBD 设备。

![概览页](docs/images/overview.png)

> **注意**
> - 这是个人项目，与宝马无关。目前只在一台车上用过：2019 年 F36 420i（B48），NBT Evo 软件 R19144I，屏幕 1280×480。
> - 其他车型、软件版本、屏幕尺寸都没有测试过，诊断编号也可能不同。
> - 安装要在车机上运行程序、写入插件目录，风险自负。
> - 不改编码、不刷写；卸载只是把文件移到一边。

## 功能
- 五个页面：概览、发动机、燃油、动态、诊断。转动旋钮切换，按下看单项详情（最低、平均、最高和最近读数的柱状图）。
- 概览页 10 个位置可以换成别的数据。车速单位 km/h / mph 可以切换（OPTION → 设置）。
- 诊断页可以读故障码，只读、不清除。
- 读不到的数据显示 `--`。超过报警线的读数变红。冷车时温度显示为琥珀色。

![动态页](docs/images/dynamics.png)

## 组成
| 部分 | 位置 | 作用 |
|---|---|---|
| 入口插件 `F36Entry` | `entry/` | 装在 iDrive 里的 RHMI 插件：放菜单入口；页面打开或离开时显示 / 隐藏仪表窗口；把旋钮动作转成命令；启动和看护下面两个程序。自己不画任何东西 |
| 界面程序 `deck` | `src/`、`ui-px/` | RmlUi 界面，CPU 软件渲染，自己开一个 QNX Screen 窗口盖在 iDrive 上，只重画变化的区域。画面静止时 CPU 占用接近 0 |
| 读数程序 `deck-most` | `reader/` | 只读当前页面需要的信号，经 MOST 诊断通道读取，用 UDP 发给界面。页面离开后停止 |

三个程序通过本机 UDP 通信：42892 传命令，42897 传数据，42898 传「要读哪些信号」。

## 快速开始
RmlUi、FreeType 和 ID6 apps 以 git 子模块的形式钉在固定版本，克隆时要一起拿下来：

```bash
git clone --recursive https://github.com/ViceEye/ID6-DRIVE-DECK.git
```

已经克隆了但没带子模块的，在仓库里运行：

```bash
git submodule update --init
```

在 Mac 或 Linux 上编译、看效果，不需要车：

```bash
make test
```

```bash
make view
```

`make view` 需要 SDL2。用 ←/→ 模拟转动旋钮，回车是按下，Backspace 是 BACK，O 是 OPTION。

给车机编译和安装：
1. 先按 [docs/build.md](docs/build.md) 准备交叉编译环境，并从自己车上拷贝库文件。
2. 再按 [docs/install.md](docs/install.md) 一步一步装。

## 目录
| 路径 | 内容 |
|---|---|
| `src/` | 界面程序：`render/`（软件光栅化、增量重画）、`app/`（页面、数据、旋钮）、`platform/`（QNX Screen 窗口、LayerManager、崩溃保护） |
| `ui-px/` | 界面的 RML / RCSS 和像素字体子集 |
| `entry/` | 入口插件 |
| `reader/` | 读数程序 |
| `install/` | 安装脚本和它的假车机测试 |
| `nbt-ssh/` | 在 Mac 上登录车机的 SSH 工具，见 [nbt-ssh/README.md](nbt-ssh/README.md) |
| `scripts/` | 编译、打包、测试、获取车上库文件的脚本 |
| `tests/` | 界面的测试和截图哈希基准 |
| `tools/` | 模拟数据源、字体子集工具 |
| `third_party/` | 子模块 RmlUi、FreeType、ID6 apps，以及 stb 的两个头文件，见 [THIRD_PARTY.md](THIRD_PARTY.md) |

## 许可证
本项目用 [GPL-3.0-or-later](LICENSE) 授权。第三方组件各自的许可证见 [THIRD_PARTY.md](THIRD_PARTY.md)。

编译要用到的这些东西是闭源的，**不包含在本仓库里**，需要你自己准备：
- QNX 6.5 SDK（在交叉编译工具链的 Docker 镜像里）；
- 车机上的宝马 HMI 框架库，以及 QNX 系统库（从你自己的车上只读拷贝）。

BMW、iDrive 是宝马公司的商标。
