#!/usr/bin/env bash
set -euo pipefail
umask 077
cd "$(dirname "$(readlink -f "${BASH_SOURCE[0]}")")"
export GF_UID="$(id -u)" GF_GID="$(id -g)"
export GF_SECRETS="$(dirname "$PWD")/secrets/lan"
export COMPOSE_DISABLE_ENV_FILE=1
if (( GF_UID == 0 )) && [[ "$PWD" == /usr/lib/gradeforecast-server ]]; then
    GF_UID="$(id -u gf-journal)"
    GF_GID="$(id -g gf-journal)"
    GF_SECRETS=/var/lib/gradeforecast/private
elif (( GF_UID == 0 )); then
    echo "Запустите сценарий без sudo, от имени пользователя с доступом к Docker." >&2
    exit 1
fi

check_ip() {
    local part
    local -a octets
    [[ "$1" =~ ^[0-9]{1,3}(\.[0-9]{1,3}){3}$ ]] || return 1
    IFS=. read -r -a octets <<<"$1"
    for part in "${octets[@]}"; do
        [[ "$part" == 0 || "$part" != 0* ]] && (( 10#$part <= 255 )) || return 1
    done
    [[ "$1" == 127.0.0.1 || "$1" == 192.168.* || "$1" == 10.* || "$1" =~ ^172\.(1[6-9]|2[0-9]|3[01])\. ]]
}

prepare() {
    mkdir -p "$GF_SECRETS"
    [[ ! -L "$GF_SECRETS" && -O "$GF_SECRETS" ]]
    chmod 700 "$GF_SECRETS"
    exec 9>"$GF_SECRETS/server.lock"
    flock -n 9 || { echo "Другой сценарий уже настраивает сервер." >&2; exit 1; }
    (
        cd "$GF_SECRETS"
        if [[ ! -e provisioned ]]; then
            openssl rand -hex 32 > postgres-password
            openssl rand -hex 32 > app-password
            openssl rand -hex 16 > setup-code
            openssl req -x509 -newkey rsa:3072 -nodes -days 3650 -sha256 \
                -subj '/CN=GradeForecast LAN CA' -keyout ca.key -out ca.crt \
                -addext 'basicConstraints=critical,CA:TRUE,pathlen:0' \
                -addext 'keyUsage=critical,keyCertSign,cRLSign'
            touch provisioned
        fi
        for item in postgres-password app-password setup-code ca.key ca.crt; do
            [[ -s "$item" && ! -L "$item" && -O "$item" ]] || { echo "Восстановите файл $item из резервной копии." >&2; exit 1; }
            chmod 600 "$item"
        done
        printf 'db:5432:gradeforecast:gf_app:%s\n' "$(cat app-password)" > app.pgpass
        chmod 600 app.pgpass
        if [[ ! -s server.key || ! -s server.crt ]] ||
           ! openssl verify -CAfile ca.crt -verify_ip "$GF_HOST" server.crt >/dev/null 2>&1 ||
           ! openssl x509 -in server.crt -checkend 604800 -noout >/dev/null; then
            openssl req -new -newkey rsa:2048 -nodes -subj '/CN=GradeForecast' -keyout next.key -out next.csr
            printf 'basicConstraints=critical,CA:FALSE\nkeyUsage=critical,digitalSignature,keyEncipherment\nextendedKeyUsage=serverAuth\nsubjectAltName=DNS:server,IP:127.0.0.1,IP:%s\n' "$GF_HOST" > ext
            openssl x509 -req -in next.csr -CA ca.crt -CAkey ca.key -CAcreateserial \
                -out next.crt -days 365 -sha256 -extfile ext
            mv next.key server.key
            mv next.crt server.crt
        fi
        printf '%s\n' "$GF_HOST" > address
    )
}

stack() {
    docker compose -p gradeforecast_lan -f compose.yaml -f publish.yaml "$@"
}
