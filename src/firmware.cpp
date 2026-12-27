// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Sascha Pape
#include "firmware.h"
#include "serial.h"
#include <QFile>
#include <QElapsedTimer>

static const int FLASH = 32768, PAGE = 128, APP_MAX = 32256; // the last 512 bytes belong to the boot loader

bool readHex(const QByteArray &hex, QByteArray *out, int *size, QString *err) {
    out->fill(char(0xFF), FLASH);
    *size = 0;
    int base = 0;
    bool eof = false, any = false;
    for (const QByteArray &raw : hex.split('\n')) {
        QByteArray l = raw.trimmed();
        if (l.isEmpty())
            continue;
        QByteArray b = QByteArray::fromHex(l.mid(1));
        int sum = 0;
        for (char c : b)
            sum += uchar(c);
        if (l[0] != ':' || b.size() < 5 || l.size() != 1 + 2 * b.size() || uchar(b[0]) + 5 != b.size() || (sum & 255)) {
            *err = L("Beschädigte HEX-Datei (Prüfsumme stimmt nicht)", "Damaged HEX file (checksum mismatch)");
            return false;
        }
        int n = uchar(b[0]), addr = uchar(b[1]) << 8 | uchar(b[2]), t = b[3];
        if (t == 0) {
            for (int i = 0; i < n; ++i) {
                int a = base + addr + i;
                if (a >= FLASH) {
                    *err = L("Die Firmware ist zu groß – sie ist nicht für einen ATmega328P (Uno/Nano) gemacht.",
                             "Firmware too large – it is not made for an ATmega328P (Uno/Nano).");
                    return false;
                }
                (*out)[a] = b[4 + i];
                *size = qMax(*size, a + 1);
                any = true;
            }
        } else if (t == 1) {
            eof = true;
            break;
        } else if (t == 2)
            base = (uchar(b[4]) << 8 | uchar(b[5])) << 4;
        else if (t == 4)
            base = (uchar(b[4]) << 8 | uchar(b[5])) << 16;
    }
    if (!eof || !any) {
        *err = L("HEX-Datei ist unvollständig", "HEX file is incomplete");
        return false;
    }
    // files "with boot loader" also contain the protected area, which is left untouched
    if (*size > APP_MAX) {
        for (int a = APP_MAX; a < FLASH; ++a)
            (*out)[a] = char(0xFF);
        *size = APP_MAX;
    }
    while (*size > 0 && uchar((*out)[*size - 1]) == 0xFF)
        --*size;
    return true;
}
QByteArray writeHex(const QByteArray &f, int size) {
    QByteArray o;
    for (int a = 0; a < size; a += 16) {
        int n = qMin(16, size - a);
        QByteArray r;
        r += char(n);
        r += char(a >> 8);
        r += char(a & 255);
        r += char(0);
        r += f.mid(a, n);
        int s = 0;
        for (char c : r)
            s += uchar(c);
        r += char(-s);
        o += ':' + r.toHex().toUpper() + "\r\n";
    }
    return o + ":00000001FF\r\n";
}

