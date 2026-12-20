# 番茄钟 for SNOWSKY DISC

一个为飞傲 **SNOWSKY DISC** 第三方应用平台编写的番茄钟。纯应用层实现：LVGL 8 界面 + `disc_hw` 硬件库 + tinyalsa 提示音，不改固件、不依赖外部音频文件。

> 本项目基于 [GoldMinerFangFish/snowsky_disc_third_party_application](https://github.com/GoldMinerFangFish/snowsky_disc_third_party_application) 提供的第三方应用 SDK 开发。

## 功能（v1.3.0）

- **更多页**：主界面「更多」聚合了时长设置、语言、旋转、配色、背景、专注记录、关于，取代旧版单一设置页。
- **语言可切换**：「更多」页一键切换中文 / English，选择保存在 `/usr/data/fiio/pomodoro.conf`，重启保留。默认中文。
- **系统风格图标**：基于设备系统图标风格（圆角方形渐变 + 白色线性图形），4x 超采样抗锯齿，无锯齿。
- **应用名不带版本号**：显示名就是「番茄钟」，版本号（v1.3.0）与作者（qfc）放在「更多」页的关于里。
- **旋转选项**：「更多」页可在 180° / 90° 屏幕旋转之间切换。
- **4 套配色**：番茄红 / 森林绿 / 海洋蓝 / 紫罗兰，点击「配色」按钮循环切换。
- **背景图**：把 PNG/BMP 放到 `apps/pomodoro_v1_0/bg.png`，「更多」页可调背景透明度（0–255）。
- **专注记录**：每次完成专注自动写入 `records.csv`，「更多」页显示最近 7 条，并可导出到 TF 卡。
- **可调时长**：「更多」页用 `−` / `+` 调整专注、短休、长休时长（1–180 分钟）。
- **标准番茄工作法**：默认专注 25 分钟、短休 5 分钟、长休 15 分钟，每完成 4 轮进入长休。
- **合成提示音**：进程内生成 880 / 1109 / 1319 Hz 三音，走 DAC 的 `hw:0,3`，无需外部音频文件。
- **实体按键**：播放键启停（更多页中返回）、音量键调 DAC 衰减、电源键熄屏/亮屏（计时继续）。
- **安全的生命周期**：沿用官方示例验证过的顺序——后台线程初始化 DAC+PCM、界面先显示；退出时先关 PCM 再释放 DAC。

## 快速开始（安装到设备）

1. 到 [Releases](../../releases) 下载最新版的 `pomodoro_v1.3_TFcard.zip`。
2. 解压后把整个 `pomodoro_v1_0/` 文件夹复制到 TF 卡根目录的 `apps/` 下，即：

   ```text
   /tmp/sdcard/apps/pomodoro_v1_0/
   ├── pomodoro_v1_0      可执行程序
   ├── libdisc_hw.so.1    硬件库
   ├── app.json           应用清单
   ├── icon.png           应用图标
   └── bg.png             可选：自定义背景图
   ```

3. 插卡开机，在主界面进入「文件浏览」，打开 `apps/pomodoro_v1_0/`，点选 `app.json` 确认安装。
4. 返回主界面，滑到「番茄钟」点击启动；点界面上的「退出」返回原厂界面。
5. 升级安装：把新文件覆盖到同一路径，再点一次 `app.json` 即可更新记录。

> 如果从 Windows 复制后提示「请检查清单和可执行文件」，通常是执行位丢了。在设备串口/终端里修复：
>
> ```sh
> chmod 755 /tmp/sdcard/apps/pomodoro_v1_0/pomodoro_v1_0
> ```

## 使用方法

### 触摸操作

| 按钮 | 作用 |
| --- | --- |
| 开始 / 暂停 | 开始或暂停当前计时 |
| 重置 | 把当前段重置回初始时长 |
| 模式 | 在专注 / 短休 / 长休之间循环切换 |
| 更多 | 打开「更多」聚合页 |
| 退出 | 退出应用，恢复原厂界面 |

### 更多页

点「更多」进入，可滚动查看：

- **时长设置**：专注 / 短休 / 长休三行，用 `−` / `+` 按分钟调整（1–180）。
- **语言**：中文 / EN 切换。
- **旋转**：180° / 90° 切换。
- **配色**：4 套主题循环切换。
- **背景透明度**：`−` / `+` 调整（0 = 不用背景）。
- **专注记录**：最近 7 条记录（日期时间 + 分钟数）；「导出记录」生成 `focus_report.csv`。
- **关于**：版本号与作者 qfc。
- **返回**：回到主界面。

### 实体按键

| 按键 | 作用 |
| --- | --- |
| 播放键 | 开始 / 暂停（设置页中返回主界面） |
| 音量 + / − | 音量 ±10%（写入 DAC 衰减） |
| 电源键 | 熄屏 / 亮屏，计时不中断 |

### 命令行参数

主要用于上板调试：

```text
pomodoro_v1_0 [--no-audio | --audio-test] [--touch /dev/input/eventN]
              [--focus-min N] [--short-min N] [--long-min N]
pomodoro_v1_0 --help
```

- `--no-audio`：不初始化 DAC/PCM，只验证显示与触摸。
- `--audio-test`：初始化音频并立即播放一次提示音，用于验证音频链路。
- `--touch <path>`：显式指定触摸设备节点（默认按名称 `cst816t` 自动查找）。
- `--focus-min / --short-min / --long-min`：覆盖三种模式的时长。

## 从源码编译

### 准备 SDK

本项目**不包含** SDK 的头文件、预编译库、LVGL/FreeType 库和交叉工具链，需要先克隆官方 SDK：

```sh
git clone --depth 1 https://github.com/GoldMinerFangFish/snowsky_disc_third_party_application.git disc_sdk
```

把本仓库的 `pomodoro/` 目录放到 SDK 根目录的 `examples/pomodoro`：

```sh
cp -a pomodoro /path/to/disc_sdk/examples/pomodoro
```

### 方式一：GitHub Actions（推荐）

Fork 本仓库后，把 `pomodoro/` 放到 SDK（或直接复用本仓库的 workflow，它会自动克隆官方 SDK），push 到 `main` 分支即可自动编译。构建完成后在 Actions 运行页面下载 artifact `pomodoro_v1_0_tfcard`，解压即得可安装目录。

CI 在 `debian:buster` 容器中编译，因为 SDK 自带工具链来自 Debian buster，需要 `libisl.so.19` 等老版本运行库。

### 方式二：本地 Docker

工具链是 Linux x86_64 二进制，Windows 原生环境（Git Bash / MSYS2 / Cygwin）跑不了。有 Docker 时：

```sh
docker run --rm -v "$PWD:/work" -w /work \
  debian:buster bash -c '
    printf "deb [trusted=yes] http://archive.debian.org/debian buster main\n" > /etc/apt/sources.list
    printf "Acquire::Check-Valid-Until \"false\";\n" > /etc/apt/apt.conf.d/99no-check
    apt-get update
    apt-get install -y make libisl19 libmpc3 libmpfr6 libgmp10
    make -C sdk/examples/pomodoro clean package
  '
```

产物在 `sdk/examples/pomodoro/build/tfcard/apps/pomodoro_v1_0/`。

### 方式三：WSL2

按 SDK README 的说明安装 Ubuntu 并 `apt install make`，注意 SDK 要放在 WSL 自己的文件系统里（如 `~/disc_sdk`），不要放 `/mnt/c`：

```sh
sudo apt install -y make libisl19 libmpc3 libmpfr6 libgmp10
make -C ~/disc_sdk/examples/pomodoro clean package
```

### 校验产物

```sh
file build/pomodoro_v1_0          # 应显示 MIPS32 rel2
toolchain/bin/mips-linux-gnu-readelf -V build/pomodoro_v1_0 | grep GLIBC
```

`readelf` 输出里不应出现高于设备固件的 glibc 版本（当前工具链最高 `GLIBC_2.28`，设备固件为 2.29）。

## 目录结构

```text
pomodoro/
├── main.c        状态机、LVGL 界面、触摸/实体按键、生命周期
├── audio.c        DAC 会话、PCM、提示音合成与音量
├── audio.h
├── version.h     版本号（POMODORO_VERSION）
├── Makefile      复用 SDK 工具链与预编译依赖
├── app.json      应用清单
└── package.sh    本地一键复制、编译、打包脚本
```

## 技术实现要点

- **音频会话顺序**：先 `disc_hw_audio_open`，再打开 PCM；切采样率时关旧 PCM → `set_rate` → 重开 PCM；退出时先关 PCM 再 `disc_hw_audio_close`。库返回负 errno。
- **提示音**：`calloc` 一段 48 kHz / 双声道 `S32_LE` 的 PCM 数据，正弦波 × 半正弦包络，`pcm_writei` 循环写完，`pcm_stop` 收尾。注意 SDK 自带的 tinyalsa 1.1.1 **没有 `pcm_drain`**。
- **触摸**：`lv_drivers` 的 `evdev` 驱动；默认扫描 `/dev/input/event*` 并按设备名 `cst816t` 匹配。
- **显示**：`fbdev` 驱动，360×360、32 位、双缓冲、180° 旋转；退出时恢复原厂 framebuffer。

## 兼容性与限制

- 已按双 CS43131 机型的 SNOWSKY DISC 与官方 SDK 验证；其他机型需自行确认外设差异。
- 第三方应用启动时会停掉原厂播放、Wi-Fi 和蓝牙服务；退出后由固件恢复原厂进程。
- 应用以系统权限运行，请只安装可信来源的程序。

## 许可

本项目源码采用 [MIT License](LICENSE)。

本项目使用的第三方组件各自遵守其许可：LVGL（MIT）、lv_drivers（MIT）、FreeType（FTL 或 GPLv2）、tinyalsa（BSD）、GCC/binutils/glibc（GPL/LGPL）。`libdisc_hw.so.1` 由 SDK 以二进制形式提供，不提供源码。详见官方 SDK 仓库的许可说明。
