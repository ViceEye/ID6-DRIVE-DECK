# nbt-ssh: SSH into an NBT Evo head unit from a Mac

[中文](README.md)

The NBT Evo head unit offers only an `ssh-dss` host key. The OpenSSH 10 that ships with macOS no longer supports it, so connecting directly with `ssh` fails.
These scripts run OpenSSH 9.2 in Docker, and use a small relay that listens only on the local machine to connect to the head unit. After you log in once, other scripts can reuse that login to run commands and transfer files without asking for the password again.

| File | Purpose |
|---|---|
| `nbt-ssh.sh` | Entry point: detects the head unit's address, logs in, keeps a background session |
| `nbt-run.sh` | Runs commands over the reused login. Only read-only commands are allowed by default |
| `nbt-put.sh` / `nbt-get.sh` | Over the reused login, send files to the head unit / read files from the head unit |
| `ssh-opts.sh` | Shared SSH options |
| `nbtconf.py` | Reads the config file and password (Python standard library only) |
| `relay.py` | Relay: listens only on `127.0.0.1`, so other devices on the LAN cannot reach it |
| `Dockerfile` | Container image (based on `node:22-bookworm`) |
| `tests/` | Tests the whole set of scripts with a fake docker, without connecting to a car |

At runtime, `state/` (the head unit's host key, session information) and `logs/` (session records) are created. Neither directory is committed to git.

## Preparation
1. Install and start Docker Desktop.
2. SSH on the head unit must be enabled first. On some head units port 22 is open by default; if not, use [Bavarian SSH Client](https://ssh.bavarian-aa.uk/) and choose **Enable SSH**. SSH enabled this way is temporary and is turned off when the head unit restarts.
3. Connect the OBD port to the Mac with an ENET cable. Set the Mac's wired network card to DHCP. After about a minute it gets a `169.254.x.x` address.

## Log in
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

- `--probe`: shows the Mac's ENET address and which head unit address answers on port 22.
- `--scan`: logs in once to each reachable address to see which node it lands on (hu-jacinto / hu-omap).
- `--bg --node hu-jacinto`: logs in to hu-jacinto in the background. The install script of this project requires the session to be on this node.
- `--stop`: disconnects the background session.
- Running `./nbt-ssh.sh` without arguments: logs in and goes straight into the head unit's shell.
- The head unit has two nodes, each with its own address, and the addresses may change. So run `--scan` first and then choose with `--node`. You can also give an address directly with `--host address`.
- On the first connection, the head unit's host key is remembered (`state/known_hosts`). If the key changes later, the connection is refused, to prevent connecting to the wrong device.
- After iDrive restarts or the head unit goes to sleep, the background session disconnects. Just run `--bg` again.

## Password
The root password is provided by you. This project does not include it. Choose any of three ways:

1. **Type it each time**: run `./nbt-ssh.sh` directly and enter it at the prompt.
2. **Store it in the macOS Keychain**:
   ```bash
   ./nbt-ssh.sh --save-password
   ```
   After that, when **you yourself** run `./nbt-ssh.sh`, it logs in automatically. Use `--forget-password` to remove it. To type it manually for one run, use `NBT_NO_KEYCHAIN=1 ./nbt-ssh.sh`.
3. **Plaintext password mode** (for automation, off by default), see the next section.

The password is written only to a temporary folder with permission 0700 and handed to the ssh in the container through `SSH_ASKPASS`, then deleted after use. It does not appear in terminal output, logs, error messages, or in the command lines and environment variables of docker or ssh.

## Plaintext password mode
When enabled, the password can be written in a config file, or given on the command line or through standard input, and login no longer prompts for it.

The config file goes in this directory. Its name is any one of the following; the first one that exists is used, in this order:
`nbt-ssh.conf`, `nbt-ssh.env`, `nbt-ssh.json`, `nbt-ssh.toml`, `nbt-ssh.yaml`, `nbt-ssh.yml`.
You can also give another location with `--config file` or the environment variable `NBT_CONFIG`.

```yaml
# nbt-ssh.yaml
allow_plaintext_password: true
password: "your SSH password here"
```

| Setting | Description |
|---|---|
| `allow_plaintext_password` | `true` turns it on; if missing or `false` it is off (the password in the config is then ignored) |
| `password` | The password. If it contains spaces, quotes, `$`, `#` or Chinese characters, put it in quotes. It is used as is, without trimming leading or trailing spaces |
| `host` / `port` / `user` | Usually left out: the address may differ each time, and if left out it is detected automatically; the port defaults to 22 and the user to root |
| `quiet` | When `true`, prompts are not shown |

- Key names are case-insensitive and may also have an `NBT_` prefix. The `.env`, JSON, TOML and YAML formats are all supported, with only one level of "key value".
- On the command line: `--allow-plaintext-password --password 'password'`, or `--password-stdin` to read from standard input.
- Priority of password sources: `--password-stdin` > `--password` > config file > Keychain.
- The value of `--password` shows up in the process list. If you do not want that, use the config file or `--password-stdin`.
- Set the config file permission to 600. **Do not commit a config file containing the password to any repository**: this project's `.gitignore` already excludes these file names.

Exit codes: `0` success, `1` connection failed, `2` config missing or wrong, `5` wrong password or user name.

## Run commands and transfer files
You need to log in with `nbt-ssh.sh` first:

```bash
./nbt-run.sh 'cat /etc/nbt_version.txt'
```

```bash
./nbt-put.sh local-file /dev/shmem/name
```

```bash
./nbt-get.sh /dev/shmem/name local-file
```

- `nbt-run.sh` **allows only read-only commands** by default. `rm`, `mv`, `cp`, `mkdir`, `chmod`, `mount`, `>` that writes files, `tee`, `dd`, `sed -i`, `kill`, `slay`, `reboot`, `OnOffDSICommander` and others are rejected. To run them, you must add `--write`.
- `nbt-put.sh` can by default only write to `/dev/shmem` (memory, gone after a restart). Writing elsewhere needs `--write`. It does not overwrite existing files, rejects macOS `._*` files and `.DS_Store`, and checks the size and checksum after the transfer.
- All commands and output are appended to `logs/`.

This is only a safety net, not a sandbox, and it cannot stop every change. Check commands that modify the head unit carefully before running them.

## Troubleshooting
| Symptom | What to do |
|---|---|
| `Docker is not running` | Open Docker Desktop |
| `--probe` shows no 169.254 address | Check the network cable and the adapter, wait a minute, and make sure the ignition is on |
| Port 22 does not answer | iDrive may be asleep, or SSH is not enabled (see step 2 of "Preparation") |
| `REMOTE HOST IDENTIFICATION HAS CHANGED` | This appears only if you changed cars or the head unit was reflashed. After you confirm this is expected, delete the matching line in `state/known_hosts` |
| `relay: cannot reach ...` | Check `logs/relay.log`; the head unit address may be wrong |

## Tests
```bash
python3 -I tests/test_nbtconf.py
```

```bash
bash tests/test_cli.sh
```

Both test suites run with a fake docker. They do not connect to the head unit and do not touch the Keychain.
