#!/bin/bash
set -Eeuo pipefail
source "$(dirname "$(readlink -f "${BASH_SOURCE[0]}")")/require-vm.sh"
(cd dist && sha256sum -c SHA256SUMS)
sudo dpkg -i dist/GradeForecast.deb dist/GradeForecast-Server.deb
build_stamp=$(dpkg-deb -f dist/GradeForecast.deb Version)
[[ "$build_stamp" =~ ^[0-9]{14}$ ]]
test "$(dpkg-deb -f dist/GradeForecast-Server.deb Version)" = "$build_stamp"
desktop-file-validate /usr/share/applications/gradeforecast*.desktop
helper=/usr/lib/gradeforecast-server/control
state=/var/lib/gradeforecast
sudo systemd-analyze verify gradeforecast.service
if "$helper" code || sudo "$helper" start 0.0.0.0; then exit 1; fi
trap 'xdotool search --onlyvisible --name . getwindowname %@ || true; sudo journalctl -u gradeforecast -n 40 --no-pager; sudo docker ps -a' ERR
sudo docker image rm gradeforecast-srv:deb gradeforecast-pg:17
sudo "$helper" start 127.0.0.1
systemctl is-enabled gradeforecast
systemctl is-active gradeforecast
test ! -r "$state/private/setup-code"
test -r "$state/GradeForecast.gfconfig"
if grep -Eq 'PRIVATE|password' "$state/GradeForecast.gfconfig"; then exit 1; fi
export XDG_CONFIG_HOME=$(mktemp -d)
wait_window() {
    echo "Ожидается окно $1"
    id=$(timeout 20 xdotool search --sync --onlyvisible --name "$1" | head -1)
    xdotool windowfocus --sync "$id"
    sleep .3
}
gradeforecast --server &
pid=$!
wait_window 'GradeForecast Server'
xdotool key Escape
wait "$pid"
gradeforecast &
pid=$!
wait_window 'Подключения GradeForecast'
xdotool key Return
wait_window 'Выберите файл подключения'
xdotool type --delay 8 "$state/GradeForecast.gfconfig"
xdotool key Return
wait_window 'Проверка сервера'
xdotool key Left Return
sleep 1
test -s "$XDG_CONFIG_HOME/GradeForecast/servers.json"
test "$(stat -c %a "$XDG_CONFIG_HOME/GradeForecast/servers.json")" = 600
xdotool key Escape
wait "$pid"
gradeforecast &
pid=$!
wait_window 'Создание администратора'
password=$(openssl rand -hex 18)
for field in supervisor "Test administrator" "$password" "$password"; do
    xdotool type --clearmodifiers --delay 15 "$field"
    xdotool key Tab
done
xdotool type --delay 10 "$(sudo "$helper" code)"
xdotool key Return
wait_window 'administrator'
xdotool key ctrl+shift+l
wait_window 'Вход в GradeForecast'
xdotool key Escape
wait "$pid"
echo 'Настройка и первый вход через установленный клиент проверены.'
other=$(ip -4 -o addr show docker0 | awk '{split($4,a,"/");print a[1];exit}')
[[ -n "$other" ]]
secondary=$(mktemp -d)
(
    source lan/common.sh
    GF_HOST=$other
    export GF_HOST GF_SECRETS="$secondary"
    prepare
    docker compose -p gf_secondary -f compose.yaml -f publish.yaml up --build -d --wait db server
)
list="$XDG_CONFIG_HOME/GradeForecast/servers.json"
jq --rawfile ca "$secondary/ca.crt" --arg host "$other" '.servers += [{"name":"Second","config":($host+"\n"+$ca)}]' "$list" > "$list.tmp"
chmod 600 "$list.tmp"
mv "$list.tmp" "$list"
gradeforecast &
pid=$!
wait_window 'Вход в GradeForecast'
xdotool type --delay 15 example
xdotool key --delay 150 shift+Tab shift+Tab Down
wait_window 'Создание администратора'
xdotool key --delay 150 shift+Tab shift+Tab Up
wait_window 'Вход в GradeForecast'
xdotool key Escape
wait "$pid"
echo 'При одновременной работе двух серверов клиент различает журналы и переключается по выбору пользователя.'
jq --rawfile ca "$secondary/ca.crt" '.servers[0].config=("127.0.0.1\n"+$ca)' "$list" > "$list.bad"
mv "$list" "$list.ok"
mv "$list.bad" "$list"
gradeforecast &
pid=$!
wait_window '^GradeForecast$'
if xdotool search --onlyvisible --name 'Вход в GradeForecast'; then exit 1; fi
xdotool key Return
wait_window 'Подключения GradeForecast'
xdotool key Escape
wait "$pid" || test $? = 1
mv "$list.ok" "$list"

