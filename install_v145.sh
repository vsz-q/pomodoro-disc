#!/bin/sh
# 通过 ADB 把 v1.4.5 番茄钟覆盖安装到 SNOWSKY DISC（正式版）
set -e
ADB="/c/Users/T2W/AppData/Local/Android/Sdk/platform-tools/adb.exe"
SRC="D:/WorkBuddyOutput/2026-12-20-19-35-40/pomodoro_final_v145/pomodoro_v1_0"
DST="/tmp/sdcard/apps/pomodoro_v1_0"

echo "== 检查设备 =="
MSYS_NO_PATHCONV=1 "$ADB" devices -l
echo "== 创建目录 =="
MSYS_NO_PATHCONV=1 "$ADB" shell "mkdir -p $DST"
echo "== 推送文件 =="
for f in pomodoro_v1_0 libdisc_hw.so.1 app.json icon.png; do
    echo "  -> $f"
    MSYS_NO_PATHCONV=1 "$ADB" push "$SRC/$f" "$DST/$f"
done
echo "== 验证 =="
MSYS_NO_PATHCONV=1 "$ADB" shell "cd $DST && ls -l && ./pomodoro_v1_0 --help"
echo
echo "完成。点 app.json 更新记录后测试。"
echo "本次正式版：返回按钮回归、时长行不再拥挤、动画开关、作者归位 v1.4.5 by qfc。"
