#!/usr/bin/env bash
source "$(dirname "$(readlink -f "$0")")/common.sh"
if [[ $# != 1 ]] || ! check_ip "$1"; then
    echo "Укажите IPv4 этого компьютера в локальной сети. Пример: bash lan/start-server.sh 192.168.1.15" >&2
    exit 1
fi
export GF_HOST="$1"
ip -4 -o addr show | awk '{split($4,a,"/");print a[1]}' | grep -Fx "$GF_HOST" >/dev/null || {
    echo "Адрес не принадлежит этому компьютеру." >&2
    exit 1
}
docker info >/dev/null
if [[ -f "$GF_SECRETS/initialized" ]] && ! docker volume inspect gradeforecast_lan_data >/dev/null 2>&1; then
    echo "Не найден том прежнего журнала. Восстановите резервную копию." >&2
    exit 1
fi
if [[ ! -f "$GF_SECRETS/provisioned" ]] && docker volume inspect gradeforecast_lan_data >/dev/null 2>&1; then
    echo "Том с журналом существует. Восстановите каталог secrets/lan из резервной копии." >&2
    exit 1
fi
prepare
if [[ "${GF_OFFLINE:-0}" == 1 ]]; then
    stack up -d --no-build --pull never --wait db server
else
    stack up -d --build --wait db server
fi
printf '%s\n' "$GF_HOST" > "$GF_SECRETS/initialized.new"
mv -fT "$GF_SECRETS/initialized.new" "$GF_SECRETS/initialized"
printf 'Сервер доступен по адресу https://%s:8443\nКод создания первого администратора хранится в %s/setup-code\n' "$GF_HOST" "$GF_SECRETS"
openssl x509 -in "$GF_SECRETS/ca.crt" -noout -fingerprint -sha256
mkdir -p ../dist
cat "$GF_SECRETS/address" "$GF_SECRETS/ca.crt" > ../dist/GradeForecast.gfconfig
echo "Для установленного клиента 3.1 передайте dist/GradeForecast.gfconfig и сверьте отпечаток."
