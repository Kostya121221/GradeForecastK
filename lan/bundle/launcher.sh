#!/usr/bin/env bash
set -euo pipefail
umask 077
if (( EUID == 0 )) || [[ "$(uname -m)" != x86_64 || -z "${DISPLAY:-}" ]]; then
    echo "Запустите клиент без sudo в графическом сеансе Ubuntu 24.04 x86-64 с X11 или XWayland." >&2
    exit 1
fi
root="$HOME/.local/opt/GradeForecast-LAN"
menu="$HOME/.local/share/applications"
[[ ! -L "$root" && ! -L "$menu" ]]
mkdir -p "$root" "$menu"
[[ -O "$root" && -O "$menu" ]]
chmod 700 "$root"
exec 9<"$root"
flock -n 9 || { echo "Закройте открытое окно GradeForecast LAN и повторите запуск." >&2; exit 1; }
stage="$(mktemp -d "$root/.install.XXXXXXXX")"
trap 'rm -rf -- "$stage"' EXIT
offset=$(awk '/^__PAYLOAD__$/{print NR+1; exit}' "$0")
tail -n +"$offset" "$0" > "$stage/client.tgz"
(cd "$stage" && printf '%s  client.tgz\n' '__CHECKSUM__' | sha256sum --check --quiet - && tar -xzf client.tgz && rm client.tgz)
target="$root/client-__CHECKSUM__"
if [[ ! -e "$target" ]]; then mv -T "$stage" "$target"; else rm -rf -- "$stage"; fi
[[ -d "$target" && ! -L "$target" && -O "$target" ]]
entry=$(mktemp "$menu/.GradeForecast-LAN.XXXXXXXX")
cat > "$entry" <<'DESKTOP'
[Desktop Entry]
Type=Application
Name=GradeForecast LAN
Comment=Сетевой учебный журнал
Icon=accessories-calculator
Terminal=false
Categories=Education;
DESKTOP
case "$target" in
    *['%"$\`']*) echo "В пути домашнего каталога есть специальные символы." >&2; exit 1 ;;
esac
printf 'Exec=/bin/bash "%s/open.sh"\n' "$target" >> "$entry"
mv -fT "$entry" "$menu/GradeForecast-LAN.desktop"
exec 9<&-
exec /bin/bash "$target/open.sh"
__PAYLOAD__
