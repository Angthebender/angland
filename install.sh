#!/usr/bin/env bash
# Builds Angland and installs it for the current user into ~/.local. Needs no root.
# Usage: ./install.sh [--prefix DIR] [--uninstall]
set -euo pipefail
cd "$(dirname "$(readlink -f "$0")")"

prefix=$HOME/.local; uninstall=
while (($#)); do
  case $1 in
    --prefix) prefix=$(realpath -m "${2:?--prefix needs a folder}"); shift ;;
    --uninstall) uninstall=1 ;;
    *) sed -n '2,3s/^# //p' "$0"; [[ $1 == -h || $1 == --help ]] && exit 0 || exit 2 ;;
  esac
  shift
done
build=build/install

if [[ $uninstall ]]; then
  [[ -f $build/install_manifest.txt ]] || { echo "Nothing to remove: $build/install_manifest.txt is missing." >&2; exit 1; }
  "$(sed -n '\|/bin/angland$|p' "$build/install_manifest.txt")" quit 2>/dev/null || true
  systemctl --user disable angland 2>/dev/null || true
  while read -r file || [[ $file ]]; do rm -f -- "$file"; done <"$build/install_manifest.txt"
  rm "$build/install_manifest.txt"
  echo "Angland is removed. Your settings are still in ${XDG_CONFIG_HOME:-~/.config}/angland."
  exit
fi

if command -v pacman >/dev/null; then
  packages=(base-devel cmake ninja wayland libglvnd vulkan-headers vulkan-icd-loader pipewire freetype2 harfbuzz fontconfig
    libxkbcommon systemd-libs dbus curl libutf8proc qt6-base qt6-declarative qt6-wayland inter-font)
  mapfile -t missing < <(pacman -T "${packages[@]}" || true)
  if ((${#missing[@]})); then
    echo "Some packages are missing. Install them, then run this again:"
    echo "  sudo pacman -S --needed ${missing[*]}"
    exit 1
  fi
else
  echo "Not Arch Linux: make sure the packages listed in README.md are installed."
fi

cmake --preset release-gcc -B "$build" -DCMAKE_INSTALL_PREFIX="$prefix" >/dev/null
cmake --build "$build"
cmake --install "$build" >/dev/null

echo
echo "Angland is installed. Start it with:  angland"
[[ :$PATH: == *":$prefix/bin:"* ]] || echo "Add $prefix/bin to your PATH first, or run $prefix/bin/angland"
echo "Start it at login:  systemctl --user enable --now angland"
