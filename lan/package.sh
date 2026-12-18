#!/usr/bin/env bash
source "$(dirname "$(readlink -f "$0")")/common.sh"
exec 9>"$GF_SECRETS/server.lock"
flock -n 9 || { echo "Дождитесь завершения запуска сервера." >&2; exit 1; }
host=$(cat "$GF_SECRETS/address")
check_ip "$host"
if [[ ! -s "$GF_SECRETS/initialized" || "$(cat "$GF_SECRETS/initialized")" != "$host" ]] ||
   ! docker volume inspect gradeforecast_lan_data >/dev/null 2>&1; then
    echo "Сначала успешно запустите сервер на выбранном адресе." >&2
    exit 1
fi
image=gradeforecast-client:lan
docker build --target client -f Dockerfile -t "$image" ..
mkdir -p ../dist
dest="$(dirname "$PWD")/dist/GradeForecast_Client.tar.gz"
dir="$(mktemp -d ../dist/.client.XXXXXXXX)"
trap 'rm -rf -- "$dir"' EXIT
mkdir "$dir/GradeForecast_Client"
cp client.sh "$GF_SECRETS/ca.crt" "$GF_SECRETS/address" "$dir/GradeForecast_Client/"
(
    cd "$dir/GradeForecast_Client"
    docker image inspect -f '{{.Id}}' "$image" > image-id
    docker save -o client.tar "$image"
    sha256sum client.tar ca.crt address image-id client.sh > SHA256SUMS
)
tar -C "$dir" -czf "$dir/client.tar.gz" GradeForecast_Client
mv "$dir/client.tar.gz" "$dest"
sha256sum "$dest"
mkdir "$dir/native"
docker run --rm -i --network none --read-only --cap-drop ALL --security-opt no-new-privileges --tmpfs /tmp \
    --entrypoint /bin/bash "$image" -s < bundle/bundle-client.sh | tar -xf - -C "$dir/native"
cp "$GF_SECRETS/ca.crt" "$GF_SECRETS/address" open.sh "$dir/native/"
tar -C "$dir/native" -czf "$dir/portable.tgz" .
sum="$(sha256sum "$dir/portable.tgz" | cut -d ' ' -f1)"
sed "s/__CHECKSUM__/$sum/g" bundle/launcher.sh > "$dir/GradeForecast.run"
cat "$dir/portable.tgz" >> "$dir/GradeForecast.run"
chmod 700 "$dir/GradeForecast.run"
mv "$dir/GradeForecast.run" ../dist/GradeForecast.run
sha256sum ../dist/GradeForecast.run
echo "Для Ubuntu 24.04 x86-64 передайте только dist/GradeForecast.run. Перед запуском сверьте SHA-256 по доверенному каналу."
