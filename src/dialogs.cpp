// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Sascha Pape
#include "dialogs.h"
#include "firmware.h"
#include "serial.h"
#include <QtNetwork>
#include <QtWidgets>

static QDialogButtonBox *okCancel(QDialog *d) {
    auto *b = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    QObject::connect(b, &QDialogButtonBox::accepted, d, &QDialog::accept);
    QObject::connect(b, &QDialogButtonBox::rejected, d, &QDialog::reject);
    return b;
}
static QDoubleSpinBox *num(double lo, double hi, double v, int dec, const QString &s = {}) {
    auto *x = new QDoubleSpinBox;
    x->setRange(lo, hi);
    x->setDecimals(dec);
    x->setValue(v);
    x->setSuffix(s);
    return x;
}

bool textDialog(QWidget *p, Obj *o, double *height) {
    QDialog d(p);
    d.setWindowTitle(L("Text", "Text"));
    d.resize(460, 380);
    auto *v = new QVBoxLayout(&d);
    auto *t = new QPlainTextEdit(o->text);
    auto *f = new QFontComboBox;
    f->setCurrentFont(QFont(o->family));
    auto *b = new QCheckBox(L("Fett", "Bold")), *i = new QCheckBox(L("Kursiv", "Italic"));
    b->setChecked(o->bold);
    i->setChecked(o->italic);
    auto *h = num(0.5, 1000, *height, 2, " mm");
    auto *a = new QComboBox;
    a->addItems({L("Links", "Left"), L("Mitte", "Center"), L("Rechts", "Right")});
    a->setCurrentIndex(o->align);
    auto upd = [=] {
        QFont q = f->currentFont();
        q.setPointSize(20);
        q.setBold(b->isChecked());
        q.setItalic(i->isChecked());
        t->setFont(q);
    };
    upd();
    QObject::connect(f, &QFontComboBox::currentFontChanged, &d, upd);
    QObject::connect(b, &QCheckBox::toggled, &d, upd);
    QObject::connect(i, &QCheckBox::toggled, &d, upd);
    v->addWidget(t, 1);
    auto *r = new QHBoxLayout;
    r->addWidget(f, 1);
    r->addWidget(b);
    r->addWidget(i);
    v->addLayout(r);
    auto *r2 = new QHBoxLayout;
    r2->addWidget(new QLabel(L("Schriftgröße", "Font size")));
    r2->addWidget(h);
    r2->addWidget(a);
    r2->addStretch();
    v->addLayout(r2);
    v->addWidget(okCancel(&d));
    t->setFocus();
    if (!d.exec())
        return false;
    o->text = t->toPlainText();
    o->family = f->currentFont().family();
    o->bold = b->isChecked();
    o->italic = i->isChecked();
    o->align = a->currentIndex();
    *height = h->value();
    return true;
}

