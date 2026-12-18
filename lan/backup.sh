#!/usr/bin/env bash
source "$(dirname "$(readlink -f "$0")")/common.sh"
export GF_HOST="$(cat "$GF_SECRETS/address")"
check_ip "$GF_HOST"
command -v gpg >/dev/null || { echo "Для шифрования установите GnuPG." >&2; exit 1; }
base="$HOME/.local/share/GradeForecast-LAN/backups"
mkdir -p "$base"
[[ ! -L "$base" && -O "$base" ]]
chmod 700 "$base"
folder="$(mktemp -d "$base/$(date -u +%Y%m%dT%H%M%SZ).XXXXXXXX")"
dest="$folder/gradeforecast.dump.gpg"
if [[ -t 0 ]]; then export GPG_TTY="$(tty)"; fi
stack exec -T db pg_dump -Fc -U postgres -d gradeforecast | gpg --no-symkey-cache --symmetric --cipher-algo AES256 --output "$dest.part"
gpg --decrypt --no-symkey-cache "$dest.part" | stack exec -T db pg_restore --list >/dev/null
mv -T "$dest.part" "$dest"
printf 'Зашифрованная копия базы сохранена в %s\n' "$dest"
sha256sum "$dest"
