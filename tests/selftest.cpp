// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Sascha Pape
// Tests against a real GRBL running in tests/sim.c, and offline checks of import and path generation.
#include "update.h"
#include "machine.h"
#include "firmware.h"
#include "import.h"
#include "mainwindow.h"
#include "toolpath.h"
#include <QtWidgets>
#include <functional>
#include <cstdio>
static int bad = 0;
static void chk(bool ok, const QString &t) {
    printf("%s  %s\n", ok ? "OK  " : "FAIL", t.toUtf8().constData());
    fflush(stdout);
    bad += !ok;
}
static bool waitFor(std::function<bool()> f, int ms) {
    QElapsedTimer t;
    t.start();
    while (!f() && t.elapsed() < ms) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        QThread::msleep(2);
    }
    return f();
}
static Obj rectObj(double x, double y, double w, double h, int op) {
    Obj o;
    o.id = newId();
    QPainterPath p;
    p.addRect(x, y, w, h);
    o.setPath(p);
    o.p.op = op;
    return o;
}
static double burnLen(const Toolpath &t) {
    double l = 0, x = 0, y = 0;
    for (auto &m : t.moves) {
        if (m.s > 0)
            l += std::hypot(m.x - x, m.y - y);
        x = m.x;
        y = m.y;
    }
    return l;
}
static void put(const QString &f, const QByteArray &d) {
    QFile q(f);
    if (q.open(QIODevice::WriteOnly))
        q.write(d);
}

