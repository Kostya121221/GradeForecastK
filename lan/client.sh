#!/usr/bin/env bash
set -euo pipefail
umask 077
cd "$(dirname "$(readlink -f "$0")")"
if (( EUID == 0 )) || [[ -z "${DISPLAY:-}" || ! -d /tmp/.X11-unix ]] || ! command -v xauth >/dev/null; then
    echo "Откройте терминал в графическом сеансе Ubuntu с X11 или XWayland и установленным xauth. Не используйте sudo." >&2
    exit 1
fi
if [[ -f image-id ]]; then
    config="$PWD"
    image="$(cat image-id)"
    [[ "$image" =~ ^sha256:[0-9a-f]{64}$ ]]
    if ! docker image inspect "$image" >/dev/null 2>&1; then
        sha256sum --check SHA256SUMS
        docker image load -i client.tar
    fi
else
    config="$(dirname "$PWD")/secrets/lan"
    image=gradeforecast-client:lan
    if ! docker image inspect "$image" >/dev/null 2>&1; then
        docker build --target client -f Dockerfile -t "$image" ..
    fi
fi
host="$(cat "$config/address")"
[[ "$host" =~ ^[0-9]{1,3}(\.[0-9]{1,3}){3}$ && -f "$config/ca.crt" ]]
session="$(mktemp -d)"
trap 'rm -f -- "$session/display"; rmdir -- "$session"' EXIT
touch "$session/display"
xauth nlist "$DISPLAY" | sed 's/^..../ffff/' | xauth -f "$session/display" nmerge -
[[ -s "$session/display" ]] || { echo "Не удалось получить разрешение X11." >&2; exit 1; }
exports="$HOME/.local/share/GradeForecast-LAN/exports"
mkdir -p "$exports"
[[ ! -L "$exports" && -O "$exports" ]]
chmod 700 "$exports"
printf 'Адрес сервера https://%s:8443\nВыгрузки сохраняются в %s\n' "$host" "$exports"
openssl x509 -in "$config/ca.crt" -noout -fingerprint -sha256
docker run --rm --init --pull never --user "$(id -u):$(id -g)" --network host \
    --read-only --cap-drop ALL --security-opt no-new-privileges --tmpfs /tmp \
    -e DISPLAY -e QT_QPA_PLATFORM=xcb -e QT_X11_NO_MITSHM=1 -e XAUTHORITY=/run/gui.auth \
    -e HOME=/tmp -e GF_URL="https://$host:8443" -e GF_CA_FILE=/run/ca.crt \
    -v /tmp/.X11-unix:/tmp/.X11-unix:ro -v /etc/localtime:/etc/localtime:ro \
    -v "$session/display:/run/gui.auth:ro" -v "$config/ca.crt:/run/ca.crt:ro" \
    -v "$exports:/exports" "$image"
