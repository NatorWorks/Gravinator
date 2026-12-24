<img width="1319" height="893" alt="Screenshot 2026-12-25 000540" src="https://github.com/user-attachments/assets/8454ca0a-0997-4514-9b31-631f10d6540a" />
# Gravinator

Gravieren und Schneiden mit GRBL-Lasern unter Linux und Windows. Native Anwendung in C++ mit Qt 6. Lizenz: GPL 3 oder neuer.

## Installieren

| System | Befehl |
|---|---|
| Windows 10 / 11 (64 Bit) | `Gravinator-1.2.0-Setup.exe` doppelklicken |
| Debian 12+, Ubuntu 22.04+, Linux Mint 21+ | `sudo dpkg -i gravinator_1.2.0_amd64.deb` |
| Fedora | `sudo rpm -Uvh gravinator-1.2.0-1.x86_64.rpm` |
| Andere (AppImage) | `chmod +x Gravinator-1.2.0-x86_64.AppImage`, dann starten |

Alle Pakete sind vollständig: Qt, Bildformate und GRBL-Firmware sind enthalten, es wird nichts aus dem Internet nachgeladen. Die Pakete verlangen keine anderen Pakete; auch Grundbibliotheken, die im System fehlen, bringen sie mit.

Nur AppImage: Damit der Laser ohne Administratorrechte erreichbar ist, einmal **Laser → USB-Zugriff einrichten** wählen und das USB-Kabel neu einstecken. Die Pakete erledigen das selbst.

## Erste Schritte

1. Schutzbrille für die Wellenlänge des Lasers aufsetzen.
2. USB-Kabel anschließen, **Verbinden**. Die Baudrate wird automatisch gefunden.
3. **Fokuslicht einschalten**: Der Laser leuchtet ganz schwach (Vorgabe 1 %), bis der Punkt scharf gestellt ist. Er geht nach 120 Sekunden von selbst aus. Bei motorisierter Höhe mit **Z auf** und **Z ab** scharf stellen, das Licht bleibt dabei an. Fährt Z verkehrt herum: Laser → GRBL-Einstellungen, `$3` um 4 erhöhen (oder verringern, wenn die 4 schon enthalten ist).
4. Laserkopf an die linke untere Ecke des Materials fahren, **Nullpunkt hier**.
5. Datei importieren, **Laserstärke** und **Tempo** einstellen.
6. **Rahmen abfahren**, dann **Gravur starten**.

Werte für neues Material: **Laser → Materialtest erstellen**.

## Deinstallieren

- **Im Programm:** Hilfe → Gravinator deinstallieren. Auf Wunsch werden auch Einstellungen und Firmware-Sicherungen gelöscht. Geht auch per Rechtsklick auf das Programmsymbol.
- **Softwaremanager:** nach „Gravinator“ suchen, dann „Entfernen“. Erscheint es nach der Installation noch nicht, den Softwaremanager einmal schließen und die Paketliste neu laden.
- **Terminal:** `sudo apt purge gravinator` (Debian, Ubuntu, Mint) oder `sudo dnf remove gravinator` (Fedora)

**Fedora 45 mit Discover 6.8.4:** Discover stürzt dort zurzeit beim Entfernen von RPM-Paketen ab, egal welches Programm entfernt wird (KDE-Fehler 530083). Nimm so lange den Weg über das Programm oder das Terminal.

Projekte und Bilder bleiben immer erhalten.

## Sprache

Oben rechts mit **DE | EN** zwischen Deutsch und Englisch umschalten.

Nach der Gravur fährt der Kopf bei ausgeschaltetem Laser zum Nullpunkt zurück. Abschalten: **Laser → Programm-Einstellungen → Nach der Gravur zum Nullpunkt zurückfahren**.

## Windows

- **Warnung beim Installieren:** Der Installer ist nicht mit einem gekauften Zertifikat signiert. Windows zeigt deshalb „Der Computer wurde durch Windows geschützt“. Auf „Weitere Informationen“ und „Trotzdem ausführen“ klicken.
- **Laser erscheint nicht:** Steht er im Geräte-Manager unter „Andere Geräte“, fehlt der USB-Treiber (meist CH340). Windows Update bietet ihn unter „Optionale Updates“ an.
- **Entfernen:** Einstellungen → Apps → Gravinator → Deinstallieren, oder im Programm unter Hilfe.

## Hilfe bei Problemen

- **Es wird immer am Nullpunkt oder am Laserkopf graviert:** Im Feld Auftrag „Position: wie gezeichnet“ wählen.
- **Laser erscheint nicht (CH340):** Auf manchen Systemen belegt `brltty` (Dienst für Braillezeilen) den Anschluss. Wer keine Braillezeile nutzt: `sudo apt remove brltty`, dann USB neu einstecken.
- **Dunkle Punkte beim Gravieren:** Der Lasermodus `$32` muss 1 sein. Gravinator bietet das beim Start an.
- **Maße stimmen nicht:** Laser → Maße kalibrieren.
- **Zeilen hin und zurück sind versetzt:** Laser → Programm-Einstellungen → Versatz der Rückzeilen.

## Wayland und X11

Beides ist eingebaut und wird automatisch gewählt. Bei Anzeigeproblemen unter **Laser → Programm-Einstellungen → Anzeige** fest umstellen. Startet das Fenster gar nicht: `QT_QPA_PLATFORM=xcb gravinator`.

## GRBL aktualisieren

Geht direkt über USB für Steuerungen mit ATmega328P und Bootloader (Arduino Uno/Nano und baugleiche Laserplatinen). Vor dem Schreiben wird der Chip geprüft und die alte Firmware gesichert (`~/.local/share/gravinator/gravinator/firmware`). ESP32- und STM32-Steuerungen werden bedient, aber nicht aktualisiert.

## Selbst bauen

Windows-Fassung: siehe packaging/windows/BUILD.md.

    sudo apt install g++ cmake qt6-base-dev libqt6svg6-dev libgl1-mesa-dev
    cmake -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build -j
