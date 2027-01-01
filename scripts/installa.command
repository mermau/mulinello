#!/bin/bash
# Installa Collateral Effects MULINELLO nelle cartelle di sistema dei plugin
# (/Library/Audio/Plug-Ins) e rimuove la quarantena. Chiede la password di amministratore.
cd "$(dirname "$0")"
set -e
VST3="/Library/Audio/Plug-Ins/VST3"
AU="/Library/Audio/Plug-Ins/Components"
echo "Installazione di MULINELLO (serve la password di amministratore)..."
sudo mkdir -p "$VST3" "$AU"
sudo rm -rf "$VST3/MULINELLO.vst3" "$AU/MULINELLO.component" "/Applications/MULINELLO.app"
sudo cp -R "MULINELLO.vst3" "$VST3/"
sudo cp -R "MULINELLO.component" "$AU/"
sudo cp -R "MULINELLO.app" "/Applications/"
sudo xattr -dr com.apple.quarantine "$VST3/MULINELLO.vst3" "$AU/MULINELLO.component" "/Applications/MULINELLO.app" 2>/dev/null || true
killall -9 AudioComponentRegistrar 2>/dev/null || true
echo ""
echo "Collateral Effects MULINELLO installato:"
echo "  VST3: $VST3/MULINELLO.vst3"
echo "  AU:   $AU/MULINELLO.component"
echo "  App:  /Applications/MULINELLO.app"
echo "Riavvia la DAW per vederlo."
