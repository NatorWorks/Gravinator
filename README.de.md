# Gravinator

[English](README.md) | **Deutsch**

Freie Software zum Gravieren und Schneiden mit GRBL-Lasern unter Linux und Windows. Native Anwendung in C++ mit Qt 6, Oberfläche auf Deutsch und Englisch.

![Gravinator](docs/de-1-entwurf.png)

## Funktionen

- Bilder, Texte, SVG, DXF und G-Code importieren, anordnen und gravieren oder schneiden
- Laserstärke, Tempo und Durchgänge für jedes Objekt einzeln, Vorschau des Laserwegs
- Schwaches Fokuslicht mit einem Klick, Z-Achse von Hand bewegen
- Rahmen abfahren, Materialtest, Maße kalibrieren, Rückfahrt zum Nullpunkt
- GRBL-Update für Steuerungen mit ATmega328P, mit Sicherung der alten Firmware
- Updates des Programms direkt von hier, erst nach einem Klick

## Neu: Fräsen mit Carvinator

**Seit Version 1.1:** Gravinator kann jetzt auch fräsen. Mit einem Klick auf **Laser | Fräse** oben rechts öffnet sich Carvinator für die CNC 3018 und ähnliche GRBL-Maschinen.

- Ausschneiden mit Haltestegen, V-Schrift, Taschen, Bohrungen und Platinen (Gerber- und Bohrdateien)
- 3D-Reliefs aus Bildern; eine KI macht aus Fotos eine Höhenkarte, ganz ohne Internet
- Vorschau des fertigen Werkstücks mit Fräsern und Dauer
- Geführtes Einstellen der Höhe mit einem Blatt Papier

| Schild entwerfen | So sieht das fertige Werkstück aus |
|---|---|
| ![Carvinator: Schild entwerfen](docs/de-6-carvinator.png) | ![Vorschau des gefrästen Schilds](docs/de-7-fraes-vorschau.png) |

![3D-Relief aus einem Foto](docs/de-8-relief.png)

## Bilder

| Vorschau: braun ist graviert, blau sind Leerfahrten | Laufende Gravur mit Fortschritt |
|---|---|
| ![Vorschau: braun ist graviert, blau sind Leerfahrten](docs/de-2-vorschau.png) | ![Laufende Gravur mit Fortschritt](docs/de-3-gravur.png) |

| GRBL-Update | Materialtest |
|---|---|
| ![GRBL-Update](docs/de-4-grbl-update.png) | ![Materialtest](docs/de-5-materialtest.png) |

## Installieren

Alle Dateien: [neueste Version](https://github.com/NatorWorks/Gravinator/releases/latest)

| System | Datei und Befehl |
|---|---|
| Windows 10 / 11 (64 Bit) | `Gravinator-VERSION-Setup.exe` doppelklicken |
| Debian 12+, Ubuntu 22.04+, Linux Mint 21+ | `sudo dpkg -i gravinator_VERSION_amd64.deb` |
| Fedora | `sudo rpm -Uvh gravinator-VERSION-1.x86_64.rpm` |
| Andere (AppImage) | `chmod +x Gravinator-VERSION-x86_64.AppImage`, dann starten |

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

## Carvinator: Fräsen mit der CNC 3018

Oben rechts zwischen **Laser** und **Fräse** umschalten. **Vorher den Stecker des Lasers abziehen**, denn Laser und Spindel hängen am selben Ausgang der Steuerung.

1. **Werkstück:** Material, Größe und Dicke eintragen.
2. **Was soll gefräst werden?** Objekt anklicken: Ausschneiden, Öffnung, Linie, Schrift, Tasche, Bohren, 3D-Relief oder Leiterbahnen (Gerber- und Bohrdateien).
3. **Nullpunkt:** Fräser über die vordere linke Ecke fahren und setzen.
4. **Fräsen starten:** Das Programm nennt den Fräser und hilft, die Höhe mit einem Blatt Papier einzustellen.

## Updates

**Hilfe → Nach Updates suchen** fragt die Veröffentlichungen von https://github.com/NatorWorks/Gravinator ab. Beim Start sucht Gravinator selbst nach (abschaltbar im selben Fenster). Installiert wird erst nach einem Klick: Unter Windows startet der Installer, das AppImage ersetzt sich selbst, bei .deb und .rpm wird das Passwort abgefragt. Jede Datei wird vorher mit der Prüfsumme von GitHub verglichen.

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

## Spenden

Der Knopf mit der Kaffeetasse im Programm öffnet die PayPal-Spendenseite von Sascha Pape im Browser.

## Sicherheit

Laserlicht kann die Augen dauerhaft schädigen und Feuer auslösen. Immer Schutzbrille für die Wellenlänge des Lasers tragen, für Absaugung sorgen und den Laser nie unbeaufsichtigt laufen lassen. Das Programm wird ohne Gewährleistung bereitgestellt (siehe Lizenz).

## Lizenz

© 2026 Sascha Pape, GPL-3.0-or-later, siehe [LICENSE](LICENSE). Mitgelieferte fremde Bestandteile, ihre Lizenzen und Quelltexte: [THIRD-PARTY.md](THIRD-PARTY.md). Teile des Programmcodes, der Texte und der Paketskripte wurden mit KI-Unterstützung (Claude) erstellt.

Gravinator ist ein unabhängiges Projekt und steht in keiner Verbindung zu den Entwicklern von GRBL, Qt oder den Herstellern der Laser.