cp "$list" "$list.both"
jq '.servers[1].config=""' "$list.both" > "$list"
gradeforecast &
pid=$!
wait_window 'Вход в GradeForecast'
xdotool key Escape
wait "$pid"
jq '.servers[0].config=""' "$list.both" > "$list"
gradeforecast &
pid=$!
wait_window 'Подключения GradeForecast'
if xdotool search --onlyvisible --name 'Создание администратора|Вход в GradeForecast'; then exit 1; fi
xdotool key --delay 200 Down Return
wait_window 'Создание администратора'
xdotool key Escape
wait "$pid"
printf '{' > "$list"
gradeforecast &
pid=$!
wait_window 'Подключения GradeForecast'
xdotool key Escape
wait "$pid"
mv "$list.both" "$list"
echo 'Исправный профиль доступен. Для повреждённого основного требуется явный выбор. Сломанный список открывает управление.'
gradeforecast &
pid=$!
wait_window 'Вход в GradeForecast'
xdotool key --delay 150 shift+Tab space
wait_window 'Подключения GradeForecast'
xdotool key Escape
wait_window 'Вход в GradeForecast'
xdotool key Escape
wait "$pid"
echo 'Отмена управления вернула окно входа.'
baseline=$(sudo sha256sum "$state/address" "$state/GradeForecast.gfconfig" "$state/private/server.crt" "$state/private/server.key")
check_old() {
    test "$baseline" = "$(sudo sha256sum "$state/address" "$state/GradeForecast.gfconfig" "$state/private/server.crt" "$state/private/server.key")"
    systemctl is-active --quiet gradeforecast
    systemctl is-enabled --quiet gradeforecast
    curl --noproxy '*' -fsS --max-time 8 --cacert <(tail -n +2 "$state/GradeForecast.gfconfig") https://127.0.0.1:8443/health | jq -e '.ok == true' >/dev/null
}
if sudo "$helper" start "$other"; then exit 1; fi
check_old
sudo "$helper" stop
if sudo "$helper" start "$other"; then exit 1; fi
if systemctl is-active --quiet gradeforecast || systemctl is-enabled --quiet gradeforecast; then exit 1; fi
test "$baseline" = "$(sudo sha256sum "$state/address" "$state/GradeForecast.gfconfig" "$state/private/server.crt" "$state/private/server.key")"
sudo "$helper" start 127.0.0.1
check_old
echo 'Занятый адрес не меняет прежние параметры и состояние работающей или остановленной службы.'

