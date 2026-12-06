# SwitchXMB — Nintendo Switch Homebrew (.nro)

Клиент в стиле **PS3 XrossMediaBar (XMB)** для просмотра и установки игр по локальной сети с домашнего сервера.

## Зависимости devkitPro

Установите [devkitPro](https://devkitpro.org/wiki/Getting_Started) и пакеты для `devkitA64`:

```bash
sudo dkp-pacman -S switch-dev switch-sdl2 switch-sdl2_ttf switch-sdl2_image switch-curl switch-zlib switch-freetype switch-libpng switch-libjpeg-turbo switch-nlohmann-json
```

## Сборка `.nro`

```bash
export DEVKITPRO=/opt/devkitpro
cd switch_app
make -j$(nproc)
```

На выходе получится файл `SwitchXMB.nro`.

## Запуск на консоли

1. Скопируйте `SwitchXMB.nro` на microSD в `/switch/SwitchXMB/SwitchXMB.nro`.
2. Запустите локальный сервер на ПК (`cd server && python app.py`).
3. Откройте **Homebrew Menu** (через **Title Override**, удерживая `R` при запуске любой игры, чтобы выделить полный объём RAM — критично для `libcurl` и текстур).
4. В категории **Сервер** укажите локальный IP компьютера (например, `192.168.1.50`) и порт `8420`.
