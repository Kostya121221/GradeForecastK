#!/usr/bin/env bash
source "$(dirname "$(readlink -f "$0")")/common.sh"
if (( $# > 1 )) || [[ -n "${1:-}" && "${1:-}" != --database ]]; then
    echo "Использование: bash lan/smoke.sh [--database]" >&2
    exit 1
fi
if [[ "${1:-}" == --database ]]; then
    command -v gpg >/dev/null || { echo "Для проверки копии установите GnuPG." >&2; exit 1; }
fi
export GF_HOST=127.0.0.1
GF_SECRETS="$(mktemp -d)"
project="gfcheck_$(openssl rand -hex 8)"
check_stack() {
    docker compose -p "$project" -f compose.yaml --profile checks "$@"
}
cleanup() {
    if (( $? != 0 )); then check_stack logs --tail 60 server db || true; fi
    check_stack down -v --remove-orphans --rmi local || true
    rm -rf -- "$GF_SECRETS"
}
trap cleanup EXIT
prepare
mkdir "$GF_SECRETS/test-output"
check_stack build server test
docker build --target client -f Dockerfile -t "$project-client" ..
docker run --rm --entrypoint /bin/sh "$project-client" -ec '! ldd /usr/local/bin/gf_client | grep "not found"'
docker image rm "$project-client"
check_stack up -d --wait db server
check_stack run -T --rm --no-deps test seed
if [[ "${1:-}" == --database ]]; then
    bash ../tests/system/database-check.sh "$project"
fi
check_stack stop server db
check_stack up -d --wait db server
check_stack run -T --rm --no-deps test verify
echo "Запуск, повторный вход и чтение данных после остановки сервера и PostgreSQL проверены."
