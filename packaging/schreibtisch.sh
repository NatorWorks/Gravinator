# Symbol auf dem Schreibtisch für alle angemeldeten Benutzer. Wer es löscht, bekommt es bei Updates nicht wieder.
schreibtisch() ( # anlegen | entfernen
  set +e; cd /
  for d in /run/user/[1-9]*; do
    [ -d "$d" ] || continue
    u=${d##*/}; [ "$u" -ge 1000 ] 2>/dev/null || continue
    n=$(id -nu "$u" 2>/dev/null) || continue
    h=$(getent passwd "$u" | cut -d: -f6); [ -d "$h" ] || continue
    runuser -u "$n" -- env HOME="$h" XDG_RUNTIME_DIR="$d" DBUS_SESSION_BUS_ADDRESS="unix:path=$d/bus" timeout 20 /bin/sh -c '
      F="$HOME/.config/user-dirs.dirs"; T=
      if [ -r "$F" ]; then T=$(. "$F" 2>/dev/null; echo "$XDG_DESKTOP_DIR"); fi
      if [ -z "$T" ]; then for x in Schreibtisch Desktop; do [ -d "$HOME/$x" ] && T="$HOME/$x" && break; done; fi
      T=${T%/}; [ -n "$T" ] && [ "$T" != "$HOME" ] && [ -d "$T" ] || exit 0
      Z="$T/$2.desktop"; M="$HOME/.local/share/natorworks/schreibtisch"
      if [ "$1" = entfernen ]; then rm -f "$Z" "$M/$2"; exit 0; fi
      [ -e "$M/$2" ] && exit 0
      [ -e "$Z" ] || cp "/usr/share/applications/$2.desktop" "$Z" || exit 0
      chmod 755 "$Z"; mkdir -p "$M" && : > "$M/$2"
      gio set "$Z" metadata::trusted true
      gio set -t string "$Z" metadata::xfce-exe-checksum "$(sha256sum "$Z" | cut -d" " -f1)"
    ' sh "$1" "io.github.gravinator" >/dev/null 2>&1
  done
  exit 0
)
case "$1" in configure|1|2) schreibtisch anlegen || : ;; remove|0) schreibtisch entfernen || : ;; esac
