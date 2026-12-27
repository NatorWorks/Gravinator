# Neue Version veröffentlichen

1. Versionsnummer in `CMakeLists.txt`, `packaging/build.sh`, `data/io.github.gravinator.metainfo.xml`, `CHANGELOG.md` und `THIRD-PARTY.md` erhöhen, Pakete bauen.
2. Auf GitHub unter „Releases“ eine Veröffentlichung mit der Versionsnummer als Tag anlegen, z. B. `v1.0.1`. Ohne Nummer im Tag finden die Programme das Update nicht.
3. Setup, AppImage, .deb und .rpm mit unveränderten Namen anhängen, dazu den Quelltext. Das Archiv mit den fremden Quelltexten nur, wenn sich Bibliotheken geändert haben (dann Verweis in `THIRD-PARTY.md` anpassen). Der Release, auf den `THIRD-PARTY.md` verweist, muss online bleiben.
4. Als „Latest release“ veröffentlichen, nicht als Entwurf oder „Pre-release“.

Der Beschreibungstext erscheint im Update-Fenster des Programms. Anderes Projekt als Quelle der Updates: `cmake -DOE_UPDATE_REPO=Benutzername/Projekt …`
