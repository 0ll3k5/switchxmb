#!/usr/bin/env bash
set -euo pipefail

cd "$(dirname "$0")"

echo "[SwitchXMB] Сборка SwitchXMB.nro через официальный контейнер devkitpro/devkita64..."
docker run --rm -v "$(pwd):/work" -w /work devkitpro/devkita64:latest bash -c '
  dkp-pacman -Sy --noconfirm --needed \
    switch-dev switch-sdl2 switch-sdl2_ttf switch-sdl2_image \
    switch-curl switch-zlib switch-freetype switch-libpng \
    switch-libjpeg-turbo switch-nlohmann-json && \
  make clean && \
  make -j"$(nproc)"
'

if [ -f "SwitchXMB.nro" ]; then
  echo "[SwitchXMB] Готово! Скопируйте SwitchXMB.nro на microSD в /switch/SwitchXMB/SwitchXMB.nro"
else
  echo "[SwitchXMB] Ошибка: SwitchXMB.nro не найден"
  exit 1
fi
