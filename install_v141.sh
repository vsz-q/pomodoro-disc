#!/bin/sh
# 通过 ADB 把 v1.4.1 番茄钟覆盖安装到 SNOWSKY DISC（测试版）
# 用法：Git Bash 执行  sh install_v141.sh

set -e
ADB="/c/Users/T2W/AppData/Local/Android/Sdk/platform-tools/adb.exe"
SRC="D:/WorkBuddyOutput/2026-12-20-19-35-40/pomodoro_final_v141/pomodoro_v1_0"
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
MSYS_NO_PATHCONV=1 "$ADB" shell "cd $DST && ls -l && ./pomodoro_v1_0 --help"
echo

echo "完成。在设备屏幕上点 app.json 更新记录后即可测试。"
echo "本次修复：返回按钮移到底部中间、导出空记录也生成CSV、加入动画。"
