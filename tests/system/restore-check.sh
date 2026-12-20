#!/usr/bin/env bash
set -euo pipefail
umask 077
source "$(dirname "$(readlink -f "${BASH_SOURCE[0]}")")/require-vm.sh"
(cd dist && sha256sum -c SHA256SUMS)
sudo dpkg -i dist/GradeForecast.deb dist/GradeForecast-Server.deb
base=/usr/lib/gradeforecast-server
state=/var/lib/gradeforecast
sudo docker load -i "$base/images.tar.gz"
work=$(mktemp -d)
key=$(openssl rand -hex 24)
password=$(openssl rand -hex 20)
box=$(docker run --rm -d --network none --tmpfs /var/lib/postgresql/data \
    -e POSTGRES_PASSWORD="$(openssl rand -hex 32)" -e POSTGRES_DB=gradeforecast gradeforecast-pg:17)
trap 'docker rm -f "$box" >/dev/null; rm -rf -- "$work"' EXIT
for attempt in {1..60}; do
    if docker exec "$box" pg_isready -h 127.0.0.1 -U postgres -d gradeforecast >/dev/null; then break; fi
    sleep 1
done
db() { docker exec -i "$box" psql -X -q -U postgres -d gradeforecast -v ON_ERROR_STOP=1 "$@"; }
db -c 'CREATE ROLE gf_app NOLOGIN'
db < database/schema.sql
db -v password="$password" <<'SQL'
INSERT INTO gf.accounts(login,name,role,hash,reset) VALUES
('admin','Иванов Иван','admin',gf.crypt(:'password',gf.gen_salt('bf',11)),false),
('second','Петров Пётр','admin',gf.crypt(gen_random_uuid()::text,gf.gen_salt('bf',11)),true),
('teacher','Преподаватель','teacher','fixture',false),
('student','Студент','student','fixture',false);
UPDATE gf.accounts SET initial_admin=true WHERE login='admin';
INSERT INTO gf.groups(name) VALUES ('АБ-521');
INSERT INTO gf.subjects VALUES ('Криптография');
INSERT INTO gf.students VALUES ('A001','student','АБ-521');
INSERT INTO gf.courses(subject,grp,year,term,control,teacher,plan)
VALUES ('Криптография','АБ-521',2026,3,'exam','teacher',
'{"pass":60,"good":70,"excellent":85,"works":[{"name":"ЛР","max":40,"type":"Лабораторная","required":true,"due":""}]}');
INSERT INTO gf.enrollments(course,code,scores,final) VALUES (1,'A001','[{"state":"graded","points":30}]',4);
SQL
copy="$work/journal.gpg"
docker exec "$box" pg_dump -Fc -U postgres gradeforecast |
    gpg --batch --pinentry-mode loopback --passphrase-fd 3 --no-symkey-cache --symmetric --cipher-algo AES256 -o "$copy" 3<<<"$key"
if printf '%s\n' wrong | sudo "$base/restore" restore "$copy"; then exit 1; fi
printf '%s\n' "$key" | sudo "$base/restore" check "$copy"
if docker volume inspect gradeforecast_desktop_data >/dev/null 2>&1; then exit 1; fi
printf '%s\n' "$key" | sudo "$base/restore" restore "$copy"
if printf '%s\n' "$key" | sudo "$base/restore" restore "$copy"; then exit 1; fi
sudo "$base/control" start 127.0.0.1
tail -n +2 "$state/GradeForecast.gfconfig" > "$work/ca.crt"
printf '{"op":"login","args":{"login":"admin","password":"%s"}}' "$password" |
    curl --noproxy '*' -fsS --max-time 10 --cacert "$work/ca.crt" -H 'Content-Type: application/json' --data-binary @- https://127.0.0.1:8443/api |
    jq -e '.result.ok and .result.role=="admin"' >/dev/null
dbid=$(docker ps -q --filter label=com.docker.compose.project=gradeforecast_desktop --filter label=com.docker.compose.service=db)
test "$(docker exec "$dbid" psql -U postgres -d gradeforecast -XAt -c "SELECT scores->0->>'points',final FROM gf.enrollments WHERE code='A001'")" = '30|4'
test "$(docker exec "$dbid" psql -U postgres -d gradeforecast -XAt -c "SELECT count(*) FROM gf.accounts WHERE role='admin'")" = 2
sudo "$base/control" stop
echo "Восстановлены отдельный сервер, вход прежнего администратора, 30 баллов и оценка 4. Перезапись действующего журнала отклонена."
