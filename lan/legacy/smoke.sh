#!/usr/bin/env bash
set -euo pipefail
umask 077
cd "$(dirname "$(readlink -f "$0")")"
box="$(docker run --rm -d --network none --tmpfs /var/lib/postgresql/data \
    -e POSTGRES_PASSWORD="$(openssl rand -hex 32)" -e POSTGRES_DB=gradeforecast postgres:17-alpine)"
trap 'docker rm -f "$box" >/dev/null' EXIT
for attempt in {1..60}; do
    if docker exec "$box" pg_isready -h 127.0.0.1 -U postgres -d gradeforecast >/dev/null; then break; fi
    sleep 1
done
db() {
    docker exec -i -u postgres "$box" psql -X -w -q -v ON_ERROR_STOP=1 -U postgres -d gradeforecast "$@"
}
db -c 'CREATE ROLE gf_app NOLOGIN'
db -f - < ../../database/schema.sql
db -f - <<'SQL'
INSERT INTO gf.accounts(login,name,role,hash) VALUES
('teacher','Учебный преподаватель','teacher','fixture'),('student','Учебный студент','student','fixture');
INSERT INTO gf.groups(name) VALUES('АБ-521');
INSERT INTO gf.subjects VALUES('Криптография');
INSERT INTO gf.students VALUES('A001','student','АБ-521');
INSERT INTO gf.courses(subject,grp,year,term,control,teacher)
VALUES('Криптография','АБ-521',2026,3,'exam','teacher');
INSERT INTO gf.enrollments(course,code) VALUES(1,'A001');
CREATE SCHEMA grade_forecast;
SET search_path=grade_forecast;
CREATE TABLE students AS SELECT 1 AS id,'АБ-521' AS group_name,'A001' AS student_code,'Учебный студент' AS full_name;
CREATE TABLE academic_records AS SELECT 1 AS id,1 AS student_id,'Криптография' AS subject,3 AS term,4 AS grade,88 AS attendance,2 AS labs;
CREATE TABLE assignments AS SELECT 'АБ-521' AS group_name,'Криптография' AS subject,3 AS term;
CREATE TABLE course_plans AS SELECT 'Криптография' AS subject,3 AS term,60 AS pass_points;
CREATE TABLE course_works AS SELECT i AS id,'Криптография' AS subject,3 AS term,i AS position,
    'Работа '||i AS name,CASE i WHEN 2 THEN 20 ELSE 40 END AS max_points,
    NULL::date AS due_date,i=1 AS required FROM generate_series(1,3) i;
CREATE TABLE work_scores AS SELECT * FROM (VALUES(1,1,30),(1,2,0)) AS marks(record_id,work_id,points);
SQL
csv=$(mktemp)
trap 'rm -f -- "$csv"; docker rm -f "$box" >/dev/null' EXIT
db -v grp=АБ-521 -v subject=Криптография -v term=3 -f - < export.sql > "$csv"
check_target() (
    expected="$1"
    docker() {
        if [[ "$1" == ps ]]; then
            [[ "$*" == "ps -q --filter label=com.docker.compose.project=gradeforecast_$expected --filter label=com.docker.compose.service=db" ]] || return 1
            printf '%.12s\n' "$box"
        else
            command docker "$@"
        fi
    }
    source ./transfer.sh check 2026 "$csv" "$expected"
)
check_target lan
check_target desktop
if check_target unknown 2>/dev/null; then exit 1; fi
docker exec -i -u postgres "$box" sh -ec 'cat > /tmp/transfer.sql' < import.sql
transfer() {
    db -v grp=АБ-521 -v subject=Криптография -v term=3 -f - < export.sql |
        db -v year=2026 -v "apply=$1" -f /tmp/transfer.sql
}
transfer false
[[ "$(db -Atc "SELECT scores FROM gf.enrollments")" == '[]' ]]
transfer true
db -f - <<'SQL'
DO $$
BEGIN
    IF NOT EXISTS (SELECT FROM gf.enrollments WHERE scores->0->>'points'='30'
       AND scores->1->>'points'='0' AND scores->2->>'state'='pending'
       AND final IS NULL AND attendance='[]')
       OR NOT EXISTS (SELECT FROM gf.legacy_21 WHERE source_data->'students'->0->>'attendance'='88')
       OR has_table_privilege('gf_app','gf.legacy_21','SELECT') THEN
        RAISE EXCEPTION 'Ошибка проверки архивных данных или переноса';
    END IF;
END
$$;
SQL
if transfer true 2>/dev/null; then
    echo "Повторный перенос должен быть отклонён." >&2
    exit 1
fi
echo "Проверены откат, перенос, нулевой и отсутствующий баллы, архив и запрет повторного импорта."
