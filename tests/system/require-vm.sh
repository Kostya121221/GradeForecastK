#!/usr/bin/env bash
set -euo pipefail

if [[ "${1:-}" != --disposable-vm ]] || ! systemd-detect-virt --vm --quiet; then
    echo "Для этой проверки нужна одноразовая виртуальная машина и параметр --disposable-vm." >&2
    exit 1
fi

cd "$(dirname "$(readlink -f "${BASH_SOURCE[0]}")")/../.."
if [[ -e /var/lib/gradeforecast || -e secrets/lan ]] || command -v gradeforecast >/dev/null; then
    echo "Обнаружена установленная программа или данные журнала. Проверка остановлена." >&2
    exit 1
fi

volumes=$(docker volume ls --format '{{.Name}}')
if grep -Eq '^gradeforecast_(desktop|lan)_data$' <<<"$volumes"; then
    echo "Обнаружен том с данными журнала. Проверка остановлена." >&2
    exit 1
fi
