#!/bin/sh
set -eu
umask 077
for secret in app-password postgres-password; do
    cp "/run/input/$secret" "/run/private/$secret"
    chown postgres:postgres "/run/private/$secret"
done
exec /usr/local/bin/docker-entrypoint.sh postgres
