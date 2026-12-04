# nbt-ssh：在 Mac 上 SSH 登录 NBT Evo 车机

[English](README.en.md)

NBT Evo 车机只提供 `ssh-dss` 主机密钥，macOS 自带的 OpenSSH 10 已经不支持它，所以直接用 `ssh` 连不上。
这套脚本在 Docker 里运行 OpenSSH 9.2，再用一个只监听本机的小转发器把连接接到车机。登录一次以后，其他脚本可以复用这个登录执行命令、传文件，不用再输密码。

| 文件 | 作用 |
|---|---|
| `nbt-ssh.sh` | 入口：探测车机地址、登录、保持后台会话 |
| `nbt-run.sh` | 复用登录执行命令。默认只允许只读命令 |
| `nbt-put.sh` / `nbt-get.sh` | 复用登录传文件到车机 / 从车机读文件 |
| `ssh-opts.sh` | 共用的 SSH 参数 |
| `nbtconf.py` | 读配置文件和密码（只用 Python 标准库） |
| `relay.py` | 转发器：只监听 `127.0.0.1`，局域网里的其他设备访问不到 |
| `Dockerfile` | 容器镜像（基于 `node:22-bookworm`） |
| `tests/` | 用假的 docker 测试整套脚本，不连车 |

运行时会生成 `state/`（车机主机密钥、会话信息）和 `logs/`（会话记录），这两个目录都不会提交进 git。

## 准备
1. 安装并打开 Docker Desktop。
2. 车机的 SSH 要先打开。有的车机 22 端口本来就开着；没开的话，用 [Bavarian SSH Client](https://ssh.bavarian-aa.uk/) 选 **Enable SSH**。这样打开的 SSH 是临时的，车机重启后就关了。
3. 用 ENET 线连接 OBD 口和 Mac。Mac 的有线网卡用 DHCP，大约一分钟后会拿到 `169.254.x.x` 地址。

## 登录
```bash
./nbt-ssh.sh --probe
```

```bash
./nbt-ssh.sh --scan
```

```bash
./nbt-ssh.sh --bg --node hu-jacinto
```

```bash
./nbt-ssh.sh --stop
```

- `--probe`：显示 Mac 的 ENET 地址，以及哪个车机地址在 22 端口应答。
- `--scan`：每个可连的地址登录一次，看它落在哪个节点（hu-jacinto / hu-omap）。
- `--bg --node hu-jacinto`：在后台登录到 hu-jacinto。本项目的安装脚本要求会话在这个节点上。
- `--stop`：断开后台会话。
- 不带参数运行 `./nbt-ssh.sh`：登录并直接进入车机的 shell。
- 车机有两个节点，各有自己的地址，地址也可能变，所以先 `--scan` 再用 `--node` 选；也可以用 `--host 地址` 直接指定。
- 第一次连接时会记住车机的主机密钥（`state/known_hosts`）。以后密钥变了会拒绝连接，防止连错设备。
- 重启 iDrive 或车机休眠后，后台会话会断开，再运行一次 `--bg` 即可。

## 密码
root 密码由你自己提供，本项目不包含。三种方式任选：

1. **每次手动输入**：直接运行 `./nbt-ssh.sh`，按提示输入。
2. **存进 macOS 钥匙串**：
   ```bash
   ./nbt-ssh.sh --save-password
   ```
   之后**你自己**运行 `./nbt-ssh.sh` 时会自动登录。删除用 `--forget-password`。想临时手动输入，用 `NBT_NO_KEYCHAIN=1 ./nbt-ssh.sh`。
3. **明文密码模式**（给自动化用，默认关闭），见下一节。

密码只写进一个权限 0700 的临时文件夹，通过 `SSH_ASKPASS` 交给容器里的 ssh，用完就删。它不会出现在终端输出、日志、错误信息、docker 或 ssh 的命令行和环境变量里。

## 明文密码模式
开启后，密码可以写在配置文件里，也可以从命令行或标准输入给出，登录时不再提示输入。

配置文件放在本目录，名字是下面任意一个，按这个顺序取第一个存在的：
`nbt-ssh.conf`、`nbt-ssh.env`、`nbt-ssh.json`、`nbt-ssh.toml`、`nbt-ssh.yaml`、`nbt-ssh.yml`。
也可以用 `--config 文件` 或环境变量 `NBT_CONFIG` 指定别的位置。

```yaml
# nbt-ssh.yaml
allow_plaintext_password: true
password: "这里填 SSH 密码"
```

| 配置项 | 说明 |
|---|---|
| `allow_plaintext_password` | `true` 开启；不写或 `false` 就是关闭（这时配置里的密码会被忽略） |
| `password` | 密码。含空格、引号、`$`、`#`、中文时加引号，按原样使用，不去首尾空格 |
| `host` / `port` / `user` | 一般不写：地址每次可能不同，不写就自动探测；端口默认 22，用户默认 root |
| `quiet` | `true` 时不显示提示 |

- 键名不分大小写，也可以加 `NBT_` 前缀。`.env`、JSON、TOML、YAML 四种格式都支持，只支持一层「键 值」。
- 命令行：`--allow-plaintext-password --password '密码'`，或 `--password-stdin` 从标准输入读。
- 密码来源的优先级：`--password-stdin` > `--password` > 配置文件 > 钥匙串。
- `--password` 的值会出现在进程列表里。不想这样，就用配置文件或 `--password-stdin`。
- 配置文件权限请设为 600。**写了密码的配置文件不要提交到任何仓库**：本项目的 `.gitignore` 已经排除了这些文件名。

返回值：`0` 成功，`1` 连接失败，`2` 配置缺失或写错，`5` 密码或用户名不对。

## 执行命令和传文件
需要先用 `nbt-ssh.sh` 登录：

```bash
./nbt-run.sh 'cat /etc/nbt_version.txt'
```

```bash
./nbt-put.sh 本地文件 /dev/shmem/文件名
```

```bash
./nbt-get.sh /dev/shmem/文件名 本地文件
```

- `nbt-run.sh` 默认**只允许只读命令**。`rm`、`mv`、`cp`、`mkdir`、`chmod`、`mount`、写文件的 `>`、`tee`、`dd`、`sed -i`、`kill`、`slay`、`reboot`、`OnOffDSICommander` 等都会被拒绝；要执行，必须加 `--write`。
- `nbt-put.sh` 默认只能写到 `/dev/shmem`（内存，重启就没了），写到别处要加 `--write`。它不覆盖已有文件，拒绝 macOS 的 `._*` 和 `.DS_Store`，传完会核对大小和校验和。
- 所有命令和输出都追加记录到 `logs/`。

这只是一层安全网，不是沙盒，拦不住所有改动。会修改车机的命令，执行前请自己确认清楚。

## 常见问题
| 现象 | 处理 |
|---|---|
| `Docker is not running` | 打开 Docker Desktop |
| `--probe` 没有 169.254 地址 | 检查网线和转换器，等一分钟，确认点火已开 |
| 22 端口没有应答 | iDrive 可能休眠了，或者 SSH 没打开（见「准备」第 2 步） |
| `REMOTE HOST IDENTIFICATION HAS CHANGED` | 换了车或车机被刷过才会出现。确认无误后，删掉 `state/known_hosts` 里对应的那一行 |
| `relay: cannot reach ...` | 看 `logs/relay.log`，车机地址可能不对 |

## 测试
```bash
python3 -I tests/test_nbtconf.py
```

```bash
bash tests/test_cli.sh
```

两套测试都用假的 docker 运行，不连车机，也不碰钥匙串。
