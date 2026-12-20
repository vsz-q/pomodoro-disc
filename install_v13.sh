#!/bin/sh
# 通过 ADB 把 v1.3 番茄钟覆盖安装到 SNOWSKY DISC。
# 用法：Git Bash 执行  sh install_v13.sh

set -e
ADB="/c/Users/T2W/AppData/Local/Android/Sdk/platform-tools/adb.exe"
SRC="D:/WorkBuddyOutput/2026-12-20-19-35-40/pomodoro_final_v13/pomodoro_v1_0"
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

echo "完成。接下来在设备屏幕上：文件浏览 -> apps/pomodoro_v1_0 -> 点 app.json 重新安装。"
echo "新功能：主界面「更多」里有 时长/语言/旋转/配色/背景透明度/专注记录/关于。"
echo "自定义背景：把 PNG 放到 $DST/bg.png，然后在「更多」里调背景透明度。"
