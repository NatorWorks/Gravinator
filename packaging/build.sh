#!/bin/bash
# Creates self-contained .deb, .rpm and AppImage in dist/. Expects a finished build in b/.
# QT = folder with Qt libs (PySide6 wheel, "PySide6/Qt"), XCB = folder with xcb helper libs, RUNTIME = AppImage runtime
set -e
: "${QT:?}" "${XCB:?}" "${RUNTIME:?}" "${FALLBACK:?}"
cd "$(dirname "$0")/.."; ROOT=$PWD; V=1.1.1; OUT=$ROOT/dist; W=$(mktemp -d); mkdir -p "$OUT"
grep -aq "$V" b/gravinator && [ -z "$(find src CMakeLists.txt -newer b/gravinator)" ] || { echo "b/gravinator is outdated, build first"; exit 1; }
D=$W/deb; DESTDIR=$D cmake --install b --prefix /usr --strip >/dev/null
# catalog entry: software managers search only the catalog, not the list of installed programs
mkdir -p $D/usr/share/swcatalog/xml
{ echo '<?xml version="1.0" encoding="UTF-8"?>'; echo '<components version="0.14" origin="gravinator">'; python3 packaging/catalog.py data/io.github.gravinator.metainfo.xml; echo '</components>'; } > $D/usr/share/swcatalog/xml/gravinator.xml
for i in 48 64 128 256; do mkdir -p $D/usr/share/icons/hicolor/${i}x$i/apps; rsvg-convert -w $i -h $i data/icon.svg -o $D/usr/share/icons/hicolor/${i}x$i/apps/gravinator.png; done
mkdir -p $D/usr/share/doc/gravinator $D/usr/share/man/man1 $D/DEBIAN
[ -d $D/usr/lib/udev ] || { mkdir -p $D/usr/lib; }
cat > $D/usr/share/doc/gravinator/copyright <<C
Format: https://www.debian.org/doc/packaging-manuals/copyright-format/1.0/
Upstream-Name: Gravinator

Files: *
Copyright: 2026 Gravinator
License: GPL-3+

