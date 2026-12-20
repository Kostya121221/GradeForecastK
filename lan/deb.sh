#!/bin/bash
set -euo pipefail
umask 022
cd "$(dirname "$(readlink -f "$0")")"
[[ $(uname -m) == x86_64 ]] || { echo "Для сборки нужна Ubuntu x86-64."; exit 1; }
mkdir -p ../dist
build_stamp=$(date -u +%Y%m%d%H%M%S)
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
client=$work/client
server=$work/server
app=$client/usr/lib/gradeforecast
srv=$server/usr/lib/gradeforecast-server
mkdir -p "$app" "$srv" "$client/usr/bin" "$server/usr/lib/systemd/system"
for root in "$client" "$server"; do
    mkdir -p "$root/DEBIAN" "$root/usr/share/applications"
    chmod 755 "$root"
done
docker build --target client -f Dockerfile -t gradeforecast-client:deb ..
docker run --rm -i --network none --read-only --cap-drop ALL --security-opt no-new-privileges --tmpfs /tmp \
    --entrypoint /bin/bash gradeforecast-client:deb -s < bundle/bundle-client.sh | tar -xf - -C "$app"
chmod -R u+rwX,go+rX "$app"
install -m 755 deb/launch "$client/usr/bin/gradeforecast"
cat > "$client/DEBIAN/control" <<END
Package: gradeforecast
Version: ${build_stamp}
Architecture: amd64
Maintainer: GradeForecast <gradeforecast@localhost>
Depends: libc6 (>= 2.39)
Section: education
Priority: optional
Description: GradeForecast desktop client for Ubuntu 24.04
END
cat > "$client/usr/share/applications/gradeforecast.desktop" <<'END'
[Desktop Entry]
Type=Application
Name=GradeForecast
Comment=Успеваемость и прогноз
Exec=/usr/bin/gradeforecast
Icon=accessories-calculator
Terminal=false
Categories=Education;
END
dpkg-deb --root-owner-group -Zxz -z4 --build "$client" ../dist/GradeForecast.deb
docker build --target server -f Dockerfile -t gradeforecast-srv:deb ..
docker image inspect postgres:17-alpine >/dev/null 2>&1 || docker pull postgres:17-alpine
docker tag postgres:17-alpine gradeforecast-pg:17
docker image inspect -f '{{.Id}}' gradeforecast-srv:deb > "$srv/server.id"
docker image inspect -f '{{.Id}}' gradeforecast-pg:17 > "$srv/postgres.id"
docker save gradeforecast-srv:deb gradeforecast-pg:17 | gzip -1 > "$srv/images.tar.gz"
sed -e 's|\.\./database/|./|g' -e 's/image: postgres:17-alpine/image: gradeforecast-pg:17/' \
    -e '/^  server:$/a\    image: gradeforecast-srv:deb' \
    -e 's/restart: unless-stopped/restart: on-failure:5/' \
    -e '/^  test:/,/^networks:/ { /^networks:/!d; }' \
    -e '/^    build:/,/^      target: server/d' compose.yaml > "$srv/compose.yaml"
install -m 644 common.sh publish.yaml db-entry.sh ../database/schema.sql ../database/init.sql ../database/role.sql "$srv/"
install -m 755 deb/control "$srv/control"
install -m 700 deb/restore "$srv/restore"
install -m 755 deb/postinst deb/prerm "$server/DEBIAN/"
install -m 644 deb/gradeforecast.service "$server/usr/lib/systemd/system/"
cat > "$server/DEBIAN/control" <<END
Package: gradeforecast-server
Version: ${build_stamp}
Architecture: amd64
Maintainer: GradeForecast <gradeforecast@localhost>
Depends: gradeforecast (= ${build_stamp}), systemd, pkexec, openssl, gpg, iproute2, adduser
Recommends: docker-ce | docker.io, docker-compose-plugin | docker-compose-v2
Section: education
Priority: optional
Description: GradeForecast local server with PostgreSQL 17 for Docker Compose v2
END
cat > "$server/usr/share/applications/gradeforecast-server.desktop" <<'END'
[Desktop Entry]
Type=Application
Name=GradeForecast Server
Comment=Управление сервером журнала
Exec=/usr/bin/gradeforecast --server
Icon=network-server
Terminal=false
Categories=Education;
END
dpkg-deb --root-owner-group -Znone --build "$server" ../dist/GradeForecast-Server.deb
cd ../dist
sha256sum GradeForecast.deb GradeForecast-Server.deb > SHA256SUMS
cat SHA256SUMS
if [[ -n "${GF_SIGN_KEY:-}" ]]; then
    gpg --local-user "$GF_SIGN_KEY" --armor --detach-sign --output SHA256SUMS.asc SHA256SUMS
fi