bool Flasher::cmd(const QByteArray &c, int answer, QByteArray *data, int ms) {
    QByteArray t = c + char(0x20);
    int off = 0;
    QElapsedTimer e;
    e.start();
    while (off < t.size() && e.elapsed() < 1000) {
        int n = portWrite(fd, t.constData() + off, t.size() - off);
        if (n > 0)
            off += n;
        else {
            portWait(fd, true, 50);
            msleep(1);
        }
    }
    QByteArray r;
    e.restart();
    while (r.size() < answer + 2 && e.elapsed() < ms) {
        portWait(fd, false, 20);
        char b[300];
        int n = portRead(fd, b, qMin<int>(sizeof b, answer + 2 - r.size()));
        if (n > 0)
            r.append(b, n);
    }
    if (r.size() != answer + 2 || uchar(r[0]) != 0x14 || uchar(r[answer + 1]) != 0x10)
        return false;
    if (data)
        *data = r.mid(1, answer);
    return true;
}
bool Flasher::sync(int baud) {
    QString err;
    if (fd >= 0) {
        closePort(fd);
        msleep(50);
    }
    fd = openPort(port, baud, &err);
    if (fd < 0) {
        message = err;
        return false;
    }
    pulseReset(fd);
    for (int i = 0; i < 8; ++i) {
        char b[256];
        while (portRead(fd, b, sizeof b) > 0) {
        }
        if (cmd(QByteArray(1, 0x30), 0, nullptr, 150)) {
            rate = baud;
            msleep(20);
            while (portRead(fd, b, sizeof b) > 0) {
            }
            return true;
        }
    }
    message = L("Der Bootloader antwortet nicht. Diese Update-Funktion passt nur zu Steuerungen mit ATmega328P (Arduino Uno/Nano "
                "und baugleiche Laserplatinen) mit Bootloader.",
                "The boot loader does not answer. This update works only with ATmega328P controllers (Arduino Uno/Nano and "
                "compatible laser boards) that have a boot loader.");
    return false;
}
// A lost byte on the USB line must not end the update: get back in step with the boot loader, then repeat the page
bool Flasher::recover() {
    // after a garbled command the boot loader starts GRBL, so begin again with a reset; pages already written stay valid
    return sync(rate) && cmd(QByteArray(1, 0x50), 0);
}
bool Flasher::readPage(int a, QByteArray *d) {
    for (int i = 0; i < 4; ++i)
        if ((i == 0 || recover()) && readPageOnce(a, d))
            return true;
    return false;
}
bool Flasher::readPageOnce(int a, QByteArray *d) {
    QByteArray c(1, 0x55);
    c += char((a / 2) & 255);
    c += char((a / 2) >> 8);
    if (!cmd(c, 0))
        return false;
    c = QByteArray(1, 0x74);
    c += char(0);
    c += char(PAGE);
    c += 'F';
    return cmd(c, PAGE, d);
}
void Flasher::run() {
    ok = false;
    bool writing = false;
    auto body = [&]() -> bool {
        emit step(L("Suche Bootloader …", "Looking for the boot loader …"));
        if (!sync(115200)) {
            if (fd < 0)
                return false;
            if (!sync(57600))
                return false;
        }
        QByteArray sig;
        if (!cmd(QByteArray(1, 0x75), 3, &sig)) {
            message = L("Chip-Kennung nicht lesbar", "Cannot read chip signature");
            return false;
        }
        if (sig != QByteArray::fromHex("1e950f") && sig != QByteArray::fromHex("1e9514")) {
            message = L("Anderer Chip gefunden (Kennung %1). Es wurde nichts verändert.",
                        "Different chip found (signature %1). Nothing was changed.")
                          .arg(QString::fromLatin1(sig.toHex()));
            return false;
        }
        if (!cmd(QByteArray(1, 0x50), 0)) {
            message = L("Programmiermodus nicht verfügbar", "Programming mode not available");
            return false;
        }
        if (!backupFile.isEmpty()) {
            emit step(L("Sichere die bisherige Firmware …", "Backing up the current firmware …"));
            QByteArray old;
            for (int a = 0; a < APP_MAX; a += PAGE) {
                QByteArray d;
                if (!readPage(a, &d)) {
                    message = L("Sicherung fehlgeschlagen. Es wurde nichts verändert.", "Backup failed. Nothing was changed.");
                    return false;
                }
                old += d;
                emit progress((a + PAGE) * 100 / APP_MAX);
            }
            int s = old.size();
            while (s > 0 && uchar(old[s - 1]) == 0xFF)
                --s;
            QFile f(backupFile);
            if (!f.open(QIODevice::WriteOnly) || f.write(writeHex(old, s)) < 0 || !f.flush()) {
                message = L("Sicherungsdatei nicht schreibbar. Es wurde nichts verändert.",
                            "Cannot write the backup file. Nothing was changed.");
                return false;
            }
        }
        if (image.isEmpty())
            return true;
        writing = true;
        emit step(L("Übertrage GRBL – bitte nicht ausstecken …", "Writing GRBL – please do not unplug …"));
        int pages = (size + PAGE - 1) / PAGE;
        for (int i = 0; i < pages; ++i) {
            int a = i * PAGE;
            QByteArray c(1, 0x55);
            c += char((a / 2) & 255);
            c += char((a / 2) >> 8);
            QByteArray w(1, 0x64);
            w += char(0);
            w += char(PAGE);
            w += 'F';
            w += image.mid(a, PAGE);
            bool done = false;
            for (int t = 0; t < 4 && !done; ++t)
                done = (t == 0 || recover()) && cmd(c, 0) && cmd(w, 0, nullptr, 1500);
            if (!done) {
                message = L("Übertragung bei Adresse %1 abgebrochen", "Transfer failed at address %1").arg(a);
                return false;
            }
            emit progress((i + 1) * 100 / pages);
        }
        emit step(L("Prüfe jedes Byte …", "Verifying every byte …"));
        for (int i = 0; i < pages; ++i) {
            QByteArray d;
            // a second look tells a reading error from a writing error
            if ((!readPage(i * PAGE, &d) || d != image.mid(i * PAGE, PAGE)) &&
                (!readPage(i * PAGE, &d) || d != image.mid(i * PAGE, PAGE))) {
                message = L("Prüfung fehlgeschlagen", "Verification failed");
                return false;
            }
            emit progress((i + 1) * 100 / pages);
        }
        return true;
    };
    ok = body();
    if (ok)
        message.clear();
    if (fd >= 0) {
        cmd(QByteArray(1, 0x51), 0, nullptr, 300);
        closePort(fd);
        fd = -1;
    }
    if (!ok && writing)
        message += L("\nDer Bootloader ist unversehrt: Bitte das Update einfach wiederholen.",
                     "\nThe boot loader is intact: simply run the update again.");
}
