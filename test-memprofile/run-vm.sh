#!/bin/bash
# Usage: run-vm.sh <outdir> <ram_MiB> <expected_tier> [cpus] [extra kernel args]
# Boots the test image with little RAM; the VM runs vm-inside.sh and powers off.
# -snapshot: the image is never modified.
OUT="$(realpath "${1:?outdir}")"; RAM="${2:?ram}"; TIER="${3:?tier}"; CPUS="${4:-2}"; shift 4 2>/dev/null
timeout 600 qemu-system-x86_64 -enable-kvm -cpu host -m "$RAM" -smp "$CPUS" -nographic -no-reboot \
  -kernel "$OUT/vmlinuz" -initrd "$OUT/initramfs.img" \
  -append "root=/dev/vda rw console=ttyS0 systemd.show_status=0 systemd.firstboot=0 pulsar.expect=$TIER $*" \
  -drive file="$OUT/root.img",if=virtio,format=raw,snapshot=on