QString settingName(int n) {
    static const QMap<int, QPair<const char *, const char *>> m{
        {0, {"Länge Schrittimpuls (µs)", "Step pulse time (µs)"}},
        {1, {"Motor-Haltezeit (ms, 255 = immer an)", "Step idle delay (ms, 255 = always on)"}},
        {2, {"Schrittsignal umkehren (Maske)", "Step invert (mask)"}},
        {3, {"Achsrichtung umkehren (0–7: 1=X, 2=Y, 4=Z)", "Direction invert (0–7: 1=X, 2=Y, 4=Z)"}},
        {4, {"Motorfreigabe umkehren", "Invert step enable"}},
        {5, {"Endschalter umkehren", "Invert limit pins"}},
        {6, {"Messtaster umkehren", "Invert probe pin"}},
        {10, {"Statusbericht (Maske)", "Status report (mask)"}},
        {11, {"Kurvenabweichung (mm)", "Junction deviation (mm)"}},
        {12, {"Bogentoleranz (mm)", "Arc tolerance (mm)"}},
        {13, {"Bericht in Zoll", "Report in inches"}},
        {20, {"Soft-Limits", "Soft limits"}},
        {21, {"Hard-Limits (Endschalter)", "Hard limits"}},
        {22, {"Referenzfahrt aktiv", "Homing enabled"}},
        {23, {"Richtung Referenzfahrt (Maske)", "Homing direction (mask)"}},
        {24, {"Referenzfahrt langsam (mm/min)", "Homing feed (mm/min)"}},
        {25, {"Referenzfahrt schnell (mm/min)", "Homing seek (mm/min)"}},
        {26, {"Entprellung (ms)", "Homing debounce (ms)"}},
        {27, {"Abstand zum Endschalter (mm)", "Homing pull-off (mm)"}},
        {30, {"S-Wert für volle Laserleistung", "S value for full laser power"}},
        {31, {"S-Wert für kleinste Laserleistung", "S value for minimum laser power"}},
        {32, {"Lasermodus", "Laser mode"}},
        {100, {"X Schritte/mm", "X steps/mm"}},
        {101, {"Y Schritte/mm", "Y steps/mm"}},
        {102, {"Z Schritte/mm", "Z steps/mm"}},
        {110, {"X Höchsttempo (mm/min)", "X max rate (mm/min)"}},
        {111, {"Y Höchsttempo (mm/min)", "Y max rate (mm/min)"}},
        {112, {"Z Höchsttempo (mm/min)", "Z max rate (mm/min)"}},
        {120, {"X Beschleunigung (mm/s²)", "X acceleration (mm/s²)"}},
        {121, {"Y Beschleunigung (mm/s²)", "Y acceleration (mm/s²)"}},
        {122, {"Z Beschleunigung (mm/s²)", "Z acceleration (mm/s²)"}},
        {130, {"X Arbeitsweg (mm)", "X travel (mm)"}},
        {131, {"Y Arbeitsweg (mm)", "Y travel (mm)"}},
        {132, {"Z Arbeitsweg (mm)", "Z travel (mm)"}}};
    auto i = m.find(n);
    return i == m.end() ? QString() : L(i->first, i->second);
}
static QByteArray fmt(double v) {
    QByteArray s = QByteArray::number(v, 'f', 3);
    while (s.endsWith('0'))
        s.chop(1);
    if (s.endsWith('.'))
        s.chop(1);
    return s;
}

static void writeSettings(MainWindow *w, const GrblSettings &s) {
    if (s.isEmpty())
        return;
    for (auto i = s.begin(); i != s.end(); ++i)
        w->mc.command("$" + QByteArray::number(i.key()) + "=" + fmt(i.value()));
    w->mc.command("$$");
}

