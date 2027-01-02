# Änderungen

## 1.1.3 (02.01.2027)
- Behoben: Der gespeicherte Nullpunkt sprang nach dem Aus- und Einschalten an eine andere Stelle. Gravinator merkt sich jetzt, wo der Kopf steht, und stellt den Nullpunkt beim Verbinden wieder her.
- Neu: Nach „Rahmen abfahren“ fährt der Laserkopf automatisch zum Nullpunkt zurück, wie schon nach dem Gravieren.
- Neu: Auf Wunsch fährt der Laserkopf auch beim Verbinden automatisch zum Nullpunkt.

## 1.1.1 (01.01.2027)
- Behoben: „Rahmen abfahren“ mit Fokuslicht blieb dunkel, wenn der Lasermodus in der Steuerung aus war, zum Beispiel nach dem Fräsen.

## 1.1 (28.12.2026)

### Neu: Carvinator – Fräsen mit der CNC 3018
- Umschalter „Laser | Fräse“ oben rechts.
- Ausschneiden mit Haltestegen, Öffnungen, Linien, V-Schrift, Taschen und Bohrungen.
- 3D-Reliefs aus Bildern. Eine KI macht aus Fotos eine Höhenkarte, ganz ohne Internet.
- Platinen fräsen: Import von Gerber- und Bohrdateien.
- Vorschau des fertigen Werkstücks mit Fräsern und Dauer.
- Vorschläge für Fräser, Tempo und Tiefe je nach Material, eigene Fräser möglich.
- Höhe einstellen mit einem Blatt Papier, auch bei jedem Fräserwechsel.
- Drehzahl von 20 bis 100 % einstellbar, auch während des Fräsens.
- Eigene Einstellungen, zum Beispiel sichere Höhe und Anlaufzeit der Spindel.
- Vor dem Fräsen immer den Stecker des Lasers abziehen.

### Verbessert
- Die Arbeitsfläche gilt für Laser und Fräse gemeinsam. Selbst eingetragene Maße bleiben beim Verbinden erhalten.
- Der Spendenknopf zeigt nur noch eine Kaffeetasse.

## 1.0.1 (27.12.2026)
- Oben links im Fenster stehen jetzt das Programmsymbol und der Name.
- Das Fenster startet jetzt maximiert.
- Bei der Installation entsteht eine Verknüpfung auf dem Schreibtisch.

## 1.0 (27.12.2026)
- Erste offizielle Version. Das Programm entspricht der Testversion 1.4.2, nur die Versionsnummer ist neu.

## Testversionen vor 1.0

### Testversion 1.4.2 (26.12.2026)
- Updates kommen jetzt fest von github.com/NatorWorks/Gravinator, es muss keine Adresse mehr eingetragen werden.
- Der Spendenknopf heißt jetzt „Kaffee spendieren“ (englisch „Donate a coffee“).
- Vollständige Liste aller fremden Bestandteile mit Lizenztexten, auch für den Starter des AppImage. Die Quelltexte gibt es als eigenes Archiv.
- Mitgelieferte Bibliothek expat auf den neuesten Sicherheitsstand gebracht.
- Anleitung auf Deutsch und Englisch.

### Testversion 1.4.1 (26.12.2026)
- Lizenzhinweise aller mitgelieferten Bibliotheken liegen jetzt auch der Windows-Fassung bei, neue Übersicht THIRD-PARTY.md. Am Programm selbst hat sich nichts geändert.

### Testversion 1.4.0 (25.12.2026)
- Neu: Updates über GitHub, unter Hilfe → Nach Updates suchen. Gravinator zeigt die Änderungen, lädt das passende Paket, prüft es und installiert es nach deinem Klick.
- Beim Start wird nachgesehen, ob es eine neue Version gibt (abschaltbar). Während einer Gravur erscheint kein Hinweis. Ohne Internet läuft alles wie bisher.

### Testversion 1.3.0 (25.12.2026)
- Neu: Knopf „Buy me a Coffee“ in der oberen Leiste, im Menü „Hilfe“ und unter „Über Gravinator“. Er öffnet die Spendenseite bei PayPal im Browser. Gravinator selbst geht nicht ins Internet.

### Testversion 1.2.0 (24.12.2026)
- Neu: Gravinator für Windows 10 und 11 (64 Bit) mit Installer und Deinstaller, gleicher Funktionsumfang wie unter Linux.
- Linux und Windows teilen sich denselben Programmcode, Projekte (.gravi) sind austauschbar.

