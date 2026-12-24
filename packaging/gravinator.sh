#!/bin/sh
# Starts Gravinator. Basic libraries are taken from the system; only those it lacks come from the "fallback" folder.
here=$(dirname "$(readlink -f "$0")")
have=$(PATH="$PATH:/usr/sbin:/sbin" ldconfig -p 2>/dev/null)
add=
tab=$(printf '\t')
for d in "$here"/fallback/*; do
    n=${d##*/}
    case "$have" in
    *"$tab$n (libc6,x86-64"*) ;;
    *) add="$add:$d" ;;
    esac
done
if [ -n "$add" ]; then
    export OE_LD_ORIG="$LD_LIBRARY_PATH"
    export LD_LIBRARY_PATH="${LD_LIBRARY_PATH:+$LD_LIBRARY_PATH:}${add#:}"
fi
exec "$here/bin/gravinator" "$@"
