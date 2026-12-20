#!/usr/bin/env bash
set -euo pipefail
[[ -n "${GF_SECRETS:-}" && -d "$GF_SECRETS/test-output" ]]
project="$1"
[[ "$project" =~ ^gfcheck_[0-9a-f]{16}$ ]]
pg() { docker compose -p "$project" -f compose.yaml exec -T db "$@"; }
pg psql -U postgres -d gradeforecast -X -v ON_ERROR_STOP=1 <<'SQL'
DO $$
BEGIN
    IF (SELECT count(*) FROM pg_extension WHERE extname='pgcrypto') <> 1
        OR (SELECT count(*) FROM gf.accounts WHERE role='admin') <> 2
        OR (SELECT count(*) FROM gf.accounts WHERE initial_admin) <> 1
        OR EXISTS(SELECT FROM gf.accounts WHERE hash !~ '^\$2a\$11\$')
        OR EXISTS(SELECT hash FROM gf.accounts GROUP BY hash HAVING count(*) > 1)
    THEN RAISE EXCEPTION 'Проверьте расширение, формат хеша и соль';
    END IF;
END $$;
BEGIN;
SET LOCAL ROLE gf_app;
SET LOCAL gf.actor='alice';
SET LOCAL gf.role='student';
DO $$
BEGIN
    IF (SELECT count(*) FROM gf.enrollments)<>1 OR EXISTS(SELECT FROM gf.enrollments WHERE code<>'A001')
       OR EXISTS(SELECT FROM gf.audit) OR EXISTS(SELECT FROM gf.memberships) THEN
        RAISE EXCEPTION 'Чужие записи доступны студенту';
    END IF;
    UPDATE gf.enrollments SET final=5;
    IF FOUND THEN RAISE EXCEPTION 'Студент изменил итог'; END IF;
END $$;
SET LOCAL gf.actor='other';
SET LOCAL gf.role='teacher';
DO $$
BEGIN
    IF EXISTS(SELECT FROM gf.courses) OR EXISTS(SELECT FROM gf.enrollments)
       OR EXISTS(SELECT FROM gf.students) THEN RAISE EXCEPTION 'Доступ к чужому курсу'; END IF;
END $$;
ROLLBACK;
SQL
pg createdb -U postgres -T template0 gradeforecast_restore
pass="$(mktemp "$GF_SECRETS/key.XXXXXXXX")"
openssl rand -hex 32 > "$pass"
pg pg_dump -Fc -U postgres gradeforecast | gpg --batch --pinentry-mode loopback --passphrase-file "$pass" --no-symkey-cache --symmetric --cipher-algo AES256 -o "$GF_SECRETS/check.gpg"
gpg --batch --pinentry-mode loopback --passphrase-file "$pass" --no-symkey-cache --decrypt "$GF_SECRETS/check.gpg" | pg pg_restore -U postgres --single-transaction --exit-on-error -d gradeforecast_restore
for db in gradeforecast gradeforecast_restore; do
    value="$(pg psql -U postgres -XAt -d "$db" -c "SELECT md5(string_agg(to_jsonb(e)::text,',' ORDER BY course,code)) FROM gf.enrollments e")"
    [[ -n "$value" ]]
    if [[ "$db" == gradeforecast ]]; then original="$value"; else [[ "$original" == "$value" ]]; fi
done
echo 'Проверены ограничения строк PostgreSQL и восстановление баллов из дампа.'
