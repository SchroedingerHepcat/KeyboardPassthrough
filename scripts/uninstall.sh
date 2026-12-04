#!/usr/bin/env bash
set -euo pipefail
command -v pacman >/dev/null
command -v sudo >/dev/null
if ! pacman -Q keypass >/dev/null 2>&1; then
    echo 'KeyPass is already absent.'
    exit 0
fi
sudo systemctl disable --now keypass.service
sudo pacman -R -- keypass
echo 'Configuration and custom udev rules were retained under /etc.'
