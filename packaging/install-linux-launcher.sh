#!/bin/sh
# Adds GP-100 Firmware Builder to the application menu with its icon. Run it once from the unpacked folder.
dir="$(cd "$(dirname "$0")" && pwd)"
mkdir -p "$HOME/.local/share/applications"
cat > "$HOME/.local/share/applications/GP100FirmwareBuilder.desktop" <<EOF
[Desktop Entry]
Type=Application
Name=GP-100 Firmware Builder
Exec=$dir/GP100FirmwareBuilder
Icon=$dir/gp100.png
Categories=AudioVideo;Audio;
Terminal=false
EOF
echo "Added to the application menu."
