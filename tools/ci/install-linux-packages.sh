#!/bin/bash
# Installs the packages named in a list file, at the versions Ubuntu had on one fixed day.
# Run as root in the pinned Ubuntu image: install-linux-packages.sh <list file>
set -euo pipefail

snapshot=20261215T000000Z
export DEBIAN_FRONTEND=noninteractive
apt_options=(-o Acquire::Retries=5 -o Acquire::http::Timeout=30 -o Acquire::https::Timeout=30)

# The snapshot server needs HTTPS, and the bare image has no certificates.
apt-get "${apt_options[@]}" update -qq
apt-get "${apt_options[@]}" install -qq --no-install-recommends ca-certificates >/dev/null

sed -i -E "s#https?://(archive|security)\.ubuntu\.com/ubuntu/?#https://snapshot.ubuntu.com/ubuntu/$snapshot#" \
    /etc/apt/sources.list
apt-get "${apt_options[@]}" update -qq
grep -vE '^(#|$)' "$1" |
    xargs apt-get "${apt_options[@]}" install -qq --no-install-recommends --allow-downgrades >/dev/null
echo "Installed the packages in $1 from the Ubuntu snapshot $snapshot"
