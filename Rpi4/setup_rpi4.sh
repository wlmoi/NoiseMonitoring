#!/usr/bin/env bash
# SONOMETRI V7 — One-Command Raspberry Pi 4 Installer (Bookworm / Bullseye 64-bit)
# Usage: sudo bash setup_rpi4.sh

set -euo pipefail

if [ "$(id -u)" -ne 0 ]; then
  echo "Please run as root: sudo bash setup_rpi4.sh"
  exit 1
fi

INSTALL_DIR="$(cd "$(dirname "$0")" && pwd)"
RUN_USER="${SUDO_USER:-pi}"

echo "============================================================"
echo " SONOMETRI V7 — Raspberry Pi 4 Node Setup (sonometri-rpi4-01)"
echo "============================================================"

echo "[1/5] Installing OS packages (NumPy, SciPy, ALSA, I2C, SMBus)..."
apt-get update -qq
apt-get install -y -qq python3 python3-numpy python3-scipy python3-smbus alsa-utils i2c-tools network-manager

echo "[2/5] Enabling Hardware I2S (INMP441) & I2C1 (OLED SH1106)..."
BOOT_CFG="/boot/firmware/config.txt"
[ -f "$BOOT_CFG" ] || BOOT_CFG="/boot/config.txt"

add_cfg_line() {
  local line="$1"
  if ! grep -qE "^[[:space:]]*${line}" "$BOOT_CFG"; then
    echo "$line" >> "$BOOT_CFG"
    echo "  + Added '$line' to $BOOT_CFG"
  fi
}

add_cfg_line "dtparam=i2s=on"
add_cfg_line "dtoverlay=googlevoicehat-soundcard"
add_cfg_line "dtparam=i2c_arm=on"
add_cfg_line "dtparam=i2c_arm_baudrate=400000"

grep -q "^i2c-dev" /etc/modules || echo "i2c-dev" >> /etc/modules
usermod -aG audio,i2c,netdev "$RUN_USER" 2>/dev/null || true

echo "[3/5] Running IEC 61672-1 1 kHz 94.0 dB SPL DSP Self-Test..."
python3 "$INSTALL_DIR/sonometri_node.py" --selftest

echo "[4/5] Installing systemd service (sonometri-rpi4.service)..."
cat > /etc/systemd/system/sonometri-rpi4.service <<EOF
[Unit]
Description=SONOMETRI V7 Raspberry Pi 4 Acoustic Monitoring Node (2_rpi4)
After=network-online.target sound.target
Wants=network-online.target

[Service]
Type=simple
User=${RUN_USER}
WorkingDirectory=${INSTALL_DIR}
Environment=SONOMETRI_DEVICE_ID=sonometri-rpi4-01
Environment=SONOMETRI_SOURCE_MODE=2_rpi4
Environment=SONOMETRI_CLOUD_URL=https://sonometri.vercel.app/api/ingest
Environment=SONOMETRI_INPUT=auto
Environment=SONOMETRI_BATCH_SEC=1
ExecStart=/usr/bin/python3 ${INSTALL_DIR}/sonometri_node.py
Restart=always
RestartSec=3

[Install]
WantedBy=multi-user.target
EOF

systemctl daemon-reload
systemctl enable sonometri-rpi4.service

echo "[5/5] Setup complete!"
echo "------------------------------------------------------------"
echo "NEXT STEPS:"
echo "  1. Wire INMP441 per Rpi4/pinplanning.md (GPIO18/19/20 + 100k pull-down on GPIO20)."
echo "  2. Reboot once so the I2S kernel overlay activates:  sudo reboot"
echo "  3. After reboot, check status & live logs:"
echo "       arecord -l"
echo "       sudo systemctl status sonometri-rpi4"
echo "       journalctl -u sonometri-rpi4 -f"
echo "  4. Open https://sonometri.vercel.app/ and select Node 2: Raspberry Pi 4 (2_rpi4)!"
echo "------------------------------------------------------------"