Files: firmware/*
Copyright: 2011-2016 Sungeun K. Jeon for Gnea Research LLC, 2009-2011 Simen Svale Skogsrud
License: GPL-3+
Comment: GRBL 1.1h, https://github.com/gnea/grbl

Files: third_party/clipper2/*
Copyright: 2010-2024 Angus Johnson
License: BSL-1.0
Comment: Clipper2 1.5.4, https://github.com/AngusJohnson/Clipper2

Files: usr/lib/gravinator/models/depth.bin
Copyright: 2024 Lihe Yang and the Depth Anything V2 authors
License: Apache-2.0
Comment: Depth Anything V2 Small, weights converted to 8 bit

Files: usr/lib/gravinator/fallback/* usr/lib/gravinator/lib/* usr/lib/gravinator/plugins/*
Copyright: The Qt Company Ltd., GNOME, FreeType, Unicode Inc., X.Org and Wayland contributors
License: LGPL-3 and ICU and MIT and others
Comment: Qt 6.8.3, ICU 73, xcb-util, libxkbcommon, Wayland, unmodified except
 for the library search path. License texts in /usr/lib/gravinator/licenses.
 The libraries are separate files and can be replaced.

License: GPL-3+
 On Debian systems the full text is in /usr/share/common-licenses/GPL-3.
C
printf 'gravinator (%s) stable; urgency=medium\n\n  * Fokuslicht beim Rahmenfahren auch ohne Lasermodus\n\n -- Gravinator <noreply@localhost>  Fri, 01 Jan 2027 08:00:00 +0100\n' $V | gzip -9n > $D/usr/share/doc/gravinator/changelog.gz
printf '.TH GRAVINATOR 1 2026-12-24\n.SH NAME\ngravinator \\- engrave and cut with GRBL lasers\n.SH SYNOPSIS\n.B gravinator\n[\\fIfile\\fR ...]\n.SH DESCRIPTION\nOpens projects (.gravi), images, SVG, DXF and G-code files.\n' | gzip -9n > $D/usr/share/man/man1/gravinator.1.gz
# Qt and helper libraries, shared by all three packages
B=$D/usr/lib/gravinator; mkdir -p $B/{bin,lib,plugins,translations,licenses}; mv $D/usr/bin/gravinator $B/bin/; install -m 755 packaging/gravinator.sh $B/gravinator.sh; ln -s ../lib/gravinator/gravinator.sh $D/usr/bin/gravinator
for f in $FALLBACK/*; do install -D -m 644 $f $B/fallback/$(basename $f)/$(basename $f); done
for l in Core Gui Widgets Svg Network DBus XcbQpa WaylandClient OpenGL WaylandEglClientHwIntegration WlShellIntegration; do [ -e $QT/lib/libQt6$l.so.6 ] && cp -L $QT/lib/libQt6$l.so.6 $B/lib/; done
cp -L $QT/lib/libicu*.so.?? $B/lib/; cp -L $XCB/*.so.* $B/lib/
for p in platforms/libqxcb.so platforms/libqwayland-generic.so platforms/libqwayland-egl.so imageformats/libq{jpeg,gif,webp,svg}.so iconengines/libqsvgicon.so xcbglintegrations wayland-shell-integration wayland-decoration-client wayland-graphics-integration-client tls/libqopensslbackend.so platformthemes/libqxdgdesktopportal.so platforminputcontexts/lib{composeplatforminputcontextplugin,ibusplatforminputcontextplugin}.so; do [ -e $QT/plugins/$p ] && mkdir -p $B/plugins/$(dirname $p) && cp -r $QT/plugins/$p $B/plugins/$(dirname $p)/; done
cp $QT/translations/qtbase_de.qm $B/translations/ 2>/dev/null || true
patchelf --set-rpath '$ORIGIN/../lib' $B/bin/gravinator; for f in $B/lib/*.so*; do patchelf --set-rpath '$ORIGIN' $f; done; find $B/plugins -name '*.so' -exec patchelf --set-rpath '$ORIGIN/../../lib' {} +
printf '[Paths]\nPrefix = ..\nPlugins = plugins\nTranslations = translations\n' > $B/bin/qt.conf
strip --strip-unneeded $B/lib/*.so* 2>/dev/null || true
cp packaging/licenses/* packaging/LICENSES-THIRD-PARTY.txt THIRD-PARTY.md $B/licenses/
cp -a $D $W/rpmroot; rm -rf $W/rpmroot/DEBIAN $W/rpmroot/usr/share/doc
cat > $D/DEBIAN/control <<C
Package: gravinator
Version: $V
Section: graphics
Priority: optional
Architecture: amd64
Installed-Size: $(du -sk $D/usr | cut -f1)
Maintainer: Gravinator <noreply@localhost>
Depends: libc6 (>= 2.35)
Conflicts: open-engraver
Replaces: open-engraver
Description: Engrave and cut with GRBL lasers
 Prepares images, text, SVG, DXF and G-code and controls lasers with GRBL
 firmware: power and speed per object, focus light, framing, path preview,
 material test, calibration and firmware update for ATmega328P boards.
 Includes a milling mode for small CNC routers such as the 3018.
C
printf '#!/bin/sh\nset -e\nif [ "$1" = configure ] && [ -d /run/udev ]; then\n  udevadm control --reload || true\n  udevadm trigger --subsystem-match=tty || true\nfi\n' > $D/DEBIAN/postinst; chmod 755 $D/DEBIAN/postinst
cat > $D/DEBIAN/prerm <<'C'
#!/bin/sh
set -e
if [ "$1" = remove ]; then
  # copies made by "Set up USB access" in the program
  rm -f /etc/udev/rules.d/70-gravinator.rules /etc/udev/rules.d/70-open-engraver.rules
  if [ -d /run/udev ]; then udevadm control --reload || true; fi
fi
C
chmod 755 $D/DEBIAN/prerm
# desktop icon for logged-in users
sed -i '1r packaging/schreibtisch.sh' $D/DEBIAN/postinst; { echo '#!/bin/sh'; cat packaging/schreibtisch.sh; } > $D/DEBIAN/postrm; chmod 755 $D/DEBIAN/postrm
find $D -type d -exec chmod 755 {} +; (cd $D && find usr -type f -exec md5sum {} + > DEBIAN/md5sums)
dpkg-deb --root-owner-group -Zxz --build $D "$OUT/gravinator_${V}_amd64.deb" >/dev/null
# rpm
cat > $W/oe.spec <<C
Name: gravinator
Version: $V
Release: 1
Summary: Engrave and cut with GRBL lasers
License: GPL-3.0-or-later
AutoReq: no
Requires: glibc >= 2.35
Obsoletes: open-engraver < 2
# the bundled libraries are private
%global __provides_exclude_from ^/usr/lib/gravinator/.*$
%define _build_id_links none
%define __os_install_post %{nil}
%define _binary_payload w19.zstdio
%description
Prepares images, text, SVG, DXF and G-code and controls lasers with GRBL
firmware: power and speed per object, focus light, framing, path preview,
material test, calibration and firmware update for ATmega328P boards.
Includes a milling mode for small CNC routers such as the 3018.
%install
mkdir -p %{buildroot}; cp -a $W/rpmroot/. %{buildroot}/
mkdir -p %{buildroot}/usr/share/licenses/gravinator; cp $ROOT/LICENSE %{buildroot}/usr/share/licenses/gravinator/
%post
if [ -d /run/udev ]; then udevadm control --reload || :; udevadm trigger --subsystem-match=tty || :; fi
%postun
if [ "\$1" = 0 ]; then
  rm -f /etc/udev/rules.d/70-gravinator.rules /etc/udev/rules.d/70-open-engraver.rules
  if [ -d /run/udev ]; then udevadm control --reload || :; fi
fi
%files
/usr/bin/gravinator
/usr/lib/gravinator
%attr(644,root,root) /usr/lib/udev/rules.d/70-gravinator.rules
%attr(644,root,root) /usr/share/applications/io.github.gravinator.desktop
%attr(644,root,root) /usr/share/icons/hicolor/*/apps/gravinator.*
%attr(644,root,root) /usr/share/swcatalog/xml/gravinator.xml
%attr(644,root,root) /usr/share/polkit-1/actions/io.github.gravinator.policy
%attr(644,root,root) /usr/share/man/man1/gravinator.1.gz
%attr(644,root,root) /usr/share/metainfo/io.github.gravinator.metainfo.xml
%attr(644,root,root) /usr/share/mime/packages/gravinator.xml
%dir /usr/share/licenses/gravinator
%license %attr(644,root,root) /usr/share/licenses/gravinator/LICENSE
C
sed -i -e '/^%post$/r packaging/schreibtisch.sh' -e '/^%postun$/r packaging/schreibtisch.sh' $W/oe.spec
rpmbuild -bb --target x86_64 --define "_topdir $W/rpm" --define "_rpmdir $OUT" --define "_rpmfilename %%{NAME}-%%{VERSION}-%%{RELEASE}.%%{ARCH}.rpm" $W/oe.spec >$W/rpm.log 2>&1 || { cat $W/rpm.log; exit 1; }
# AppImage
P=$W/AppDir; mkdir -p $P; cp -a $W/rpmroot/usr $P/; rm -rf $P/usr/lib/udev $P/usr/share/polkit-1 $P/usr/share/swcatalog; rm -f $P/usr/lib/gravinator/uninstall.sh
ln -s usr/lib/gravinator/gravinator.sh $P/AppRun; cp $P/usr/share/applications/io.github.gravinator.desktop $P/usr/share/icons/hicolor/scalable/apps/gravinator.svg $P/; ln -s gravinator.svg $P/.DirIcon
mksquashfs $P $W/fs.squashfs -root-owned -noappend -comp zstd -Xcompression-level 19 -quiet >/dev/null
cat $RUNTIME $W/fs.squashfs > "$OUT/Gravinator-$V-x86_64.AppImage"; chmod +x "$OUT/Gravinator-$V-x86_64.AppImage"
rm -rf $W; ls -la "$OUT"
