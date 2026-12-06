#!/bin/bash
DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

echo "=========================================================="
echo " 正在启动 QEMU ARM 虚拟机 (vexpress-a9)..."
echo " 提示: 退出 QEMU 请先按 [Ctrl + A]，松开后再按 [X]"
echo "=========================================================="

DTB_FILE="$DIR/vexpress-v2p-ca9-led.dtb"
if [ ! -f "$DTB_FILE" ]; then
    DTB_FILE="$DIR/vexpress-v2p-ca9-irq.dtb"
fi
if [ ! -f "$DTB_FILE" ]; then
    DTB_FILE="$DIR/vexpress-v2p-ca9-pinctrl.dtb"
fi
if [ ! -f "$DTB_FILE" ]; then
    DTB_FILE="$DIR/vexpress-v2p-ca9-custom.dtb"
fi
if [ ! -f "$DTB_FILE" ]; then
    DTB_FILE="$DIR/linux/arch/arm/boot/dts/arm/vexpress-v2p-ca9.dtb"
fi

qemu-system-arm \
    -M vexpress-a9 \
    -m 512M \
    -kernel "$DIR/linux/arch/arm/boot/zImage" \
    -dtb "$DTB_FILE" \
    -initrd "$DIR/initramfs.cpio.gz" \
    -append "console=ttyAMA0 rdinit=/sbin/init loglevel=7" \
    -nographic
