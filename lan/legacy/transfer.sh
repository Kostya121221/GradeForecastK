#!/usr/bin/env bash
set -euo pipefail
umask 077
here="$(dirname "$(readlink -f "${BASH_SOURCE[0]}")")"
if [[ "${1:-}" == export && $# == 6 ]]; then
    [[ "$2" =~ ^[a-zA-Z0-9][a-zA-Z0-9_.-]*$ && "$5" =~ ^([1-9]|1[012])$ ]]
    [[ ! -e "$6" && ! -L "$6" ]] || { echo "Укажите новый файл." >&2; exit 1; }
    tmp="$(mktemp -- "$6.XXXXXXXX")"
    trap 'rm -f -- "$tmp"' EXIT
    docker exec -i "$2" psql -X -w -q -U grade_forecast_admin -d grade_forecast \
        -v ON_ERROR_STOP=1 -v "grp=$3" -v "subject=$4" -v "term=$5" -f - < "$here/export.sql" > "$tmp"
    [[ -s "$tmp" ]] || { echo "Для указанной группы, дисциплины и семестра нет записей." >&2; exit 1; }
    ln -T -- "$tmp" "$6"
    sha256sum -- "$6"
    exit 0
fi
if [[ $# != 4 || ( "$4" != lan && "$4" != desktop ) || ( "$1" != check && "$1" != apply ) || ! "$2" =~ ^(20[0-9][0-9]|2100)$ ]]; then
    echo "Используйте export КОНТЕЙНЕР ГРУППА ДИСЦИПЛИНА СЕМЕСТР ФАЙЛ, check ГОД ФАЙЛ lan|desktop или apply ГОД ФАЙЛ lan|desktop." >&2
    exit 1
fi
[[ -s "$3" && -f "$3" && ! -L "$3" && -O "$3" ]]
if [[ "$(stat -c '%a' -- "$3")" != 600 ]]; then
    echo "Для выгрузки установите права 600." >&2
    exit 1
fi
db="$(docker ps -q --filter "label=com.docker.compose.project=gradeforecast_$4" --filter label=com.docker.compose.service=db)"
[[ "$db" =~ ^[0-9a-f]{12}$ ]] || { echo "Не найден единственный работающий контейнер базы выбранного проекта gradeforecast_$4." >&2; exit 1; }
printf 'Выбран журнал gradeforecast_%s, контейнер %s\n' "$4" "$db"
apply=false
if [[ "$1" == apply ]]; then apply=true; fi
sql="$(docker exec -u postgres "$db" mktemp /tmp/gf-import.XXXXXXXX)"
[[ "$sql" == /tmp/gf-import.???????? ]]
trap 'docker exec -u postgres "$db" rm -f -- "$sql"' EXIT
docker exec -i -u postgres "$db" sh -ec 'cat > "$1"' sh "$sql" < "$here/import.sql"
docker exec -i -u postgres "$db" psql -X -w -U postgres -d gradeforecast \
    -v ON_ERROR_STOP=1 -v "year=$2" -v "apply=$apply" -f "$sql" < "$3"