static void offline() {
    { // updates
        chk(Updater::cleanRepo("https://github.com/Max-M/gravinator.git") == "Max-M/gravinator" &&
                Updater::cleanRepo(" github.com/a/b/releases ") == "a/b" && Updater::cleanRepo("a/b") == "a/b" &&
                Updater::cleanRepo("https://evil.example/a/b").isEmpty() && Updater::cleanRepo("a").isEmpty() &&
                Updater::cleanRepo("a/..").isEmpty(),
            "Update: Adresse");
        chk(Updater::newer("1.10.0", "1.9.9") && !Updater::newer("1.4", "1.4.0") && !Updater::newer("1.3.9", "1.4.0"),
            "Update: Versionsvergleich");
        const QByteArray h(64, 'a');
        auto js = [&](QByteArray url, QByteArray dig) {
            return "{\"tag_name\":\"v2.0.1\",\"assets\":[{\"name\":\"other.deb\"},{\"name\":\"gravinator_2.0.1_amd64.deb\",\"size\":5,"
                   "\"digest\":\"" + dig + "\",\"browser_download_url\":\"" + url + "\"}]}";
        };
        Release r;
        const QByteArray good = "https://github.com/a/b/releases/download/v2.0.1/gravinator_2.0.1_amd64.deb";
        bool ok = Updater::parse(js(good, "sha256:" + h), "a/b", Updater::Deb, r).isEmpty() && r.version == "2.0.1" && r.sha256 == h &&
                  !r.asset.isEmpty();
        Updater::parse(js(good, "sha256:" + h), "a/b", Updater::Rpm, r);
        ok &= r.asset.isEmpty();
        Updater::parse(js("https://github.com/x/b/releases/download/v2/gravinator_2.0.1_amd64.deb", "sha256:" + h), "a/b", Updater::Deb, r);
        ok &= r.asset.isEmpty();
        Updater::parse(js(good, ""), "a/b", Updater::Deb, r);
        ok &= r.asset.isEmpty() && !Updater::parse("quatsch", "a/b", Updater::Deb, r).isEmpty();
        chk(ok, "Update: nur passende, geprüfte Dateien des eigenen Projekts");
    }
    GrblSettings g{{100, 80}, {101, 80}, {110, 6000}, {111, 6000}, {120, 500}, {121, 500}, {30, 1000}, {32, 1}};
    JobOptions o;
    o.grbl = g;
    auto t = generate({rectObj(10, 10, 50, 30, Params::Line)}, o);
    chk(std::fabs(burnLen(t) - 160) < 1e-6 && t.burn == QRectF(10, 10, 50, 30), "Rechteck: Bahnlaenge und Lage exakt");
    Obj c;
    c.id = newId();
    c.setPath(ellipsePath(100, 100));
    t = generate({c}, o);
    double worst = 0, px = 0, py = 0;
    for (auto &m : t.moves) {
        if (m.s > 0) {
            QPointF mid((px + m.x) / 2, (py + m.y) / 2);
            worst = qMax(worst, std::fabs(std::hypot(mid.x(), mid.y()) - 50));
            worst = qMax(worst, std::fabs(std::hypot(m.x, m.y) - 50));
        }
        px = m.x;
        py = m.y;
    }
    chk(worst < 0.012, QString("Kreis 100 mm: groesste Abweichung %1 mm").arg(worst, 0, 'f', 4));
    t = generate({rectObj(5, 5, 20, 10, Params::Fill)}, o);
    double area = burnLen(t) * 0.125;
    chk(std::fabs(area - 200) < 3, QString("Fuellung: Flaeche %1 von 200 mm2").arg(area));
    // image: 100x50 px, left half black
    Obj im;
    im.id = newId();
    im.kind = Obj::Image;
    im.img = QImage(100, 50, QImage::Format_ARGB32);
    im.img.fill(Qt::white);
    for (int y = 0; y < 50; ++y)
        for (int x = 0; x < 50; ++x)
            im.img.setPixel(x, y, y < 25 ? qRgb(0, 0, 0) : qRgb(255, 255, 255));
    im.nat = QRectF(0, 0, 100, 50);
    im.w = 10;
    im.h = 5;
    im.cx = 25;
    im.cy = 22.5;
    im.p.lpmm = 10;
    im.p.img = Params::Threshold;
    o.snapPitch = false;
    t = generate({im}, o);
    chk(qAbs(t.burn.left() - 20) < .06 && qAbs(t.burn.right() - 25) < .06 && qAbs(t.burn.bottom() - 25) < .11 &&
            qAbs(t.burn.top() - 22.5) < .11,
        QString("Bild: schwarzes Viertel oben links liegt bei %1..%2 / %3..%4")
            .arg(t.burn.left())
            .arg(t.burn.right())
            .arg(t.burn.top())
            .arg(t.burn.bottom()));
    im.rot = 90;
    im.w = 10;
    im.h = 5;
    t = generate({im}, o); // rotated counter-clockwise: top left quarter moves to the lower left
    chk(qAbs(t.burn.left() - 22.5) < .11 && qAbs(t.burn.right() - 25) < .11 && qAbs(t.burn.top() - 17.5) < .11 &&
            qAbs(t.burn.bottom() - 22.5) < .11,
        QString("Bild 90 Grad gedreht: %1..%2 / %3..%4")
            .arg(t.burn.left())
            .arg(t.burn.right())
            .arg(t.burn.top())
            .arg(t.burn.bottom()));
    im.rot = 0;
    im.p.angle = 90;
    t = generate({im}, o);
    chk(qAbs(t.burn.left() - 20) < .11 && qAbs(t.burn.right() - 25) < .11 && qAbs(t.burn.bottom() - 25) < .11 &&
            qAbs(t.burn.top() - 22.5) < .11,
        "Bild mit senkrechten Zeilen: gleiche Lage");
    for (int mode = 0; mode < 5; ++mode) {
        Obj h = im;
        h.p.angle = 0;
        h.p.img = mode;
        h.img.fill(qRgb(128, 128, 128));
        QTransform q;
        QImage r = renderImage(h, 0.1, &q, 1e7, 0);
        double s = 0;
        for (int y = 0; y < r.height(); ++y)
            for (int x = 0; x < r.width(); ++x)
                s += 255 - r.constScanLine(y)[x];
        s /= 255.0 * r.width() * r.height();
        chk(mode == 1 ? s == 0 : std::fabs(s - 0.5) < 0.04,
            QString("Bildart %1: mittleres Grau ergibt %2 Deckung").arg(mode).arg(s));
    }
    // SVG with mm size, transform, circle
    put("/tmp/t.svg", "<svg xmlns='http://www.w3.org/2000/svg' width='100mm' height='50mm' viewBox='0 0 200 100'><g "
                      "transform='translate(20,10)'><rect width='40' height='20' fill='none' stroke='red'/></g><circle cx='100' "
                      "cy='50' r='20' fill='black'/><path d='M150 90 L190 90' stroke='blue' fill='none'/></svg>");
    Doc d;
    QString e, w;
    bool ok = importFile("/tmp/t.svg", 1000, &d, &e, &w);
    QRectF a = d.size() > 0 ? d[0].bounds() : QRectF(), b = d.size() > 1 ? d[1].bounds() : QRectF();
    chk(ok && d.size() == 3 && std::fabs(a.left() - 10) < 1e-3 && std::fabs(a.width() - 20) < 1e-3 &&
            std::fabs(a.bottom() - 45) < 1e-3,
        QString("SVG: Rechteck %1,%2 %3x%4 mm").arg(a.left()).arg(a.top()).arg(a.width()).arg(a.height()));
    chk(std::fabs(b.width() - 20) < 5e-3 && std::fabs(b.center().x() - 50) < 5e-3 && std::fabs(b.center().y() - 25) < 5e-3,
        QString("SVG: Kreis Durchmesser %1").arg(b.width()));
    // DXF
    put("/tmp/t.dxf",
        "0\nSECTION\n2\nHEADER\n9\n$"
        "INSUNITS\n70\n4\n0\nENDSEC\n0\nSECTION\n2\nBLOCKS\n0\nBLOCK\n2\nB1\n10\n0\n20\n0\n0\nLINE\n8\n0\n10\n0\n20\n0\n11\n5\n21"
        "\n0\n0\nENDBLK\n0\nENDSEC\n0\nSECTION\n2\nENTITIES\n0\nCIRCLE\n8\nK\n10\n50\n20\n50\n40\n10\n0\nLWPOLYLINE\n8\nP\n90\n2"
        "\n70\n1\n10\n0\n20\n0\n42\n1\n10\n20\n20\n0\n42\n1\n0\nARC\n8\nA\n10\n0\n20\n0\n40\n5\n50\n270\n51\n90\n0\nINSERT\n8\nI"
        "\n2\nB1\n10\n100\n20\n100\n50\n90\n0\nSPLINE\n8\nS\n70\n0\n71\n3\n40\n0\n40\n0\n40\n0\n40\n0\n40\n1\n40\n1\n40\n1\n40\n1"
        "\n10\n0\n20\n0\n10\n0\n20\n10\n10\n10\n20\n10\n10\n10\n20\n0\n0\nENDSEC\n0\nEOF\n");
    d.clear();
    ok = importFile("/tmp/t.dxf", 1000, &d, &e, &w);
    auto near = [](QRectF r, double x, double y, double ww, double hh) {
        return std::fabs(r.left() - x) < 5e-3 && std::fabs(r.top() - y) < 5e-3 && std::fabs(r.width() - ww) < 5e-3 &&
               std::fabs(r.height() - hh) < 5e-3;
    };
    chk(ok && d.size() == 5 && near(d[0].bounds(), 40, 40, 20, 20) && near(d[1].bounds(), 0, -10, 20, 20) &&
            near(d[2].bounds(), 0, -5, 5, 10) && near(d[3].bounds(), 100, 100, 0, 5) && near(d[4].bounds(), 0, 0, 10, 7.5),
        "DXF: Kreis, Bogen-Polylinie, Bogen, Block, Spline" + e);
    QVector<Move> mv;
    parseGcode("G21 G90\nM3 S500\nG0 X10 Y0\nG3 X0 Y10 I-10 J0 F600\nG2 X10 Y0 R10\nG91\nG1 X5 S0\nM5\n", &mv, &w);
    double r = 0;
    for (auto &m : mv)
        if (m.s > 0)
            r = qMax(r, qMin(std::fabs(std::hypot(m.x, m.y) - 10), 9.));
    chk(mv.size() > 20 && r < 1e-6 && std::fabs(mv.last().x - 15) < 1e-9,
        QString("G-Code: Boegen G2/G3 und relativ, Abweichung %1").arg(r));
    QPainterPath tr = traceImage(
        [] {
            QImage i(60, 60, QImage::Format_ARGB32);
            i.fill(Qt::white);
            QPainter p(&i);
            p.setRenderHint(QPainter::Antialiasing);
            p.setBrush(Qt::black);
            p.setPen(Qt::NoPen);
            p.drawEllipse(QPointF(30, 30), 20, 20);
            p.setBrush(Qt::white);
            p.drawEllipse(QPointF(30, 30), 8, 8);
            return i;
        }(),
        128, false, 0.1);
    chk(tr.toSubpathPolygons().size() == 2 && std::fabs(tr.boundingRect().width() - 40) < 0.3,
        QString("Umriss: 2 Konturen, Breite %1 von 40 px").arg(tr.boundingRect().width()));
    // return to the origin: only after the last pass, laser off first, no Z word
    {
        Obj q = rectObj(10, 10, 20, 10, Params::Line);
        q.p.passes = 3;
        JobOptions h = o;
        h.returnHome = true;
        auto a = generate({q}, h).lines, z = generate({q}, o).lines;
        chk(a.mid(a.size() - 3) == QVector<QByteArray>{"M5S0", "G90", "G0X0Y0"} && a.count("M5S0") == 1 && a.count("G0X0Y0") == 1, "Rueckfahrt: M5, G90, G0 X0 Y0 genau einmal am Ende von 3 Durchgaengen");
        bool noZ = true;
        for (auto &l : a) noZ &= !l.contains('Z');
        chk(noZ && z.last() == "G0", "Rueckfahrt: keine Z-Bewegung, abschaltbar");
    }
    // inner shapes first
    t = generate({[] {
                     Obj q = rectObj(0, 0, 50, 50, Params::Line);
                     QPainterPath p = q.path;
                     p.addRect(20, 20, 10, 10);
                     q.setPath(p);
                     return q;
                 }()},
                 o);
    chk(t.moves[0].x >= 20 && t.moves[0].x <= 30, "Innere Kontur wird zuerst geschnitten");
    Doc s{im, c, rectObj(1, 2, 3, 4, Params::Fill)}, l;
    chk(saveDoc("/tmp/t.gravi", s, &e) && loadDoc("/tmp/t.gravi", &l, &e) && l.size() == 3 &&
            generate(l, o).lines == generate(s, o).lines,
        "Projekt speichern und laden ergibt denselben G-Code");
    QByteArray fl;
    int sz;
    QFile hx(":/grbl_1.1h_laser.hex");
    bool hok = hx.open(QIODevice::ReadOnly) && readHex(hx.readAll(), &fl, &sz, &e);
    chk(hok && sz == 29738, QString("Firmware-Datei gueltig (%1 Byte)").arg(sz));
    QByteArray f2;
    int s2;
    chk(readHex(writeHex(fl, sz), &f2, &s2, &e) && f2 == fl && !readHex(":0100000001FF\n:00000001FF", &f2, &s2, &e),
        "HEX schreiben/lesen, Pruefsummenfehler wird erkannt");
}

