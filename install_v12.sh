#!/bin/sh
# 通过 ADB 把 v1.2 番茄钟覆盖安装到 SNOWSKY DISC。
# 用法：在 Git Bash 里执行  sh install_v12.sh
# 前提：设备已连接、已开启 ADB。

set -e
ADB="/c/Users/T2W/AppData/Local/Android/Sdk/platform-tools/adb.exe"
SRC="D:/WorkBuddyOutput/2026-12-20-19-35-40/pomodoro_final_v12/pomodoro_v1_0"
DST="/tmp/sdcard/apps/pomodoro_v1_0"

echo "== 检查设备 =="
MSYS_NO_PATHCONV=1 "$ADB" devices -l
echo

echo "== 创建目录 =="
MSYS_NO_PATHCONV=1 "$ADB" shell "mkdir -p $DST"
echo

echo "== 推送文件 =="
for f in pomodoro_v1_0 libdisc_hw.so.1 app.json icon.png; do
    echo "  -> $f"
    MSYS_NO_PATHCONV=1 "$ADB" push "$SRC/$f" "$DST/$f"
done
echo

echo "== 验证 =="
MSYS_NO_PATHCONV=1 "$ADB" shell "cd $DST && ls -l && echo '--- app.json ---' && cat app.json && echo && echo '--- --help ---' && ./pomodoro_v1_0 --help"
echo

echo "完成。接下来在设备屏幕上：文件浏览 -> apps/pomodoro_v1_0 -> 点 app.json 重新安装（更新记录），然后回主界面启动。"
echo "语言切换：进入应用 -> 设置 -> 点右下角「中文/EN」按钮。"
