#!/usr/bin/env bash
set -euo pipefail
umask 077
cd "$(dirname "$(readlink -f "$0")")"
exec 8<"$(dirname "$PWD")"
flock -s 8
export GF_URL="https://$(cat address):8443" GF_CA_FILE="$PWD/ca.crt"
export GF_PRIVATE_EXPORTS=1 QT_QPA_PLATFORM=xcb QT_PLUGIN_PATH="$PWD/plugins" LD_LIBRARY_PATH="$PWD/lib"
exec ./gf_client
