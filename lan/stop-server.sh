#!/usr/bin/env bash
source "$(dirname "$(readlink -f "$0")")/common.sh"
export GF_HOST
GF_HOST="$(cat "$GF_SECRETS/address")"
check_ip "$GF_HOST"
stack stop server db
