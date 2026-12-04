#!/usr/bin/env bash
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
package=$(realpath -- "${1:?Specify the built Arch package}")
[[ -f $package ]]
for tool in docker qemu-system-x86_64 mke2fs debugfs sudo; do command -v "$tool" >/dev/null; done

work=$(mktemp -d)
container=
cleanup() {
    if [[ $container ]]; then docker rm -f "$container" >/dev/null; fi
    sudo rm -rf -- "$work"
}
trap cleanup EXIT
stage=provision
report_failure() {
    local details=
    if [[ $stage == console ]]; then
        details=$(tail -30 "$work/console.log"; tail -40 "$work/guest.log"; cat "$work/debugfs.err")
    elif [[ -f $work/$stage.log ]]; then
        details=$(tr -d '\r' <"$work/$stage.log" |
            awk '/KEYPASS_VM_RESULT|error:|Error:|Failed|failed|panic|No such|not found|reboot:/ { print }' |
            tail -8)
    fi
    details=${details//$'\r'/}
    details=${details//%/%25}
    details=${details//$'\n'/%0A}
    printf '::error title=Arch VM %s::%s\n' "$stage" "${details:-See the VM job log}"
}
trap report_failure ERR
mkdir "$work/root"
image='archlinux@sha256:25f10772416c8021a1a6bbdc2598c76b71645cc405335b52c02d13bdf37059a3'
container=$(docker create -i "$image" bash -se)
docker start -ai "$container" <<'PROVISION' 2>&1 | tee "$work/provision.log"
pacman -Syu --noconfirm --needed linux sudo libevdev python systemd-libs tomlplusplus
shopt -s nullglob
kernels=(/usr/lib/modules/*/vmlinuz)
(( ${#kernels[@]} == 1 ))
kernel_dir=${kernels[0]%/vmlinuz}
cp "${kernels[0]}" /boot/keypass-vmlinuz
cat >/tmp/keypass-mkinitcpio.conf <<'INITRAMFS'
MODULES=(virtio_pci virtio_blk ext4)
BINARIES=()
FILES=()
HOOKS=(base udev block filesystems)
INITRAMFS
mkinitcpio -c /tmp/keypass-mkinitcpio.conf -k "${kernel_dir##*/}" -g /boot/keypass-initramfs.img
rm -f /var/cache/pacman/pkg/*
systemd-machine-id-setup
touch /etc/keypass-ci-guest
PROVISION
stage=prepare-disk
docker export "$container" | sudo tar -xf - -C "$work/root"
docker cp "$container:/boot/keypass-vmlinuz" "$work/vmlinuz"
docker cp "$container:/boot/keypass-initramfs.img" "$work/initramfs"

guest="$work/root"
sudo install -D -m 0600 "$package" "$guest/root/keypass.pkg.tar.zst"
for file in scripts/install.sh scripts/uninstall.sh scripts/test-arch-service.sh config/keypass.toml; do
    sudo install -D -m 0644 "$root/$file" "$guest/root/keypass-fixture/$file"
done
cat <<'UNIT' | sudo tee "$guest/etc/systemd/system/keypass-ci.service" >/dev/null
[Unit]
Description=KeyPass installed-service lifecycle test
After=basic.target

[Service]
Type=oneshot
ExecStart=/usr/bin/bash /root/keypass-fixture/scripts/test-arch-service.sh
StandardOutput=tty
StandardError=inherit
TTYPath=/dev/ttyS0

[Install]
WantedBy=multi-user.target
UNIT
sudo systemctl --root "$guest" enable keypass-ci.service
truncate -s 4G "$work/disk.ext4"
sudo mke2fs -q -t ext4 -F -d "$guest" "$work/disk.ext4"
accelerator=tcg
if [[ -w /dev/kvm ]]; then accelerator=kvm; fi
stage=console
vm_status=0
timeout 240 qemu-system-x86_64 -accel "$accelerator" -m 1536 -smp 2 -display none -monitor none -serial stdio -no-reboot -nic none -kernel "$work/vmlinuz" -initrd "$work/initramfs" -drive "file=$work/disk.ext4,format=raw,if=virtio" -append 'root=/dev/vda rw console=ttyS0 systemd.show_status=1 systemd.log_color=0' |
    tee "$work/console.log" || vm_status=$?
printf 'KEYPASS_VM_RESULT=QEMU exit %d\n' "$vm_status" | tee -a "$work/console.log"
# The stopped guest's result is a known file. Skip allocation bitmaps, which
# older host e2fsprogs can reject after the guest kernel updates the disk.
sudo debugfs -c -R 'cat /var/log/keypass-ci.log' "$work/disk.ext4" 2>&1 | tee "$work/guest.log"
result=$(sudo debugfs -c -R 'cat /var/log/keypass-ci.result' "$work/disk.ext4" 2>"$work/debugfs.err")
if [[ $result != PASS || $vm_status != 0 ]]; then
    report_failure
    exit 1
fi
