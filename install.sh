#!/bin/bash
set -euo pipefail

# Installs the latest Skyhand release on an Omarchy (Arch) machine:
#   curl -fsSL https://raw.githubusercontent.com/Ember2819/cu-linux/master/install.sh | bash
repo="Ember2819/cu-linux"
arch="$(uname -m)"
url="$(curl -fsSL "https://api.github.com/repos/$repo/releases/latest" \
  | grep -o "\"browser_download_url\": *\"[^\"]*skyhand-[^\"]*-$arch\.pkg\.tar\.zst\"" \
  | sed 's/.*"\(https[^"]*\)"$/\1/' | head -1)"
if [[ -z "$url" ]]; then
  echo "No Skyhand release for $arch yet." >&2
  exit 1
fi
package="$(mktemp -d)/$(basename "$url")"
echo "Downloading $(basename "$url")…"
curl -fL --progress-bar "$url" -o "$package"
sudo pacman -U --needed "$package"
echo
echo "Skyhand is installed. Open it from the app launcher, or run: skyhand"
