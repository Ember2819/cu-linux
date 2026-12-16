#!/bin/bash
set -euo pipefail

# Installs the latest Skyhand release on an Omarchy (Arch) machine:
#   curl -fsSL https://raw.githubusercontent.com/Ember2819/cu-linux/master/install.sh | bash
#
# Everything is in a function that runs only once the whole script has
# arrived, so a download cut short can't run half of it.
main() {
  local repo="Ember2819/cu-linux"
  local arch
  arch="$(uname -m)"

  if ! command -v pacman >/dev/null; then
    echo "Skyhand is an Arch package, and this machine has no pacman." >&2
    exit 1
  fi

  echo "Looking for the latest Skyhand release…"
  local url
  url="$(curl -fsSL "https://api.github.com/repos/$repo/releases/latest" \
    | grep -o "\"browser_download_url\": *\"[^\"]*skyhand-[^\"]*-$arch\.pkg\.tar\.zst\"" \
    | sed 's/.*"\(https[^"]*\)"$/\1/' | head -1 || true)"
  if [[ -z "$url" ]]; then
    echo "No Skyhand release for $arch, or GitHub didn't answer. Try again in a minute." >&2
    exit 1
  fi

  local directory package
  directory="$(mktemp -d)"
  trap 'rm -rf "$directory"' EXIT
  package="$directory/$(basename "$url")"
  echo "Downloading $(basename "$url")…"
  curl -fL --progress-bar "$url" -o "$package"

  # Run as `curl … | bash`, this script is pacman's standard input, so it
  # would read the script as the answer to "Proceed with installation?" and
  # give up. pacman asks at the terminal instead, or doesn't ask without one.
  echo "Installing it with pacman, which asks for your password…"
  if { : </dev/tty; } 2>/dev/null; then
    sudo pacman -U --needed "$package" </dev/tty
  else
    sudo pacman -U --needed --noconfirm "$package"
  fi

  if ! pacman -Q skyhand >/dev/null 2>&1; then
    echo "Skyhand wasn't installed." >&2
    exit 1
  fi
  echo
  echo "Skyhand $(pacman -Q skyhand | cut -d' ' -f2) is installed. Open it from the app launcher, or run: skyhand"
}

main "$@"