void grblDialog(MainWindow *w) {
    if (w->mc.jobActive())
        return;
    QDialog d(w);
    d.setWindowTitle(L("GRBL-Einstellungen", "GRBL settings"));
    d.resize(560, 640);
    auto *v = new QVBoxLayout(&d);
    auto *t = new QTableWidget(w->grbl.size(), 3);
    t->setHorizontalHeaderLabels({"$", L("Bedeutung", "Meaning"), L("Wert", "Value")});
    t->verticalHeader()->hide();
    t->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    t->setColumnWidth(0, 50);
    t->setColumnWidth(2, 110);
    int r = 0;
    for (auto i = w->grbl.begin(); i != w->grbl.end(); ++i, ++r) {
        auto *a = new QTableWidgetItem("$" + QString::number(i.key())), *b = new QTableWidgetItem(settingName(i.key()));
        for (auto *x : {a, b})
            x->setFlags(Qt::ItemIsEnabled);
        a->setData(Qt::UserRole, i.key());
        t->setItem(r, 0, a);
        t->setItem(r, 1, b);
        t->setItem(r, 2, new QTableWidgetItem(QString::fromLatin1(fmt(i.value()))));
    }
    v->addWidget(t);
    auto *h = new QHBoxLayout;
    auto *ex = new QPushButton(L("In Datei sichern …", "Save to file …")),
         *im = new QPushButton(L("Aus Datei laden …", "Load from file …"));
    h->addWidget(ex);
    h->addWidget(im);
    h->addStretch();
    v->addLayout(h);
    auto *bb = okCancel(&d);
    bb->button(QDialogButtonBox::Ok)->setText(L("Änderungen schreiben", "Write changes"));
    v->addWidget(bb);
    QObject::connect(ex, &QPushButton::clicked, &d, [&] {
        QString f = QFileDialog::getSaveFileName(&d, {}, QDir::homePath() + "/grbl-einstellungen.txt");
        if (f.isEmpty())
            return;
        QSaveFile o(f);
        if (o.open(QIODevice::WriteOnly)) {
            for (int i = 0; i < t->rowCount(); ++i)
                o.write((t->item(i, 0)->text() + "=" + t->item(i, 2)->text() + "\n").toUtf8());
            o.commit();
        }
    });
    QObject::connect(im, &QPushButton::clicked, &d, [&] {
        QString f = QFileDialog::getOpenFileName(&d);
        QFile o(f);
        if (f.isEmpty() || !o.open(QIODevice::ReadOnly))
            return;
        for (auto &l : o.readAll().split('\n')) {
            int e = l.indexOf('=');
            if (e < 2)
                continue;
            for (int i = 0; i < t->rowCount(); ++i)
                if (t->item(i, 0)->text().toLatin1() == l.left(e).trimmed()) {
                    bool ok;
                    double x = l.mid(e + 1).trimmed().split(' ')[0].toDouble(&ok);
                    if (ok)
                        t->item(i, 2)->setText(QString::fromLatin1(fmt(x)));
                }
        }
    });
    if (!d.exec())
        return;
    GrblSettings c;
    for (int i = 0; i < t->rowCount(); ++i) {
        int n = t->item(i, 0)->data(Qt::UserRole).toInt();
        bool ok;
        double x = t->item(i, 2)->text().trimmed().replace(',', '.').toDouble(&ok);
        if (ok && std::fabs(x - w->grbl[n]) > 1e-6)
            c[n] = x;
    }
    writeSettings(w, c);
}

void calibrateDialog(MainWindow *w) {
    QDialog d(w);
    d.setWindowTitle(L("Maße kalibrieren", "Calibrate dimensions"));
    auto *f = new QFormLayout(&d);
    auto *l = new QLabel(L("Graviere ein Quadrat bekannter Größe, miss es mit einem Messschieber nach und trage beide Werte ein. "
                           "Gravinator berechnet daraus die Motorschritte pro Millimeter.",
                           "Engrave a square of known size, measure it with a caliper and enter both values. Gravinator "
                           "derives the motor steps per millimeter."));
    l->setWordWrap(true);
    l->setMinimumWidth(380);
    f->addRow(l);
    auto *sx = num(1, 5000, 100, 3, " mm"), *mx = num(1, 5000, 100, 3, " mm"), *sy = num(1, 5000, 100, 3, " mm"),
         *my = num(1, 5000, 100, 3, " mm");
    f->addRow(L("X eingestellt", "X nominal"), sx);
    f->addRow(L("X gemessen", "X measured"), mx);
    f->addRow(L("Y eingestellt", "Y nominal"), sy);
    f->addRow(L("Y gemessen", "Y measured"), my);
    auto *res = new QLabel;
    f->addRow(L("Neue Werte", "New values"), res);
    double a = gs(w->grbl, 100, 80), b = gs(w->grbl, 101, 80);
    GrblSettings n;
    auto upd = [&] {
        n[100] = a * sx->value() / mx->value();
        n[101] = b * sy->value() / my->value();
        res->setText(
            QString("X %1 → %2\nY %3 → %4").arg(a, 0, 'f', 3).arg(n[100], 0, 'f', 3).arg(b, 0, 'f', 3).arg(n[101], 0, 'f', 3));
    };
    upd();
    for (auto *s : {sx, mx, sy, my})
        QObject::connect(s, &QDoubleSpinBox::valueChanged, &d, upd);
    auto *sq = new QPushButton(L("Testquadrat 50 × 50 mm einfügen", "Insert test square 50 × 50 mm"));
    f->addRow(sq);
    QObject::connect(sq, &QPushButton::clicked, &d, [&] {
        Obj o;
        o.id = newId();
        QPainterPath p;
        p.addRect(0, 0, 50, 50);
        o.setPath(p);
        o.name = L("Kalibrierquadrat", "Calibration square");
        w->addObjects({o});
        d.reject();
    });
    f->addRow(okCancel(&d));
    if (d.exec()) {
        for (int k : {100, 101})
            if (std::fabs(n[k] - w->grbl[k]) < 5e-4)
                n.remove(k);
        writeSettings(w, n);
    }
}

