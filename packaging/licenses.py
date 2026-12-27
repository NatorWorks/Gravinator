# Collects the license texts of everything that is linked into Qt.  usage: licenses.py <qt source root[,second root]> <mingw/nsis doc root> > LICENSES-THIRD-PARTY.txt
import json, os, sys
RS, D = sys.argv[1].split(','), sys.argv[2]; R = RS[0]
SKIP = ('testlib', 'wasm', 'android', 'gradle', 'cocoa', 'sqlite', 'wintab_', 'tinycbor_', 'dbus-ifaces')
out, seen = [], set()
def add(name, info, text):
    out.append('=' * 78 + f'\n{name}\n{info}\n' + '=' * 78 + '\n\n' + text.strip() + '\n')
def rd(p): return open(p, encoding='utf-8', errors='replace').read()
L = R + '/qtbase/LICENSES/'
add('Qt 6', 'Copyright (C) The Qt Company Ltd. and other contributors. Used under LGPL-3.0 / GPL-3.0.\nhttps://download.qt.io/archive/qt/', rd(L + 'LGPL-3.0-only.txt'))
for R, mod in [(r, x) for r in RS for x in ('qtbase', 'qtsvg', 'qtimageformats', 'qtwayland')]:
    for dp, _, fs in sorted(os.walk(f'{R}/{mod}/src')):
        if 'qt_attribution.json' not in fs or any(s in dp for s in SKIP): continue
        j = json.loads(rd(dp + '/qt_attribution.json'), strict=False)
        for a in j if isinstance(j, list) else [j]:
            base = os.path.join(dp, a.get('Path', '')) if os.path.isdir(os.path.join(dp, a.get('Path', ''))) else dp
            fl = a.get('LicenseFiles') or a.get('LicenseFile') or []
            fl = fl if isinstance(fl, list) else fl.split()
            c = a.get('Copyright', ''); c = '\n'.join(c) if isinstance(c, list) else c
            t = ''
            for f in fl:
                p = next((q for q in (os.path.join(base, f), os.path.join(dp, f)) if os.path.isfile(q)), None)
                if p: t += rd(p) + '\n'
            if not t:
                for i in a.get('LicenseId', '').replace('(', ' ').replace(')', ' ').split():
                    t += next((rd(f'{r}/{m}/LICENSES/{i}.txt') + '\n' for r in (R, *RS) for m in (mod, 'qtbase') if os.path.isfile(f'{r}/{m}/LICENSES/{i}.txt')), '')
            key = (a['Name'], ' '.join((t + c).split()))
            if key in seen: continue
            seen.add(key)
            if not t: print('no text:', a['Name'], a.get('LicenseId'), file=sys.stderr)
            add(a['Name'], f"{c}\nLicense: {a.get('License', '')}\n{a.get('Homepage', '')} {a.get('Version', '')}", t or 'See license name above.')
for n, p in (('MinGW-w64 runtime (Windows version)', 'mingw-w64-common'), ('GCC runtime libraries (Windows version, with GCC Runtime Library Exception)', 'gcc-mingw-w64-base'), ('NSIS (Windows installer)', 'nsis'), ('avr-libc (part of the GRBL firmware)', 'avr-libc')):
    f = f'{D}/{p}/copyright'
    if os.path.isfile(f): add(n, '', rd(f))
    else: print('missing', f, file=sys.stderr)
print('Third-party components in Gravinator. Not every component is part of every package.\n\n' + '\n\n'.join(out))