echo 'При ошибке сертификата клиент не открыл окно ввода пароля и не сменил сервер.'
(
    source lan/common.sh
    export GF_HOST="$other" GF_SECRETS="$secondary"
    docker compose -p gf_secondary -f compose.yaml -f publish.yaml down -v
)
(
    umask 077
    dir=$(mktemp -d)
    export GNUPGHOME="$dir"
    cfg="$state/GradeForecast.gfconfig"
    cp "$cfg" "$dir/original"
    tail -n +2 "$cfg" > "$dir/ca.crt"

    for name in private runtime backups; do
        test "$(sudo stat -c %a "$state/$name")" = 700
    done
    for name in ca.key app.pgpass postgres-password app-password server.key setup-code; do
        test "$(sudo stat -c %a "$state/private/$name")" = 600
        test ! -r "$state/private/$name"
    done
    find_container() {
        docker ps -q --filter label=com.docker.compose.project=gradeforecast_desktop --filter label=com.docker.compose.service="$1"
    }
    db=$(find_container db)
    test -n "$db"
    published=$(docker port "$db")
    test -z "$published"
    test "$(docker port "$(find_container server)" 8443/tcp)" = 127.0.0.1:8443
    echo 'Аудит установки. Права каталогов, ключей и профилей, доступность портов проверены.'
    if printf 'short\n' | sudo "$helper" backup; then exit 1; fi
    key=$(openssl rand -hex 24)
    copy=$(printf '%s\n' "$key" | sudo "$helper" backup)
    [[ "$copy" == "$state"/backups/*/gradeforecast.dump.gpg ]]
    test ! -r "$copy"
    sudo cat "$copy" > "$dir/dump.gpg"
    decrypt_copy() {
        gpg --batch --pinentry-mode loopback --passphrase-fd 3 --no-symkey-cache --decrypt "$dir/dump.gpg" 3<<<"$1"
    }
    if decrypt_copy "$(openssl rand -hex 24)" >/dev/null 2>&1; then exit 1; fi
    restore=gf_audit_$(openssl rand -hex 5)
    docker exec "$db" createdb -U postgres -T template0 "$restore"
    decrypt_copy "$key" | docker exec -i "$db" pg_restore -U postgres --single-transaction --exit-on-error -d "$restore"
    unset key
    snapshot() {
        docker exec "$db" psql -XAt -U postgres -d "$1" -v ON_ERROR_STOP=1 -c \
            "SELECT (SELECT count(*) FROM gf.accounts WHERE login='supervisor' AND role='admin'), (SELECT count(*) FROM gf.audit), (SELECT count(*) FROM pg_tables WHERE schemaname='gf')"
    }
    before=$(snapshot gradeforecast)
    [[ "$before" =~ ^1\|[1-9][0-9]*\|8$ ]]
    test "$before" = "$(snapshot "$restore")"
    echo 'Аудит установки. Короткий и неверный пароли отклонены. Зашифрованная копия восстановлена в отдельной БД, сверены администратор, число событий и таблиц.'
    drop=/run/systemd/system/gradeforecast.service.d
    sudo install -d -m 755 "$drop"
    printf '[Service]\nExecStartPre=/usr/bin/grep -Fxq 127.0.0.1 /var/lib/gradeforecast/address\n' | sudo tee "$drop/temporary-test.conf" >/dev/null
    sudo systemctl daemon-reload
    if sudo "$helper" start "$other"; then exit 1; fi
    check_old
    sudo rm -- "$drop/temporary-test.conf"
    sudo systemctl daemon-reload
    echo 'При сбое запуска на свободном адресе восстановлена прежняя служба, сертификат и адрес.'
    for ip in "$other" 127.0.0.1; do
        sudo "$helper" start "$ip"
        test "$(head -1 "$cfg")" = "$ip"
        tail -n +2 "$cfg" | cmp - "$dir/ca.crt"
        test "$(docker port "$(find_container server)" 8443/tcp)" = "$ip:8443"
        curl --noproxy '*' -fsS --max-time 8 --cacert "$dir/ca.crt" "https://$ip:8443/health" | jq -e '.ok == true' >/dev/null
        db=$(find_container db)
        test "$before" = "$(snapshot gradeforecast)"
    done
    cmp "$cfg" "$dir/original"
    echo 'Аудит установки. Смена адреса и возврат прошли без замены центра сертификации и потери записей.'
)

sudo "$helper" stop
sudo "$helper" start 127.0.0.1
gradeforecast &
pid=$!
wait_window 'Вход в GradeForecast'
xdotool key Escape
wait "$pid"
sudo "$helper" stop
sudo dpkg -r gradeforecast-server gradeforecast
sudo docker volume inspect gradeforecast_desktop_data >/dev/null
sudo test -s "$state/private/ca.key"
echo 'Перезапуск, резервная копия и сохранение журнала при удалении пакетов проверены.'

sudo dpkg -i dist/GradeForecast.deb dist/GradeForecast-Server.deb
sudo "$helper" start 127.0.0.1
gradeforecast &
pid=$!
wait_window 'Вход в GradeForecast'
xdotool type --clearmodifiers --delay 15 supervisor
xdotool key Tab
xdotool type --clearmodifiers --delay 15 "$password"
xdotool key Return
wait_window 'administrator'
xdotool key ctrl+shift+l
wait_window 'Вход в GradeForecast'
xdotool key Escape
wait "$pid"
sudo "$helper" stop
echo 'Повторная установка открыла прежний журнал. Выполнен вход со старым логином и паролем.'