void materialTestDialog(MainWindow *w) {
    QDialog d(w);
    d.setWindowTitle(L("Materialtest", "Material test"));
    auto *f = new QFormLayout(&d);
    auto *l = new QLabel(L("Erstellt ein Raster aus Feldern mit steigender Stärke (nach rechts) und steigendem Tempo (nach "
                           "oben). Das schönste Feld zeigt dir die passenden Werte.",
                           "Creates a grid of cells with rising power (to the right) and rising speed (upwards). The best "
                           "looking cell shows the right values."));
    l->setWordWrap(true);
    l->setMinimumWidth(380);
    f->addRow(l);
    auto *p0 = num(0.1, 100, 10, 1, " %"), *p1 = num(0.1, 100, 100, 1, " %"), *s0 = num(1, 60000, 500, 0, " mm/min"),
         *s1 = num(1, 60000, 5000, 0, " mm/min"), *sz = num(2, 50, 6, 1, " mm"),
         *lp = num(1, 50, 8, 1, L(" Linien/mm", " lines/mm"));
    auto *nx = new QSpinBox, *ny = new QSpinBox;
    for (auto *s : {nx, ny}) {
        s->setRange(2, 20);
        s->setValue(6);
    }
    auto *cut = new QCheckBox(L("Schneidtest (nur Umriss)", "Cutting test (outline only)"));
    f->addRow(L("Stärke von", "Power from"), p0);
    f->addRow(L("Stärke bis", "Power to"), p1);
    f->addRow(L("Spalten", "Columns"), nx);
    f->addRow(L("Tempo von", "Speed from"), s0);
    f->addRow(L("Tempo bis", "Speed to"), s1);
    f->addRow(L("Zeilen", "Rows"), ny);
    f->addRow(L("Feldgröße", "Cell size"), sz);
    f->addRow(L("Auflösung", "Resolution"), lp);
    f->addRow(cut);
    f->addRow(okCancel(&d));
    if (!d.exec())
        return;
    Doc o;
    double c = sz->value(), g = c * 1.3;
    auto label = [&](const QString &t, double x, double y, int al) {
        Obj q;
        q.id = newId();
        q.isText = true;
        q.family = UI_SANS;
        q.text = t;
        q.name = t;
        q.p.op = Params::Line;
        q.p.power = (p0->value() + p1->value()) / 2;
        q.p.speed = (s0->value() + s1->value()) / 2;
        rebuildText(q, c * 0.45 / 100);
        QRectF b = q.bounds();
        q.moveTo(al == 1 ? x - b.width() : x - b.width() / 2, y - b.height() / 2);
        o << q;
    };
    for (int j = 0; j < ny->value(); ++j) {
        double s = std::round(s0->value() + (s1->value() - s0->value()) * j / (ny->value() - 1));
        label(QString::number(s), -c * 0.3, j * g + c / 2, 1);
    }
    for (int i = 0; i < nx->value(); ++i) {
        double p = std::round((p0->value() + (p1->value() - p0->value()) * i / (nx->value() - 1)) * 10) / 10;
        label(QString::number(p) + "%", i * g + c / 2, -c * 0.45, 0);
    }
    for (int j = 0; j < ny->value(); ++j)
        for (int i = 0; i < nx->value(); ++i) {
            Obj q;
            q.id = newId();
            QPainterPath r;
            r.addRect(i * g, j * g, c, c);
            q.setPath(r);
            q.p.op = cut->isChecked() ? Params::Line : Params::Fill;
            q.p.lpmm = lp->value();
            q.p.power = std::round((p0->value() + (p1->value() - p0->value()) * i / (nx->value() - 1)) * 10) / 10;
            q.p.speed = std::round(s0->value() + (s1->value() - s0->value()) * j / (ny->value() - 1));
            q.name = QString("%1 % · %2 mm/min").arg(q.p.power).arg(q.p.speed);
            o << q;
        }
    w->addObjects(o);
}