void runSelfTest(const QString &port) {
    offline();
    if (!port.isEmpty()) {
        Machine m;
        bool op = false, cl = false, done = false, okj = false;
        QString why, msg;
        MachineStatus st;
        GrblSettings set;
        int nset = 0;
        QStringList log;
        qRegisterMetaType<MachineStatus>();
        qRegisterMetaType<GrblSettings>();
        QObject::connect(&m, &Machine::opened, &m, [&](QString) { op = true; });
        QObject::connect(&m, &Machine::closed, &m, [&](QString w) {
            cl = true;
            why = w;
        });
        QObject::connect(&m, &Machine::statusChanged, &m, [&](MachineStatus s) { st = s; });
        QObject::connect(&m, &Machine::settingsRead, &m, [&](GrblSettings s) {
            set = s;
            ++nset;
        });
        QObject::connect(&m, &Machine::rx, &m, [&](QString s) {
            log << s;
            if (qEnvironmentVariableIsSet("V"))
                printf("   < %s\n", s.toLatin1().constData());
        });
        QObject::connect(&m, &Machine::tx, &m, [&](QString s) {
            if (qEnvironmentVariableIsSet("V"))
                printf("   > %s\n", s.toLatin1().constData());
        });
        QObject::connect(&m, &Machine::jobDone, &m, [&](bool o, QString s) {
            done = true;
            okj = o;
            msg = s;
        });
        auto idle = [&](int ms) {
            waitFor([&] { return false; }, 300);
            return waitFor([&] { return st.base() == "Idle"; }, ms);
        };
        QElapsedTimer t;
        t.start();
        m.open(port, 0);
        waitFor([&] { return op || cl; }, 30000);
        waitFor([&] { return nset > 0; }, 4000);
        chk(op && m.versionTimes10() == 11 && set.contains(32), "Verbindung mit automatischer Baudrate " + why);
        for (auto c :
             {"$100=80", "$101=80", "$110=6000", "$111=6000", "$120=500", "$121=500", "$32=1", "$130=300", "$131=300", "$1=255"})
            m.command(c);
        int k = nset;
        m.command("$$");
        waitFor([&] { return nset > k; }, 8000);
        chk(gs(set, 100, 0) == 80 && gs(set, 32, 0) == 1 && gs(set, 131, 0) == 300, "Einstellungen schreiben und zuruecklesen");
        auto pwm = [] {
            QThread::msleep(900);
            QFile f("/tmp/sim.log");
            f.open(QIODevice::ReadOnly);
            auto l = f.readAll().trimmed().split('\n');
            return l.last().split(' ').last().toInt();
        };
        idle(3000);
        m.focus(true, 1.0, 3);
        waitFor([&] { return false; }, 500);
        int p1 = pwm();
        m.focus(true, 5.0, 3);
        waitFor([&] { return false; }, 500);
        int p5 = pwm();
        chk(p1 >= 1 && p1 <= 4 && p5 >= 11 && p5 <= 14,
            QString("Fokuslicht: 1 Prozent = PWM %1/255, 5 Prozent = PWM %2/255").arg(p1).arg(p5));
        waitFor([&] { return !m.focusOn(); }, 6000);
        waitFor([&] { return false; }, 300);
        chk(!m.focusOn() && pwm() == 0, "Fokuslicht schaltet sich selbst aus");
        m.focus(true, 1.0, 30);
        waitFor([&] { return false; }, 300);
        m.command("$J=G91G21X5F3000");
        idle(5000);
        chk(!m.focusOn() && pwm() == 0 && std::fabs(st.wx - 5) < 0.02,
            QString("Verfahren schaltet Fokuslicht aus, X=%1").arg(st.wx));
        m.command("G10L20P1X0Y0");
        waitFor([&] { return std::fabs(st.wx) < 1e-6; }, 4000);
        chk(std::fabs(st.wx) < 1e-6 && std::fabs(st.mx - 5) < 0.02, "Nullpunkt setzen");
        // Z axis: single steps with the focus light on, and holding the button
        m.command("G10L20P1Z0");
        m.command("$112=600");
        m.command("$122=100");
        idle(3000);
        m.focus(true, 1.0, 60);
        waitFor([&] { return false; }, 400);
        m.command("$J=G91G21Z2F60");
        waitFor([&] { return st.base() == "Jog" && st.wz > 0.2; }, 3000);
        chk(m.focusOn() && pwm() > 0 && st.wz < 2, QString("Z faehrt nach oben, Fokuslicht bleibt an (Z=%1)").arg(st.wz));
        idle(5000);
        m.command("$J=G91G21Z-0.5F120");
        idle(5000);
        chk(std::fabs(st.wz - 1.5) < 0.005 && m.focusOn() && pwm() > 0 && std::fabs(st.wx) < 1e-6,
            QString("Z auf 2, ab 0,5: steht bei %1").arg(st.wz));
        double worst = 0;
        for (int i = 0; i < 12; ++i) { // clicks far shorter than one command needs
            double a = st.wz;
            m.command("$J=G91G21Z50F300");
            QThread::msleep(i * 3);
            m.cancelJog();
            idle(5000);
            worst = qMax(worst, std::fabs(st.wz - a));
        }
        chk(worst < 1.5 && st.base() == "Idle", QString("Kurzes Antippen bei Dauerfahrt: hoechstens %1 mm").arg(worst));
        // cancel exactly when the move ends by itself: GRBL 1.1h then hangs in "Idle" unless it is woken up
        int hung = 0;
        for (int i = 0; i < 150; ++i) {
            m.command("$J=G91G21Z" + QByteArray(i % 2 ? "0.1" : "-0.1") + "F600");
            QThread::msleep(20 + i % 50);
            m.cancelJog();
            double a = st.wx;
            waitFor([&] { return false; }, 120);
            if (i % 5 == 4) {
                m.command(a < 0.5 ? "$J=G90G21X1F3000" : "$J=G90G21X0F3000");
                if (!waitFor([&] { return std::fabs(st.wx - (a < 0.5 ? 1 : 0)) < 0.01; }, 4000))
                    ++hung;
            }
            if (hung)
                break;
        }
        idle(3000);
        m.focus(true, 1.0, 60);
        waitFor([&] { return false; }, 500);
        QProcess::execute("pkill", {"-USR1", "-x", "sim"}); // GRBL now hangs in "Idle", focus light on
        waitFor([&] { return false; }, 300);
        m.focus(false);
        QElapsedTimer hz;
        hz.start();
        waitFor([&] { return pwm() == 0; }, 6000);
        chk(pwm() == 0, QString("Haengendes GRBL wird geweckt, Fokuslicht aus nach %1 s").arg(hz.elapsed() / 1000.0));
        m.command("$J=G90G21X0F3000");
        waitFor([&] { return std::fabs(st.wx) < 0.01; }, 4000);
        chk(hung == 0, "150 Abbrueche am Fahrtende: Steuerung bleibt ansprechbar");
        m.focus(false);
        waitFor([&] { return false; }, 400);
        chk(pwm() == 0, "Fokuslicht aus");
        // real job: outline + grayscale raster
        Obj im;
        im.id = newId();
        im.kind = Obj::Image;
        im.img = QImage(160, 24, QImage::Format_ARGB32);
        for (int y = 0; y < 24; ++y)
            for (int x = 0; x < 160; ++x)
                im.img.setPixel(x, y, x / 8 % 2 ? qRgb(255, 255, 255) : qRgb(0, 0, 0));
        im.nat = QRectF(0, 0, 160, 24);
        im.w = 20;
        im.h = 3;
        im.cx = 20;
        im.cy = 21.5;
        im.p.img = Params::Threshold;
        im.p.lpmm = 8;
        im.p.power = 80;
        im.p.speed = 3000;
        Obj r = rectObj(10, 5, 20, 10, Params::Line);
        r.p.speed = 2400;
        r.p.power = 50;
        JobOptions o;
        o.grbl = set;
        Toolpath tp = generate({r, im}, o);
        QFile::remove("/tmp/job.nc");
        QByteArray all;
        for (auto &l : tp.lines)
            all += l + '\n';
        put("/tmp/job.nc", all);
        QFile::remove("/tmp/sim_before.log");
        QFile::copy("/tmp/sim.log", "/tmp/sim_before.log");
        done = false;
        t.restart();
        m.startJob(tp.lines);
        waitFor([&] { return done; }, 120000);
        double el = t.elapsed() / 1000.0;
        chk(done && okj, QString("Auftrag mit %1 Zeilen fertig in %2 s (geschaetzt %3 s) %4")
                             .arg(tp.lines.size())
                             .arg(el)
                             .arg(tp.seconds)
                             .arg(msg));
        chk(pwm() == 0, "Laser ist nach dem Auftrag aus");
        m.command("G90G0X0Y0");
        idle(8000);
        // pause, resume, stop
        done = false;
        m.startJob(tp.lines);
        waitFor([&] { return st.base() == "Run" && st.wx > 14; }, 6000);
        m.pause();
        waitFor([&] { return st.state == "Hold:0"; }, 3000);
        chk(st.state == "Hold:0" && pwm() == 0, "Pause: Kopf steht, Laser ist aus");
        m.resume();
        waitFor([&] { return st.base() == "Run" && st.wx > 20; }, 3000);
        chk(st.base() == "Run", "Weiter nach Pause");
        m.stop();
        waitFor([&] { return false; }, 1500);
        double sx = st.mx;
        chk(done && !okj && st.base() == "Idle" && pwm() == 0, "Stopp ohne Positionsverlust, Zustand " + st.state);
        m.command("$J=G91G21X1F1000");
        idle(4000);
        chk(std::fabs(st.mx - sx - 1) < 0.02, "Nach Stopp sofort wieder bereit");
        done = false;
        m.startJob({"G21", "G90", "G1X1F1000", "G99X5", "G1X50"});
        waitFor([&] { return done; }, 5000);
        chk(done && !okj && msg.contains("4"), "Fehlerhafte Zeile bricht ab: " + msg);
        waitFor([&] { return false; }, 1500);
        done = false;
        m.startJob(tp.lines);
        waitFor([&] { return st.base() == "Run"; }, 3000);
        cl = false;
        m.close();
        waitFor([&] { return cl; }, 3000);
        QThread::msleep(300);
        chk(cl && done && !okj, "Trennen waehrend der Arbeit haelt den Laser an");
        // firmware update through the boot loader
        Flasher f;
        QFile hx(":/grbl_1.1h_standard.hex");
        QString e;
        hx.open(QIODevice::ReadOnly);
        readHex(hx.readAll(), &f.image, &f.size, &e);
        f.port = port;
        f.backupFile = "/tmp/backup.hex";
        t.restart();
        f.start();
        waitFor([&] { return f.isFinished(); }, 120000);
        chk(f.ok, QString("Firmware sichern, schreiben, pruefen in %1 s %2").arg(t.elapsed() / 1000.0).arg(f.message));
        QByteArray b1, b2;
        int z1 = 0, z2 = 0;
        QFile bk("/tmp/backup.hex"), hl(":/grbl_1.1h_laser.hex");
        bk.open(QIODevice::ReadOnly);
        hl.open(QIODevice::ReadOnly);
        chk(readHex(bk.readAll(), &b1, &z1, &e) && readHex(hl.readAll(), &b2, &z2, &e) && b1 == b2,
            "Sicherung entspricht Byte fuer Byte der alten Firmware");
        op = cl = false;
        k = nset;
        m.open(port, 115200);
        waitFor([&] { return op || cl; }, 12000);
        waitFor([&] { return nset > k; }, 4000);
        chk(op && gs(set, 100, 0) == 80, "GRBL startet nach dem Update, Einstellungen erhalten " + why);
        m.close();
    }
    printf(bad ? "%d Fehler\n" : "Alle Tests bestanden\n", bad);
}
// Walks through the window and saves pictures of every dialog to /tmp/ui
void uiTest(MainWindow *w) {
    QDir().mkpath("/tmp/ui");
    auto shot = [](QWidget *x, const char *n) { x->grab().save(QString("/tmp/ui/%1.png").arg(n)); };
    auto trig = [&](const QString &t) {
        for (auto *a : w->findChildren<QAction *>())
            if (a->text().startsWith(t)) {
                a->trigger();
                return;
            }
        printf("no action %s\n", qPrintable(t));
    };
    auto dlg = [&](const QString &t, const char *n) {
        QTimer::singleShot(700, w, [=] {
            if (auto *d = QApplication::activeModalWidget()) {
                shot(d, n);
                static_cast<QDialog *>(d)->reject();
            } else
                printf("no dialog %s\n", n);
        });
        trig(t);
    };
    w->resize(1320, 860);
    waitFor([] { return false; }, 300);
    shot(w, "0_leer");
    QImage im(600, 400, QImage::Format_ARGB32);
    im.fill(Qt::white);
    {
        QPainter p(&im);
        QRadialGradient g(300, 200, 260);
        g.setColorAt(0, Qt::black);
        g.setColorAt(1, Qt::white);
        p.fillRect(im.rect(), g);
    }
    im.save("/tmp/verlauf.png");
    w->openFiles({"/tmp/verlauf.png"});
    w->doc[0].cx = 80;
    w->doc[0].cy = 150;
    w->openFiles({"/tmp/t.svg"});
    Obj o;
    o.id = newId();
    o.isText = true;
    o.text = "Gravinator";
    o.name = o.text;
    o.family = "DejaVu Serif";
    o.p.op = Params::Fill;
    rebuildText(o, 0.12);
    w->addObjects({o});
    w->doc.last().cy = 60;
    w->doc.last().cx = 100;
    waitFor([] { return false; }, 300);
    shot(w, "1_text");
    if (qEnvironmentVariableIsSet("OE_PORT")) {
        w->mc.open(qEnvironmentVariable("OE_PORT"), 115200);
        waitFor([&] { return w->mc.isOpen() && !w->grbl.isEmpty() && w->st.base() == "Idle"; }, 9000);
        waitFor([] { return false; }, 500);
        for (auto *b : w->findChildren<QPushButton *>("focus")) {
            shot(w, "2_verbunden");
            b->click();
        }
        waitFor([] { return false; }, 1500);
        shot(w, "3_fokus");
        printf("focus on: %d\n", w->mc.focusOn());
        w->mc.focus(false);
        waitFor([] { return false; }, 500);
        dlg("GRBL-Einst", "d_grbl");
        dlg("Maße", "d_kalib");
    }
    w->findChildren<QListWidget *>()[0]->setCurrentRow(0);
    waitFor([] { return false; }, 300);
    shot(w, "4_bild");
    trig("Laserweg");
    waitFor([] { return false; }, 300);
    shot(w, "5_vorschau");
    trig("Laserweg");
    dlg("GRBL akt", "d_firmware");
    dlg("Materialtest", "d_material");
    dlg("Programm-E", "d_prefs");
    dlg("Text", "d_text");
    dlg("Kurzanl", "d_hilfe");
    dlg("Über Open", "d_ueber");
    w->doc.clear();
    w->mc.close();
    _exit(0);
}
// Operates the window like a person: update GRBL, trace the frame, run and stop a job
void uiFlow(MainWindow *w) {
    auto *port = w->findChildren<QComboBox *>()[0];
    for (auto *c : w->findChildren<QComboBox *>())
        if (c->isEditable() && c->lineEdit()->placeholderText().contains("IP"))
            port = c;
    w->setLanguage("de");
    for (auto *c : w->findChildren<QComboBox *>())
        if (c->isEditable() && c->lineEdit()->placeholderText().contains("IP"))
            port = c;
    port->setEditText(qEnvironmentVariable("OE_PORT"));
    auto *watch = new QTimer(w); // an unexpected message must not block the test silently
    QObject::connect(watch, &QTimer::timeout, w, [] {
        if (auto *b = qobject_cast<QMessageBox *>(QApplication::activeModalWidget()); b && b->property("seen").toInt() == 1) {
            printf("FAIL  Meldung: %s\n", qPrintable(b->text()));
            fflush(stdout);
            _exit(9);
        } else if (b)
            b->setProperty("seen", 1);
    });
    watch->start(4000);
    auto button = [&](const QString &t) {
        for (auto *b : w->findChildren<QPushButton *>())
            if (b->text().startsWith(t))
                return b;
        printf("no button %s\n", qPrintable(t));
        return new QPushButton;
    };
    auto ready = [&] { return w->mc.isOpen() && w->grbl.size() > 20 && w->st.base() == "Idle"; };
    button("Verbinden")->click();
    waitFor(ready, 25000);
    chk(ready(), "Fenster: verbunden");
    for (auto c : {"$100=80", "$101=80", "$110=6000", "$111=6000", "$120=500", "$121=500", "$3=2", "$32=1", "$$"})
        w->mc.command(c);
    waitFor([&] { return gs(w->grbl, 3, 0) == 2 && gs(w->grbl, 121, 0) == 500; }, 8000);
    QTimer::singleShot(500, w, [w] {
        auto *d = QApplication::activeModalWidget();
        for (auto *r : d->findChildren<QRadioButton *>())
            if (r->text().contains("Standard"))
                r->setChecked(true);
        QTimer::singleShot(
            300, w, [] { qobject_cast<QMessageBox *>(QApplication::activeModalWidget())->button(QMessageBox::Yes)->click(); });
        auto *poll = new QTimer(w);
        QObject::connect(poll, &QTimer::timeout, w, [d, poll] {
            for (auto *l : d->findChildren<QLabel *>())
                if (l->text().startsWith("Fertig")) {
                    printf("      %s\n", qPrintable(l->text()));
                    d->grab().save("/tmp/ui_update.png");
                    poll->stop();
                    static_cast<QDialog *>(d)->reject();
                    return;
                }
        });
        poll->start(300);
        d->findChild<QPushButton *>("primary")->click();
    });
    for (auto *a : w->findChildren<QAction *>())
        if (a->text().startsWith("GRBL akt"))
            a->trigger();
    waitFor([&] { return false; }, 2500);
    chk(ready() && gs(w->grbl, 3, 0) == 2 && gs(w->grbl, 100, 0) == 80, "Fenster: GRBL-Update mit uebernommenen Einstellungen");
    button("Fokuslicht ein")->click();
    waitFor([&] { return w->mc.focusOn(); }, 2000);
    double z = w->st.wz;
    for (int i = 0; i < 3; ++i) {
        button(QString::fromUtf8("▲ Z auf"))->click();
        waitFor([&] { return false; }, 700);
    }
    button(QString::fromUtf8("▼ Z ab"))->click();
    waitFor([&] { return false; }, 900);
    chk(std::fabs(w->st.wz - z - 0.2) < 0.005 && w->mc.focusOn(),
        QString("Fenster: 3x Z auf, 1x Z ab bei Fokuslicht: %1 mm").arg(w->st.wz - z));
    w->grab().save("/tmp/ui_z.png");
    w->mc.focus(false);
    waitFor([&] { return false; }, 500);
    // switch the language there and back while connected, with the focus light on
    w->addObjects({rectObj(0, 0, 30, 20, Params::Line)});
    button("Fokuslicht ein")->click();
    waitFor([&] { return w->mc.focusOn(); }, 2000);
    waitFor([&] { return false; }, 500);
    auto lang = [&](const char *t) {
        for (auto *b : w->findChildren<QToolButton *>("lang"))
            if (b->text() == t) {
                b->click();
                break;
            }
        waitFor([] { return false; }, 700);
    };
    lang("EN");
    bool en = button("Start engraving")->isEnabled() && button("Switch focus light off")->isChecked() &&
              button("Disconnect")->isVisible();
    w->grab().save("/tmp/ui_en.png");
    chk(en && w->mc.isOpen() && w->mc.focusOn() && w->doc.size() == 1,
        "Sprache: Englisch, Verbindung, Fokuslicht und Zeichnung bleiben");
    for (int i = 0; i < 6; ++i)
        lang(i % 2 ? "EN" : "DE");
    lang("EN");
    lang("DE");
    chk(button("Gravur starten")->isEnabled() && w->mc.isOpen() && w->findChildren<QMenuBar *>().size() == 1 &&
            w->findChildren<QToolBar *>().size() == 1 && w->findChildren<QDockWidget *>().size() == 1,
        "Sprache: zurueck auf Deutsch, mehrfach umgeschaltet");
    w->grab().save("/tmp/ui_de.png");
    w->mc.focus(false);
    waitFor([&] { return false; }, 500);
    // the head must go where the drawing is, or stay at the head if chosen
    QComboBox *sb = nullptr;
    for (auto *c : w->findChildren<QComboBox *>()) if (c->count() == 3 && c->itemText(0).startsWith("Position")) sb = c;
    w->doc[0].w = 40; w->doc[0].h = 50; w->doc[0].cx = 183 + 20; w->doc[0].cy = 59 + 25;
    for (int mode = 0; mode < 3; ++mode) {
        sb->setCurrentIndex(mode);
        w->mc.command(mode == 2 ? "G90G0X60Y60" : "G90G0X0Y0");
        waitFor([&] { return false; }, 400);
        waitFor([&] { return w->st.base() == "Idle"; }, 20000);
        QRectF lit; bool any = false;
        auto c = QObject::connect(&w->mc, &Machine::statusChanged, w, [&](MachineStatus s) { if (s.spindle <= 0) return; QRectF q(s.wx, s.wy, 1e-9, 1e-9); lit = any ? lit | q : q; any = true; });
        button("Rahmen")->click();
        waitFor([&] { return w->mc.jobActive(); }, 2000);
        if (mode == 1) w->grab().save("/tmp/ui_pos.png");
        waitFor([&] { return !w->mc.jobActive() && w->st.base() == "Idle"; }, 60000);
        QObject::disconnect(c);
        QPointF want = mode == 0 ? QPointF(183, 59) : mode == 1 ? QPointF(0, 0) : QPointF(40, 35);
        chk(std::fabs(lit.left() - want.x()) < 6 && std::fabs(lit.top() - want.y()) < 6 && std::fabs(lit.right() - want.x() - 40) < 6 && std::fabs(lit.bottom() - want.y() - 50) < 6, QString("Position Modus %1: X %2..%3 Y %4..%5").arg(mode).arg(lit.left()).arg(lit.right()).arg(lit.top()).arg(lit.bottom()));
        waitFor([&] { return false; }, 500);
    }
    sb->setCurrentIndex(0);
    w->mc.command("G90G0X0Y0");
    waitFor([&] { return false; }, 400);
    waitFor([&] { return w->st.base() == "Idle"; }, 20000);
    button("Rahmen")->click();
    waitFor([&] { return w->mc.jobActive() && w->st.spindle > 0; }, 5000);
    chk(w->st.spindle > 0 && w->st.spindle < 20, QString("Fenster: Rahmen mit Fokuslicht, S=%1").arg(w->st.spindle));
    waitFor([&] { return !w->mc.jobActive() && w->st.base() == "Idle"; }, 60000);
    bool ok = false;
    QObject::connect(&w->mc, &Machine::jobDone, w, [&](bool o, QString m) {
        printf("      jobDone %d %s ov %d/%d\n", o, qPrintable(m), w->st.ovFeed, w->st.ovSpindle);
        ok = o;
    });
    auto start = [&] {
        waitFor([] { return false; }, 400);
        QTimer::singleShot(400, w, [] {
            auto *m = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            m->grab().save("/tmp/ui_start.png");
            for (auto *b : m->buttons())
                if (m->buttonRole(b) == QMessageBox::AcceptRole) {
                    b->click();
                    return;
                }
        });
        button("Gravur starten")->click();
    };
    start();
    for (auto *s : w->findChildren<QSlider *>())
        if (s->minimum() == 10 && s->maximum() == 200)
            s->setValue(150);
    waitFor([&] { return w->st.ovFeed == 150 && w->st.ovSpindle == 150; }, 4000);
    chk(w->st.ovFeed == 150 && w->st.ovSpindle == 150, "Fenster: Staerke und Tempo waehrend der Gravur auf 150 %");
    waitFor([&] { return ok; }, 60000);
    chk(ok, "Fenster: Gravur fertig");
    waitFor([&] { return false; }, 400);
    chk(std::fabs(w->st.wx) < 0.01 && std::fabs(w->st.wy) < 0.01 && std::fabs(w->st.wz - 0.2) < 0.01 && w->st.spindle == 0, QString("Fenster: nach der Gravur am Nullpunkt (X%1 Y%2), Z unveraendert %3").arg(w->st.wx).arg(w->st.wy).arg(w->st.wz));
    auto toggle = [&](bool on) { // through the real settings dialog
        QTimer::singleShot(500, w, [on] { auto *d = static_cast<QDialog *>(QApplication::activeModalWidget()); d->grab().save("/tmp/ui_prefs.png"); auto *c = d->findChild<QCheckBox *>("returnHome"); chk(c->isChecked() == !on, "Einstellung: Rueckfahrt war " + QString(on ? "aus" : "ab Werk ein")); c->setChecked(on); d->accept(); });
        for (auto *a : w->findChildren<QAction *>()) if (a->text().startsWith("Programm-E")) { a->trigger(); break; } };
    toggle(false);
    ok = false;
    start();
    waitFor([&] { return ok; }, 60000);
    waitFor([&] { return false; }, 400);
    chk(ok && w->st.wx > 100 && w->st.wy > 20, QString("Fenster: abgeschaltet bleibt der Kopf stehen (X%1 Y%2)").arg(w->st.wx).arg(w->st.wy));
    toggle(true);
    ok = false;
    waitFor([&] { return w->st.ovFeed == 100 && w->st.ovSpindle == 100; }, 3000);
    chk(w->st.ovFeed == 100, "Fenster: Regler wieder auf 100 %");
    start();
    waitFor([&] { return w->st.base() == "Run"; }, 3000);
    button("Stopp")->click();
    waitFor([&] { return w->st.base() == "Idle" && !w->mc.jobActive(); }, 5000);
    chk(!ok && w->st.base() == "Idle", "Fenster: Stopp");
    w->mc.close();
    fflush(stdout);
    _exit(bad);
}
