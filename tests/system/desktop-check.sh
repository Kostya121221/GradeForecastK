#!/usr/bin/env bash
set -euo pipefail
source "$(dirname "$(readlink -f "${BASH_SOURCE[0]}")")/require-vm.sh"
if docker volume inspect gradeforecast_lan_data >/dev/null 2>&1; then exit 1; fi
mkdir -p secrets/lan
touch secrets/lan/initialized
if bash lan/start-server.sh 127.0.0.1; then exit 1; fi
test ! -f secrets/lan/provisioned
rm -- secrets/lan/initialized
bash lan/start-server.sh 127.0.0.1
trap 'bash lan/stop-server.sh' EXIT
if bash lan/start-server.sh 192.0.2.1; then exit 1; fi
test "$(cat secrets/lan/initialized)" = 127.0.0.1
printf '10.77.0.1\n' > secrets/lan/address
if bash lan/package.sh; then exit 1; fi
cp secrets/lan/initialized secrets/lan/address
bash lan/package.sh
work="$(mktemp -d)"
tar -xzf dist/GradeForecast_Client.tar.gz -C "$work"
launch() {
    echo "Проверка запуска $*"
    "$@" &
    client=$!
    for attempt in {1..60}; do
        if id="$(xdotool search --onlyvisible --name 'Создание администратора' | head -n1)" && [[ -n "$id" ]]; then break; fi
        kill -0 "$client"
        sleep 1
    done
    if [[ -z "$id" ]]; then
        xdotool search --onlyvisible --name . getwindowname %@ || true
        exit 1
    fi
    xdotool windowfocus "$id"
    if [[ "$2" == */open.sh ]]; then
        password="$(openssl rand -hex 18)"
        xdotool windowfocus --sync "$id"
        for field in supervisor "Test administrator" "$password" "$password"; do
            xdotool type --clearmodifiers --delay 25 "$field"
            xdotool key --clearmodifiers Tab
        done
        xdotool type --clearmodifiers --delay 25 "$(cat secrets/lan/setup-code)"
        xdotool key --clearmodifiers Return
        sleep 2
        xdotool search --onlyvisible --name . getwindowname %@ || true
        main="$(timeout 20 xdotool search --sync --onlyvisible --name 'administrator' | head -n1)"
        echo 'Окно администратора открыто.'
        xdotool windowfocus --sync "$main"
        sleep 0.3
        xdotool key --clearmodifiers --delay 100 ctrl+shift+l
        sleep 1
        xdotool search --onlyvisible --name . getwindowname %@ || true
        id="$(timeout 20 xdotool search --sync --onlyvisible --name 'Вход в GradeForecast' | head -n1)"
        xdotool windowfocus "$id"
        echo 'Администратор создан в клиенте. Проверены открытие общего журнала и смена пользователя.'
    fi
    xdotool key Escape
    wait "$client"
    echo 'Окно первичной настройки открыто и закрыто.'
}
(
    cd "$work/GradeForecast_Client"
    sha256sum --check SHA256SUMS
    test "$(find . -type f | wc -l)" = 6
    if docker run --rm --entrypoint sh "$(cat image-id)" -c 'test -e /run/gf/server.key || test -e /src || test -e /run/gf/app.pgpass'; then exit 1; fi
    docker image rm gradeforecast-client:lan
    launch bash client.sh
)
(
    export HOME="$work/recipient"
    mkdir -p "$HOME"
    launch bash dist/GradeForecast.run
    test -s "$HOME/.local/share/applications/GradeForecast-LAN.desktop"
    launch bash "$HOME"/.local/opt/GradeForecast-LAN/client-*/open.sh
    echo "Проверен автономный клиент и повторный запуск."
)
curl --fail --silent --show-error --cacert secrets/lan/ca.crt https://127.0.0.1:8443/health
if curl --fail --silent https://127.0.0.1:8443/health; then exit 1; fi
echo 'Сертификат проверен. Клиент из архива запустился через X11 и показал окно первичной настройки.'