void firmwareDialog(MainWindow *w) {
    if (w->mc.jobActive())
        return;
    QDialog d(w);
    d.setWindowTitle(L("GRBL aktualisieren", "Update GRBL"));
    d.setMinimumWidth(520);
    auto *v = new QVBoxLayout(&d);
    auto *cur = new QLabel(
        w->mc.isOpen() ? L("<b>Auf deinem Laser: GRBL %1</b>", "<b>On your laser: GRBL %1</b>").arg(w->grblVersion)
                       : L("<b>Nicht verbunden.</b> Am besten vorher verbinden, dann werden deine GRBL-Einstellungen automatisch "
                           "übernommen.",
                           "<b>Not connected.</b> Best connect first, then your GRBL settings are carried over automatically."));
    cur->setWordWrap(true);
    v->addWidget(cur);
    auto *a = new QRadioButton(
             L("GRBL 1.1h für Laser (Referenzfahrt nur X/Y, Z manuell)", "GRBL 1.1h for lasers (homing X/Y only, Z manual)")),
         *b = new QRadioButton(L("GRBL 1.1h Standard (Referenzfahrt X/Y/Z)", "GRBL 1.1h standard (homing X/Y/Z)")),
         *n = new QRadioButton(L("Neueste offizielle Version aus dem Internet", "Latest official version from the internet")),
         *u = new QRadioButton(L("Eigene HEX-Datei …", "Own HEX file …"));
    a->setChecked(true);
    for (auto *x : {a, b, n, u})
        v->addWidget(x);
    auto *warn = new QLabel(
        L("<p>Nur für Steuerungen mit <b>ATmega328P</b> (Arduino Uno/Nano und baugleiche Laserplatinen, meist CH340). Der Chip "
          "wird vor dem Schreiben geprüft; andere Chips bleiben unverändert.</p><p>Deine bisherige Firmware wird vorher "
          "gesichert, sofern der Chip das Auslesen erlaubt. Hat der Hersteller eine angepasste Firmware aufgespielt (Display, "
          "Fernbedienung, andere Pinbelegung), kann diese Funktion danach fehlen.</p><p><b>Während des Updates kann der "
          "Laserausgang kurz schalten: Laser-Netzteil ausschalten oder Schutzbrille tragen.</b></p>",
          "<p>Only for controllers with an <b>ATmega328P</b> (Arduino Uno/Nano and compatible laser boards, mostly CH340). The "
          "chip is checked before writing; other chips stay unchanged.</p><p>Your current firmware is backed up first if the "
          "chip allows reading. If the manufacturer installed a customized firmware (display, remote control, different pins), "
          "that function may be missing afterwards.</p><p><b>The laser output may switch briefly during the update: turn the "
          "laser power supply off or wear safety glasses.</b></p>"));
    warn->setWordWrap(true);
    v->addWidget(warn);
    auto *st = new QLabel;
    st->setWordWrap(true);
    auto *bar = new QProgressBar;
    bar->setValue(0);
    v->addWidget(st);
    v->addWidget(bar);
    auto *h = new QHBoxLayout;
    auto *go = new QPushButton(L("Update starten", "Start update")), *cl = new QPushButton(L("Schließen", "Close"));
    go->setObjectName("primary");
    h->addStretch();
    h->addWidget(cl);
    h->addWidget(go);
    v->addLayout(h);
    QObject::connect(cl, &QPushButton::clicked, &d, &QDialog::reject);
    QNetworkAccessManager net;
    QString custom, onlineName;
    QByteArray online;
    bool busy = false;
    QObject::connect(u, &QRadioButton::clicked, &d, [&] {
        custom = QFileDialog::getOpenFileName(&d, L("HEX-Datei wählen", "Choose HEX file"), QDir::homePath(), "HEX (*.hex)");
        if (custom.isEmpty())
            a->setChecked(true);
        else
            u->setText(L("Eigene Datei: ", "Own file: ") + QFileInfo(custom).fileName());
    });
    auto get = [&](const QUrl &url, QByteArray *out, QString *err) {
        QNetworkRequest r(url);
        r.setHeader(QNetworkRequest::UserAgentHeader, "Gravinator");
        r.setTransferTimeout(20000);
        r.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
        auto *p = net.get(r);
        QEventLoop l;
        QObject::connect(p, &QNetworkReply::finished, &l, &QEventLoop::quit);
        l.exec();
        bool ok = p->error() == QNetworkReply::NoError;
        *out = p->readAll();
        if (!ok)
            *err = p->errorString();
        p->deleteLater();
        return ok;
    };
    auto look = [&]() -> bool {
        st->setText(L("Suche nach der neuesten Version …", "Looking for the latest version …"));
        QString err;
        QByteArray js;
        if (!get(QUrl("https://api.github.com/repos/gnea/grbl/releases"), &js, &err)) {
            st->setText(L("Internetabfrage fehlgeschlagen: %1", "Online check failed: %1").arg(err));
            return false;
        }
        for (const auto &r : QJsonDocument::fromJson(js).array()) {
            if (r.toObject()["prerelease"].toBool())
                continue;
            for (const auto &x : r.toObject()["assets"].toArray()) {
                QString name = x.toObject()["name"].toString();
                if (!name.endsWith(".hex"))
                    continue;
                if (!get(QUrl(x.toObject()["browser_download_url"].toString()), &online, &err)) {
                    st->setText(err);
                    return false;
                }
                onlineName = name;
                n->setText(L("Neueste offizielle Version: ", "Latest official version: ") + name);
                st->setText({});
                return true;
            }
        }
        st->setText(L("Keine passende Datei gefunden", "No suitable file found"));
        return false;
    };
    QObject::connect(n, &QRadioButton::clicked, &d, [&] {
        if (online.isEmpty()) {
            go->setEnabled(false);
            if (!look())
                a->setChecked(true);
            go->setEnabled(true);
        }
    });
    Flasher fl;
    QObject::connect(&fl, &Flasher::step, &d, [&](QString s) { st->setText(s); });
    QObject::connect(&fl, &Flasher::progress, bar, &QProgressBar::setValue);
    QObject::connect(go, &QPushButton::clicked, &d, [&] {
        QByteArray hex;
        if (n->isChecked())
            hex = online;
        else {
            QFile q(u->isChecked() ? custom : a->isChecked() ? ":/grbl_1.1h_laser.hex" : ":/grbl_1.1h_standard.hex");
            if (q.open(QIODevice::ReadOnly))
                hex = q.readAll();
        }
        QString err;
        if (!readHex(hex, &fl.image, &fl.size, &err)) {
            QMessageBox::warning(&d, "Gravinator", err);
            return;
        }
        QString port = w->portName();
        if (port.isEmpty() || isNetworkPort(port)) {
            QMessageBox::warning(&d, "Gravinator",
                                 L("Das Update geht nur über USB. Bitte im Hauptfenster den Anschluss wählen.",
                                   "The update works over USB only. Please select the port in the main window."));
            return;
        }
        if (QMessageBox::warning(&d, "Gravinator", L("Firmware jetzt auf %1 schreiben?", "Write firmware to %1 now?").arg(port),
                                 QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
            return;
        GrblSettings old = w->grbl;
        bool had = w->mc.isOpen();
        if (!had)
            old.clear();
        w->mc.close();
        QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/firmware";
        QDir().mkpath(dir);
        QString ts = QDateTime::currentDateTime().toString("yyyy-MM-dd_HH-mm-ss");
        if (!old.isEmpty()) {
            QSaveFile s(dir + "/grbl-einstellungen_" + ts + ".txt");
            if (s.open(QIODevice::WriteOnly)) {
                for (auto i = old.begin(); i != old.end(); ++i)
                    s.write("$" + QByteArray::number(i.key()) + "=" + fmt(i.value()) + "\n");
                s.commit();
            }
        }
        fl.port = port;
        fl.backupFile = dir + "/firmware-sicherung_" + ts + ".hex";
        busy = true;
        for (QWidget *x : std::initializer_list<QWidget *>{go, cl, a, b, n, u})
            x->setEnabled(false);
        QEventLoop l;
        QObject::connect(&fl, &QThread::finished, &l, &QEventLoop::quit);
        fl.start();
        l.exec(QEventLoop::ExcludeUserInputEvents);
        busy = false;
        for (QWidget *x : std::initializer_list<QWidget *>{go, cl, a, b, n, u})
            x->setEnabled(true);
        if (!fl.ok) {
            st->setText(fl.message);
            QMessageBox::warning(&d, "Gravinator", fl.message);
            return;
        }
        st->setText(L("Firmware geschrieben und geprüft. Verbinde neu …", "Firmware written and verified. Reconnecting …"));
        auto *ctx = new QObject(w);
        QObject::connect(&w->mc, &Machine::settingsRead, ctx, [w, old, ctx](GrblSettings now) {
            ctx->deleteLater();
            GrblSettings c;
            for (auto i = old.begin(); i != old.end(); ++i)
                if (i.key() != 10 && now.contains(i.key()) && std::fabs(now[i.key()] - i.value()) > 1e-6)
                    c[i.key()] = i.value();
            writeSettings(w, c);
        });
        QObject::connect(&w->mc, &Machine::closed, ctx, [ctx] { ctx->deleteLater(); });
        w->mc.open(port, 115200);
        QEventLoop l2;
        QTimer::singleShot(9000, &l2, &QEventLoop::quit);
        QObject::connect(&w->mc, &Machine::opened, &l2, &QEventLoop::quit);
        QObject::connect(&w->mc, &Machine::closed, &l2, &QEventLoop::quit);
        l2.exec();
        st->setText(
            w->mc.isOpen()
                ? L("Fertig: Dein Laser läuft jetzt mit GRBL %1. Die Einstellungen wurden übernommen. Sicherung: %2",
                    "Done: your laser now runs GRBL %1. Settings were carried over. Backup: %2")
                      .arg(w->grblVersion, fl.backupFile)
                : L("Firmware geschrieben, aber GRBL meldet sich nicht. Bitte USB-Kabel aus- und einstecken und neu verbinden.",
                    "Firmware written, but GRBL does not answer. Please replug the USB cable and reconnect."));
    });
    d.exec();
    if (busy)
        fl.wait();
}

#ifdef Q_OS_WIN
bool uninstallDialog(MainWindow *w) {
    const QString exe = QCoreApplication::applicationDirPath() + "/uninstall.exe";
    if (w && w->mc.jobActive()) {
        QMessageBox::information(w, "Gravinator",
                                 L("Der Laser arbeitet noch. Bitte zuerst die Gravur beenden.",
                                   "The laser is still working. Please finish the engraving first."));
        return false;
    }
    if (!QFile::exists(exe)) {
        QMessageBox::information(w, "Gravinator",
                                 L("Diese Fassung wurde nicht installiert. Es genügt, die Datei zu löschen.",
                                   "This copy was not installed. Simply delete the file."));
        return false;
    }
    return QProcess::startDetached(exe, {}); // it asks before it removes anything
}
#else
bool uninstallDialog(MainWindow *w) {
    const QString title = L("Gravinator deinstallieren", "Uninstall Gravinator");
    if (w && w->mc.jobActive()) {
        QMessageBox::information(w, title,
                                 L("Der Laser arbeitet noch. Bitte zuerst die Gravur beenden.",
                                   "The laser is still working. Please finish the engraving first."));
        return false;
    }
    const QString image = qEnvironmentVariable("APPIMAGE"); // set when started from an AppImage
    const QString script = "/usr/lib/gravinator/uninstall.sh";
    const bool isImage = !image.isEmpty() && QFileInfo(image).isFile();
    const bool isPackage =
        !isImage && QCoreApplication::applicationDirPath() == "/usr/lib/gravinator/bin" && QFile::exists(script);
    if (!isImage && !isPackage) {
        QMessageBox::information(w, title,
                                 L("Diese Fassung wurde nicht als Paket installiert. Es genügt, ihren Ordner zu löschen.",
                                   "This copy was not installed as a package. Simply delete its folder."));
        return false;
    }
    // exactly the folders this program (and its former name) has created
    QStringList own;
    const QString conf = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation),
                  share = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    for (const QString &base : {conf, share})
        for (const char *n : {"gravinator", "open-engraver"})
            if (!base.isEmpty() && QFileInfo(base + "/" + n).isDir())
                own << base + "/" + n;
    QDialog d(w);
    d.setWindowTitle(title);
    auto *v = new QVBoxLayout(&d);
    auto *t = new QLabel(
        isImage ? L("<b>Gravinator von diesem Computer entfernen?</b><br><br>Gelöscht wird die Datei<br>%1",
                    "<b>Remove Gravinator from this computer?</b><br><br>This deletes the file<br>%1")
                      .arg(image.toHtmlEscaped())
                : L("<b>Gravinator von diesem Computer entfernen?</b><br><br>Das Programm wird vollständig entfernt. Dafür "
                    "wird dein Passwort abgefragt.",
                    "<b>Remove Gravinator from this computer?</b><br><br>The program is removed completely. You will be "
                    "asked for your password."));
    t->setWordWrap(true);
    t->setMinimumWidth(420);
    v->addWidget(t);
    auto *wipe = new QCheckBox(L("Auch Einstellungen, Materialliste und Firmware-Sicherungen löschen",
                                 "Also delete settings, material list and firmware backups"));
    v->addWidget(wipe);
    auto *n = new QLabel(
        L("Deine Projekte (.gravi) und Bilder bleiben immer erhalten.", "Your projects (.gravi) and pictures always stay."));
    v->addWidget(n);
    auto *b = new QDialogButtonBox;
    auto *go = b->addButton(L("Deinstallieren", "Uninstall"), QDialogButtonBox::AcceptRole);
    go->setObjectName("stop");
    b->addButton(QDialogButtonBox::Cancel);
    QObject::connect(b, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    QObject::connect(b, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    v->addWidget(b);
    if (!d.exec())
        return false;
    QString err;
    if (isImage) {
        if (!QFile::remove(image))
            err = L("Die Datei lässt sich nicht löschen: %1", "Cannot delete the file: %1").arg(image);
        else if (QFile::exists("/etc/udev/rules.d/70-gravinator.rules")) // from “Set up USB access”
            QProcess::execute("pkexec", {"rm", "-f", "/etc/udev/rules.d/70-gravinator.rules"});
    } else {
        QProgressDialog wait(L("Gravinator wird entfernt …", "Removing Gravinator …"), QString(), 0, 0, w);
        wait.setWindowModality(Qt::ApplicationModal);
        wait.setMinimumDuration(0);
        wait.show();
        QProcess p;
        p.setProcessChannelMode(QProcess::MergedChannels);
        QEventLoop l;
        QObject::connect(&p, &QProcess::finished, &l, &QEventLoop::quit);
        QObject::connect(&p, &QProcess::errorOccurred, &l, &QEventLoop::quit);
        p.start("pkexec", {script});
        l.exec();
        wait.close();
        if (p.error() == QProcess::FailedToStart || (p.exitCode() == 127 && QFile::exists(script)))
            err = L("Es konnte kein Passwort abgefragt werden.", "Could not ask for the password.");
        else if (p.exitCode() == 126)
            return false; // cancelled by the user
        else if (p.exitStatus() != QProcess::NormalExit || p.exitCode() != 0)
            err = QString::fromLocal8Bit(p.readAll()).trimmed();
        if (!err.isEmpty())
            err += L("\n\nAlternative im Terminal:\nsudo %1", "\n\nAlternative in a terminal:\nsudo %1").arg(script);
    }
    if (!err.isEmpty()) {
        QMessageBox::warning(w, title, err);
        return false;
    }
    if (wipe->isChecked())
        for (const QString &f : own)
            QDir(f).removeRecursively();
    QMessageBox::information(w, title, L("Gravinator wurde entfernt.", "Gravinator has been removed."));
    return true;
}
#endif
