#!/bin/sh
# Removes the Gravinator package. Called by the program through pkexec, or directly: sudo /usr/lib/gravinator/uninstall.sh
# Personal data in the home folder is not touched here.
set -e
[ "$(id -u)" = 0 ] || { echo "Please run with sudo" >&2; exit 2; }
if command -v dpkg-query >/dev/null 2>&1 && dpkg-query -W -f='${db:Status-Status}' gravinator 2>/dev/null | grep -q '^installed$'; then
    DEBIAN_FRONTEND=noninteractive dpkg --purge gravinator
elif command -v rpm >/dev/null 2>&1 && rpm -q gravinator >/dev/null 2>&1; then
    rpm -e gravinator
else
    echo "Gravinator is not installed as a package" >&2
    exit 3
fi