### Testversion 1.1.4 (24.12.2026)
- Neu: Nach dem letzten Durchgang schaltet Gravinator den Laser aus und fährt den Kopf im Eilgang zum Nullpunkt unten links (X0 Y0). Die Z-Achse bewegt sich dabei nicht. Abschaltbar unter Laser → Programm-Einstellungen, ab Werk eingeschaltet.

### Testversion 1.1.3 (24.12.2026)
- Klarere Startposition: „Position: wie gezeichnet“ oder „ab Laserkopf“. Bei „ab Laserkopf“ zeigt ein oranger Rahmen auf der Fläche, wo wirklich graviert wird.
- Jeder Programmstart beginnt mit „wie gezeichnet“.
- Sicherheit: Wurde „solange gedrückt“ genau am Ende einer Fahrt losgelassen, konnte GRBL 1.1h hängen bleiben und das Fokuslicht anlassen. Gravinator fängt das jetzt ab.
- Vor dem Start stehen die genauen Koordinaten in der Rückfrage, mit Warnung, wenn die Arbeitsfläche überschritten wird.

### Testversion 1.1.2 (24.12.2026)
- Wayland und X11 werden beide direkt unterstützt. Ist eines nicht erreichbar oder falsch eingestellt, nimmt Gravinator automatisch das andere.
- Neu: Unter Laser → Programm-Einstellungen → Anzeige lässt sich Wayland oder X11 fest wählen. „Über Gravinator“ zeigt, was gerade benutzt wird.
- „Über Gravinator“ zeigt „© 2026 Sascha Pape“.
- Auf kleinen Bildschirmen startet das Fenster beim ersten Mal maximiert, damit „Pause“ und „Stopp“ sichtbar sind.
- Sicherheit: Verliert das Fenster den Fokus, während eine Fahrtaste gedrückt ist, hält der Laserkopf an.

### Testversion 1.1.1 (24.12.2026)
- Softwaremanager zeigen die Beschreibung nur noch in deiner Sprache und das Symbol richtig an.
- Nach dem Entfernen bleibt auch in der Paketliste von Debian, Ubuntu und Mint kein Eintrag zurück.
- Anleitung: Hinweis zum Absturz von Discover auf Fedora 45 (Fehler in Discover, nicht in Gravinator).

### Testversion 1.1.0 (24.12.2026)
- Neuer Name: Gravinator (bis 1.0.2: „Open Engraver“). Einstellungen und alte Projekte (.oeng) werden übernommen, neue Projekte enden auf .gravi.
- Neu: Deinstallieren direkt im Programm (Hilfe → Gravinator deinstallieren) oder per Rechtsklick auf das Programmsymbol, auf Wunsch samt Einstellungen.
- Vollständige Angaben für Softwaremanager, damit Gravinator dort gefunden und entfernt werden kann.
- Neu: Sprachumschalter Deutsch/Englisch oben rechts (DE | EN) und unter Ansicht → Sprache. Wirkt sofort, Zeichnung und Laserverbindung bleiben erhalten.
- Neu: Z-Achse manuell auf und ab bewegen, mit eigener Schrittweite, eigenem Tempo und Z-Nullpunkt. Tasten: Strg+Bild auf / Strg+Bild ab.
- Das Fokuslicht bleibt beim Bewegen der Z-Achse an, damit sich direkt über die Höhe scharf stellen lässt.
- Die Positionsanzeige zeigt jetzt auch Z.
- „Gravur starten“, „Pause“ und „Stopp“ sind immer sichtbar, auch in kleinen Fenstern.
- GRBL-Update: Gestörte Übertragungen werden automatisch wiederholt.
- Behoben: Bei „solange gedrückt“ konnte der Kopf nach einem sehr kurzen Klick weiterfahren.

### Testversion 1.0.2 (24.12.2026)
- Auch die Grundbibliotheken (Grafik, Schrift, X11, Wayland) liegen bei. Sie werden nur benutzt, wenn sie im System fehlen.
- Die Pakete verlangen außer glibc keine anderen Pakete mehr.

### Testversion 1.0.1 (24.12.2026)
- .deb und .rpm enthalten jetzt Qt und alle Zusatzbibliotheken. Bei der Installation wird nichts mehr aus dem Internet geladen.

### Testversion 1.0.0 (24.12.2026)
- Erste Version
