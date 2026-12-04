# 安装到车机

[English](install.en.md)

## 安装前先看
- **只在一台车上用过**：2019 年 F36 420i，NBT Evo 软件 R19144I，屏幕 1280×480。别的车请先做第 4 步的内存试跑，不要直接安装。
- 安装脚本只写这几个地方，别处一概不碰：
  - `/var/opt/hmi/data/ID5/Plugins/F36Entry`
  - `/var/opt/hmi/data/ID5/F36DeckUI`
  - `/var/opt/hmi/data/ID5/PluginStaging/`
  - 内存盘 `/dev/shmem`
- 不改编码、不刷写、不挂载系统分区。旧版本和卸载的文件都**移到** `PluginStaging/`，不删除。
- 会改动车机或在车上运行程序的步骤，不加 `--confirmed` 就不执行，只打印说明。先看清楚，再加 `--confirmed` 重新运行。
- 读数程序和 BoostDeck、WarmDeck 这类插件共用车机的 MOST 诊断通道。一起开着时，各自都会变慢。
- 重启 iDrive（`install.sh restart`）会让 hu-omap 整机重启，SSH 会断开。

## 1. 准备安装包
按 [build.md](build.md) 编译，然后：

```bash
make all
```

得到 `dist/`，里面有 `F36Entry/`、`F36DeckUI/` 和 `SHA256SUMS`。车速单位由 `local.env` 里的 `SPEED_UNIT` 决定，装好后也可以在设置里切换。

## 2. 连接车机
1. 停好车，打开点火或让 iDrive 保持唤醒，最好接上电瓶充电器。
2. 用 ENET 线连接 OBD 口和电脑。电脑的有线网卡用 DHCP，大约一分钟后会拿到 `169.254.x.x` 地址。
3. **打开 SSH**：车机的 SSH 没开时，用 [Bavarian SSH Client](https://ssh.bavarian-aa.uk/) 选 **Enable SSH**。这样打开的 SSH 是临时的，车机重启后就关了。有的车机 22 端口本来就一直开着，可以跳过这一步。
4. **登录**：macOS 自带的 ssh 已经不支持车机只认的 `ssh-dss` 主机密钥，所以用 `nbt-ssh/` 登录（在 Docker 里运行 OpenSSH 9），详见 [nbt-ssh/README.md](../nbt-ssh/README.md)。安装脚本要求会话落在 hu-jacinto 节点上：

```bash
nbt-ssh/nbt-ssh.sh --bg --node hu-jacinto
```

root 密码由你自己输入，本项目不提供。

## 3. 只读检查

```bash
install/install.sh check
```

它会显示这些信息，只读，不改任何东西：
- 会话在哪个节点；
- 安装包和 `SHA256SUMS` 是否一致；
- 可用空间和内存；
- 已装的插件；
- 屏幕和 LayerManager 是否存在；
- 是否已有本项目的程序在运行。

## 4. 在内存里试跑（建议，什么都不安装）
文件放在 hu-omap 的 `/dev/shmem`（内存），车机重启就没了。一步一步来，每一步都要加 `--confirmed`：

| 命令 | 做什么 |
|---|---|
| `install/install.sh ram-put --confirmed` | 把程序和界面文件拷进内存，读回来比对 |
| `install/install.sh ram-test --confirmed` | 在车机上跑绘图测试（不开窗口、不读总线） |
| `install/install.sh ram-idle --confirmed` | 不开窗口运行界面 3 × 20 秒（没数据 / 数据不变 / 数据在变），打印 CPU 占用 |
| `install/install.sh ram-read 30 --confirmed` | 单独运行读数程序 30 秒，只读 MOST，打印读数 |
| `install/install.sh ram-screen 15 --confirmed` | **开窗口** 15 秒，用模拟的行车数据，结束后自动撤下窗口；看看画面位置对不对 |
| `install/install.sh ram-clean --confirmed` | 清掉两个节点内存里的这些文件 |

## 5. 安装

```bash
install/install.sh stage --confirmed
```

```bash
install/install.sh install --confirmed
```

```bash
install/install.sh restart --confirmed
```

- `stage`：把安装包放进 hu-jacinto 的内存。
- `install`：先拷到 `PluginStaging/`，读回来和 `SHA256SUMS` 比对；一致才移到正式位置。已有的旧版本先移到 `PluginStaging/*.prev-<时间>`。
- `restart`：重启 iDrive，它只在启动时加载插件。hu-omap 会整机重启，大约一分钟后再登录。如果 SSH 是用 Bavarian SSH Client 临时打开的，要重新打开一次。

## 6. 使用
- 在 iDrive 的车辆菜单里选 **Drive Deck**。
- 转动旋钮：在页面标签和数据之间移动。
- 按下：打开单项详情。
- BACK：返回；在最外层按 BACK 回到菜单。
- OPTION → **Settings**：换概览页上的数据、切换 km/h / mph、恢复默认。

离开这个页面后，仪表窗口会隐藏，读数程序在 3 秒后停止。

## 看日志

```bash
install/install.sh log
```

显示这些内容，只读：
- 入口插件日志 `/var/opt/hmi/data/ID5/F36Entry.log`；
- 界面日志 `/dev/shmem/f36deck.log`；
- 占用的端口；
- 进程的 CPU 时间；
- 有没有新的崩溃转储。

## 卸载

```bash
install/install.sh uninstall --confirmed
```

```bash
install/install.sh restart --confirmed
```

`Plugins/F36Entry` 和 `F36DeckUI` 被移到 `PluginStaging/*.removed-<时间>`，没有删除。确认不要了，再自己删掉。

## 常见问题
| 现象 | 处理 |
|---|---|
| 菜单里没有 Drive Deck | 看 `install.sh log` 里的入口插件日志有没有 `activate -> 1` 和 `onInit`。检查 Etch 编号 108 有没有被别的插件占用（`scripts/fetch-car-libs.sh` 会列出来） |
| 页面打开了但没有画面 | 看界面日志。屏幕尺寸不是 1280×480 的车机没有测试过 |
| 仪表窗口一直盖在 iDrive 上 | 界面程序 3 秒收不到入口插件的命令就会自己隐藏；界面程序退出时，入口插件也会撤下窗口。还不行就卸载后重启 |
| 读数一直是 `--` | 读数程序和别的插件在抢 MOST 通道，或者你的车用的诊断编号不一样。可以用 `ram-read` 单独看读数 |
| 安装时提示 `DIFFERENT` | 读回的文件和安装包不一致，文件会留在 `PluginStaging/`，不会装上去。重新 `ram-clean`、`stage`、`install` |
| `Expected the session on hu-jacinto` | 用 `nbt-ssh/nbt-ssh.sh --bg --node hu-jacinto` 重新登录 |
