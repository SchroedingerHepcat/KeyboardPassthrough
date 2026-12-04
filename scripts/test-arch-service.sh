#!/usr/bin/env bash
set -euo pipefail
# Run only in the disposable VM created by ci-arch-vm.sh.
[[ -e /etc/keypass-ci-guest ]] || exit 2
exec >/var/log/keypass-ci.log 2>&1
trap 'systemctl --no-block poweroff' EXIT
trap 'echo KEYPASS_VM_RESULT=FAIL at line "$LINENO"; journalctl --no-pager --unit=keypass.service --lines=25' ERR
cd /root/keypass-fixture

printf '\n' | bash scripts/install.sh --enable /root/keypass.pkg.tar.zst
systemctl is-active --quiet keypass.service
keypass local
before=$(systemctl show keypass.service --property=InvocationID --value)
[[ $before && $before != 00000000000000000000000000000000 ]]

printf '\n# KeyPass lifecycle fixture\n' >>/etc/keypass/keypass.toml
sha256sum /etc/keypass/keypass.toml >/run/keypass-config.sha256
# Reinstall the same artifact to exercise the upgrade path on a live unit.
printf '\n' | bash scripts/install.sh /root/keypass.pkg.tar.zst
systemctl is-active --quiet keypass.service
after=$(systemctl show keypass.service --property=InvocationID --value)
[[ $after && $before != "$after" ]]
sha256sum --check /run/keypass-config.sha256
keypass local

printf '\n' | bash scripts/uninstall.sh
if systemctl is-active --quiet keypass.service || pacman -Q keypass; then
    exit 1
fi
sha256sum --check /run/keypass-config.sha256
echo KEYPASS_VM_RESULT=PASS
printf 'PASS\n' >/var/log/keypass-ci.result
