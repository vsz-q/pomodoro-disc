#!/bin/sh
set -eu

SCRIPT_DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
SDK_ROOT=${1:-${SDK_ROOT:-}}

if [ -z "$SDK_ROOT" ]; then
    echo "用法: SDK_ROOT=/path/to/snowsky_disc_third_party_application sh package.sh" >&2
    echo "  或: sh package.sh /path/to/snowsky_disc_third_party_application" >&2
    exit 2
fi

if [ ! -x "$SDK_ROOT/toolchain/bin/mips-linux-gnu-gcc" ]; then
    echo "SDK 工具链不存在或不可执行: $SDK_ROOT/toolchain/bin/mips-linux-gnu-gcc" >&2
    exit 1
fi
for required in \
    "$SDK_ROOT/lib/libdisc_hw.so.1" \
    "$SDK_ROOT/third_party/lvgl/lib/liblvgl.a" \
    "$SDK_ROOT/third_party/freetype/lib/libfreetype.a" \
    "$SDK_ROOT/third_party/tinyalsa/lib/libtinyalsa.so"; do
    if [ ! -e "$required" ]; then
        echo "缺少依赖: $required" >&2
        exit 1
    fi
done

TARGET_DIR="$SDK_ROOT/examples/pomodoro"
if [ "$SCRIPT_DIR" != "$TARGET_DIR" ]; then
    mkdir -p "$SDK_ROOT/examples"
    rm -rf "$TARGET_DIR"
    cp -a "$SCRIPT_DIR" "$TARGET_DIR"
fi

make -C "$TARGET_DIR" clean
make -C "$TARGET_DIR" package

PKG="$TARGET_DIR/build/tfcard/apps/pomodoro_v1_0"
for file in pomodoro_v1_0 libdisc_hw.so.1 app.json icon.png; do
    if [ ! -e "$PKG/$file" ]; then
        echo "打包产物缺失: $PKG/$file" >&2
        exit 1
    fi
done
chmod 755 "$PKG/pomodoro_v1_0" "$PKG/libdisc_hw.so.1"

echo "打包完成: $PKG"
echo "把 $TARGET_DIR/build/tfcard/apps/ 整个目录复制到 TF 卡根目录，"
echo "然后在设备文件浏览里打开 apps/pomodoro_v1_0/app.json 安装。"
