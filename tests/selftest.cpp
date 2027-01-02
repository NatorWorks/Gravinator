// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Sascha Pape
// Tests against a real GRBL running in tests/sim.c, and offline checks of import and path generation.
#include "update.h"
#include "machine.h"
#include "firmware.h"
#include "import.h"
#include "depth.h"
#include "mainwindow.h"
#include "mill.h"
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

// reads the G-code itself, independent of the moves kept for the preview
struct G3 {
    double x, y, z;
    bool rapid;
    double f;
};
static QVector<G3> readG(const MillStep &s, double *smax, bool *sane) {
    QVector<G3> r;
    double x = 0, y = 0, z = 0, f = 0;
    int g = 0;
    double been = 0;
    bool on = false;
    *sane = true;
    static const QRegularExpression w("([A-Z])(-?[\\d.]+)");
    for (auto &l : s.path.lines) {
        *sane &= l.size() < 75;
        double nx = x, ny = y, nz = z;
        bool mv = false;
        QString t = QString::fromLatin1(l);
        if (t.startsWith("G4"))
            continue;
        for (auto i = w.globalMatch(t); i.hasNext();) {
            auto m = i.next();
            char c = m.captured(1)[0].toLatin1();
            double v = m.captured(2).toDouble();
            if (c == 'G' && v <= 1)
                g = int(v);
            else if (c == 'M')
                on = v == 3;
            else if (c == 'S')
                *smax = qMax(*smax, v);
            else if (c == 'F')
                f = v;
            else if (c == 'X')
                nx = v, mv = true;
            else if (c == 'Y')
                ny = v, mv = true;
            else if (c == 'Z')
                nz = v, mv = true;
        }
        if (!mv)
            continue;
        if (g == 0 && (nx != x || ny != y) && qMin(z, nz) < 0.4)
            *sane = false; // fast sideways move inside or just above the material
        if (nx != x || ny != y)
            been = 0;
        if (g == 0 && nz < 0 && nz < z - 1e-9 && nz < been + 0.1)
            *sane = false; // fast plunge (only allowed inside a hole that is already there)
        been = qMin(been, nz);
        if (g == 1 && nz < 0 && (!on || f <= 0))
            *sane = false;
        x = nx;
        y = ny;
        z = nz;
        r << G3{x, y, z, g == 0, f};
    }
    *sane &= !on && z > 0;
    return r;
}
static MillJob millOf(const Doc &d, const MillOptions &o, const QString &name) {
    auto j = generateMill(d, o);
    bool ok = j.error.isEmpty();
    for (auto &s : j.steps) {
        double sm = 0;
        bool sane;
        auto g = readG(s, &sm, &sane);
        g.removeFirst(); // the first lift has no known position yet
        QVector<Move> mv;
        for (auto &m : s.path.moves)
            mv << m;
        bool same = g.size() == mv.size();
        for (int i = 0; same && i < g.size(); ++i)
            same = i == 0 || (std::fabs(g[i].x - mv[i].x) < 6e-4 && std::fabs(g[i].y - mv[i].y) < 6e-4 && std::fabs(g[i].z - mv[i].z) < 6e-4);
        ok &= sane && same && sm <= o.maxS() * o.spindle / 100 + 0.01;
        if (!sane || !same)
            printf("      %s: sane %d same %d (%d/%d)\n", qPrintable(s.tool.id), sane, same, int(g.size()), int(mv.size()));
    }
    chk(ok, "Fräse: G-Code sicher und vollständig – " + name +
                QString(" (%1 Schritt(e), %2 min)").arg(j.steps.size()).arg(j.seconds / 60, 0, 'f', 1));
    return j;
}
static void milling() {
    MillOptions o;
    o.stock = {100, 80};
    o.thick = 5;
    o.spindle = 50;
    o.grbl = {{30, 1000}, {110, 1000}, {111, 1000}, {112, 600}, {120, 30}, {121, 30}, {122, 30}};
    const double g = 0.05;
    int w, h;
    QRectF a(0, 0, 100, 80);
    auto at = [&](const QVector<float> &z, double x, double y) { return z[qsizetype(int(y / g)) * w + int(x / g)]; };
    { // cut out: 40 x 30 with a 12 mm hole
        Obj r;
        r.id = newId();
        QPainterPath p;
        p.addRect(20, 20, 40, 30);
        p.addEllipse(QPointF(40, 35), 6, 6);
        r.setPath(p);
        r.name = "Teil";
        r.m.op = MillParams::Cut;
        auto j = millOf({r}, o, "Ausschneiden");
        auto z = millHeights(j, a, g, &w, &h);
        // width at half depth, measured between the tabs
        double x0 = 0, x1 = 0, y0 = 0, y1 = 0;
        for (double x = 15; x < 30; x += g)
            if (at(z, x, 22) > -2) {
                if (x > 18.5) { x0 = x; break; }
            }
        for (double x = 65; x > 50; x -= g)
            if (at(z, x, 22) > -2 && x < 61.5) { x1 = x + g; break; }
        for (double y = 18.6; y < 30; y += g)
            if (at(z, 30, y) > -2) { y0 = y; break; }
        for (double y = 51.4; y > 40; y -= g)
            if (at(z, 30, y) > -2) { y1 = y + g; break; }
        chk(std::fabs(x1 - x0 - 40) < 0.11 && std::fabs(y1 - y0 - 30) < 0.11,
            QString("Fräse: Teil ist %1 x %2 mm (Soll 40 x 30)").arg(x1 - x0, 0, 'f', 2).arg(y1 - y0, 0, 'f', 2));
        double hd = 0;
        for (double x = 30; x < 50; x += g)
            hd += at(z, x, 35.0) < -2 || std::fabs(x - 40) < 2.75 ? g : 0; // the plug in the middle falls out
        chk(std::fabs(hd - 12) < 0.15, QString("Fräse: Loch hat %1 mm (Soll 12)").arg(hd, 0, 'f', 2));
        int tabs = 0, run = 0;
        const double e = 3.175 / 2;
        bool was = at(z, 20, 20 - e) > -5;
        for (int i = 0; i < 1400; ++i) {
            double s = i * 0.1, x, y;
            if (s < 40) x = 20 + s, y = 20 - e;
            else if (s < 70) x = 60 + e, y = 20 + s - 40;
            else if (s < 110) x = 60 - (s - 70), y = 50 + e;
            else x = 20 - e, y = 50 - (s - 110);
            bool t = at(z, x, y) > -5;
            run += t;
            tabs += t && !was;
            was = t;
        }
        chk(tabs >= 2 && tabs <= 4 && run * 0.1 < 25, QString("Fräse: %1 Haltestege").arg(tabs));
    }
    { // pocket with an island
        Obj r;
        r.id = newId();
        QPainterPath p;
        p.addRect(10, 10, 60, 40);
        p.addRect(30, 22, 15, 12);
        r.setPath(p);
        r.m.op = MillParams::Pocket;
        r.m.depth = 2;
        auto j = millOf({r}, o, "Tasche");
        auto z = millHeights(j, a, g, &w, &h);
        int miss = 0, over = 0, n = 0;
        double low = 0;
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                QPointF q((x + 0.5) * g, (y + 0.5) * g);
                auto in = [&](double m) {
                    return QRectF(10 + m, 10 + m, 60 - 2 * m, 40 - 2 * m).contains(q) && !QRectF(30 - m, 22 - m, 15 + 2 * m, 12 + 2 * m).contains(q);
                };
                float v = z[qsizetype(y) * w + x];
                low = qMin(low, double(v));
                bool corner = false; // the round bit cannot reach sharp inner corners
                for (QPointF c : {QPointF(10, 10), QPointF(70, 10), QPointF(10, 50), QPointF(70, 50)})
                    corner |= std::hypot(q.x() - c.x(), q.y() - c.y()) < 1.2;
                if (in(0.08) && !corner) {
                    ++n;
                    miss += v > -1.99;
                }
                over += !in(-0.08) && v < -0.01;
            }
        chk(miss == 0 && over == 0 && std::fabs(low + 2) < 0.002,
            QString("Fräse: Tasche vollständig geräumt (%1 von %2 Punkten offen), nichts daneben (%3), Tiefe %4")
                .arg(miss).arg(n).arg(over).arg(low, 0, 'f', 3));
    }
    { // V lettering: a 2 mm bar must become a groove whose depth follows from the angle
        Obj r = rectObj(20, 20, 30, 2, 1);
        r.m.op = MillParams::Letter;
        r.m.depth = 3;
        auto j = millOf({r}, o, "V-Schrift");
        auto z = millHeights(j, a, g, &w, &h);
        double mid = at(z, 35, 21), want = -(1 - 0.05) / std::tan(M_PI / 6), out = at(z, 35, 19.85);
        chk(std::fabs(mid - want) < 0.2 && out > -0.05 && j.steps[0].tool.id == "v60",
            QString("Fräse: V-Nut %1 mm tief (Soll %2)").arg(mid, 0, 'f', 2).arg(want, 0, 'f', 2));
        r.m.depth = 0.8;
        z = millHeights(millOf({r}, o, "V-Schrift flach"), a, g, &w, &h);
        chk(std::fabs(at(z, 35, 21) + 0.8) < 0.1, QString("Fräse: Tiefenbegrenzung (%1)").arg(at(z, 35, 21), 0, 'f', 2));
    }
    { // holes: one exactly, one widened
        Obj r;
        r.id = newId();
        QPainterPath p;
        p.addEllipse(QPointF(20, 20), 1.5875, 1.5875);
        p.addEllipse(QPointF(50, 20), 4, 4);
        r.setPath(p);
        r.m.op = MillParams::Drill;
        r.m.tool = "f3.175";
        r.m.through = true;
        auto z = millHeights(millOf({r}, o, "Bohren"), a, g, &w, &h);
        double d = 0, d2 = 0;
        for (double x = 45; x < 55; x += g)
            d += at(z, x, 20) < -4.9 ? g : 0;
        for (double x = 15; x < 25; x += g)
            d2 += at(z, x, 20) < -4.9 ? g : 0;
        chk(std::fabs(d - 8) < 0.15 && std::fabs(d2 - 3.175) < 0.15, QString("Fräse: Bohrungen %1 und %2 mm").arg(d2, 0, 'f', 2).arg(d, 0, 'f', 2));
    }
    { // relief: hill; the bit must never cut into the shape
        Obj r;
        r.id = newId();
        r.kind = Obj::Image;
        r.img = QImage(400, 300, QImage::Format_ARGB32);
        auto want = [](double x, double y) { return 0.5 + 0.5 * std::sin(x * 0.35) * std::cos(y * 0.3); }; // mm
        for (int y = 0; y < 300; ++y)
            for (int x = 0; x < 400; ++x) {
                int v = int(std::lround(255 * want((x + 0.5) / 10, (299.5 - y) / 10)));
                r.img.setPixel(x, y, qRgb(v, v, v));
            }
        r.nat = QRectF(0, 0, 400, 300);
        r.w = 40;
        r.h = 30;
        r.cx = 30;
        r.cy = 25;
        r.m.depth = 3;
        auto j = millOf({r}, o, "Relief");
        QElapsedTimer t;
        t.start();
        auto z = millHeights(j, a, g, &w, &h);
        double deep = 0, high = 0, sum = 0;
        int n = 0;
        for (double y = 13; y < 37; y += 0.25)
            for (double x = 13; x < 47; x += 0.25) {
                double e = at(z, x, y) - -3 * (1 - want(x - 10, y - 10));
                deep = qMin(deep, e);
                high = qMax(high, e);
                sum += std::fabs(e);
                ++n;
            }
        chk(deep > -0.06 && sum / n < 0.08,
            QString("Fräse: Relief höchstens %1 mm zu tief, höchstens %2 zu hoch, im Mittel %3").arg(-deep, 0, 'f', 3).arg(high, 0, 'f', 3).arg(sum / n, 0, 'f', 3));
        QRectF ar;
        chk(!millResult(j, o, &ar).isNull(), QString("Fräse: Ergebnisbild (%1 ms)").arg(t.elapsed()));
    }
    { // circuit board, written the way KiCad does it
        QTemporaryDir d;
        put(d.filePath("x-F_Cu.gbr"), "%TF.FileFunction,Copper,L1,Top*%\n%FSLAX46Y46*%\n%MOMM*%\n%LPD*%\n%ADD10C,1.500000*%\n%ADD11R,2.000000X1.500000*%\n"
                                     "%ADD12C,0.500000*%\nD10*\nX10000000Y10000000D03*\nD11*\nX20000000Y10000000D03*\nD12*\nX10000000Y10000000D02*\n"
                                     "X10000000Y20000000D01*\nG36*\nX25000000Y15000000D02*\nX30000000Y15000000D01*\nX30000000Y20000000D01*\n"
                                     "X25000000Y20000000D01*\nX25000000Y15000000D01*\nG37*\nM02*\n");
        put(d.filePath("x-Edge_Cuts.gbr"), "%TF.FileFunction,Profile,NP*%\n%FSLAX46Y46*%\n%MOMM*%\n%ADD10C,0.100000*%\nD10*\nX5000000Y5000000D02*\n"
                                          "X35000000Y5000000D01*\nX35000000Y25000000D01*\nX5000000Y25000000D01*\nX5000000Y5000000D01*\nM02*\n");
        put(d.filePath("x.drl"), "M48\nMETRIC\nT1C0.800\nT2C3.200\n%\nG90\nG05\nT1\nX10.0Y10.0\nX20.0Y10.0\nT2\nX30.0Y8.0\nM30\n");
        Doc b;
        QString e, wn;
        bool bot = false, ok = true;
        for (auto f : {"x-F_Cu.gbr", "x-Edge_Cuts.gbr", "x.drl"})
            ok &= isBoardFile(d.filePath(f)) && importBoard(d.filePath(f), &b, &e, &wn, &bot);
        chk(ok && b.size() == 4 && !bot, QString("Platine: %1 Ebenen gelesen %2").arg(b.size()).arg(e + wn));
        o.material = "pcb";
        o.thick = 1.6;
        auto j = millOf(b, o, "Platine");
        auto z = millHeights(j, a, 0.05, &w, &h);
        // copper stays except at the holes, all around is a groove
        chk(at(z, 20.8, 10.6) > -0.001 && at(z, 27, 17) > -0.001 && at(z, 10, 15) > -0.001 && at(z, 10.33, 15) < -0.05 && at(z, 25 - 0.07, 17) < -0.05,
            QString("Platine: Kupfer bleibt, Trennung %1 mm tief").arg(at(z, 10.33, 15), 0, 'f', 2));
        chk(at(z, 10, 10) < -1.6 && at(z, 30, 8) < -1.6 && at(z, 5 - 0.7, 12) < -0.5 && at(z, 5.2, 12) > -0.001,
            "Platine: Löcher gebohrt, Umriss außen gefräst");
        QStringList st;
        for (auto &s : j.steps)
            st << s.tool.id;
        chk(st.value(0) == "v20" && st.last() == "f1.5", "Platine: Reihenfolge " + st.join(", "));
        o.material = "ply";
        o.thick = 5;
    }
    { // settings survive saving
        Obj r = rectObj(0, 0, 10, 10, 0);
        r.m = {MillParams::Pocket, 1.25, true, false, "f2", 333, 0.4, 2, 4};
        r.pcb = 2;
        QTemporaryDir d;
        QString e;
        Doc q;
        chk(saveDoc(d.filePath("a.gravi"), {r}, &e) && loadDoc(d.filePath("a.gravi"), &q, &e) && q[0].m == r.m && q[0].pcb == 2, "Fräse: Projekt speichern");
    }
}

static void offline() {
    milling();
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
    { // the same while laser mode is off in the controller, for example after milling
        w->mc.command("$32=0");
        w->mc.command("$$");
        waitFor([&] { return gs(w->grbl, 32, 1) == 0; }, 5000);
        waitFor([] { return false; }, 500);
        button("Rahmen")->click();
        int lit = 0, dark = 0;
        double top = 0;
        auto c = QObject::connect(&w->mc, &Machine::statusChanged, w, [&](MachineStatus s) {
            if (s.base() == "Run")
                (s.spindle > 0 ? lit : dark)++;
            top = qMax(top, s.spindle);
        });
        waitFor([&] { return w->mc.jobActive(); }, 3000);
        waitFor([&] { return !w->mc.jobActive() && w->st.base() == "Idle"; }, 60000);
        waitFor([] { return false; }, 600);
        QObject::disconnect(c);
        chk(lit > 3 && lit > dark && top < 20 && w->st.spindle == 0,
            QString("Fenster: Rahmen mit Licht auch ohne Lasermodus (hell %1, dunkel %2, S=%3)").arg(lit).arg(dark).arg(top));
        w->mc.command("$32=1");
        w->mc.command("$$");
        waitFor([&] { return gs(w->grbl, 32, 0) == 1; }, 5000);
    }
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

// Milling in the real window with the simulated controller; a robot answers the dialogs like a user
void uiMill(MainWindow *w) {
    const QString out = qEnvironmentVariable("OE_SHOTS", "/tmp/mill");
    QDir().mkpath(out);
    const bool offlineOnly = !qEnvironmentVariableIsSet("OE_PORT");
    auto shot = [&](QWidget *x, const QString &n) { x->grab().save(out + "/" + n + ".png"); };
    auto wait = [](int ms) { waitFor([] { return false; }, ms); };
    auto button = [&](const QString &t) {
        for (auto *b : w->findChildren<QPushButton *>())
            if (b->isVisible() && b->text().startsWith(t))
                return b;
        printf("no button %s\n", qPrintable(t));
        return new QPushButton;
    };
    auto mode = [&](bool m) {
        for (auto *b : w->findChildren<QToolButton *>("mode"))
            if (b->property("mill").toBool() == m) {
                b->click();
                break;
            }
        wait(500);
    };
    QStringList seen;
    int heights = 0;
    bool stopLater = false;
    auto *robot = new QTimer(qApp); // the window deletes its own timers when it is rebuilt
    QObject::connect(robot, &QTimer::timeout, w, [&] {
        auto *d = QApplication::activeModalWidget();
        if (!d || d->property("busy").toBool())
            return;
        if (auto *m = qobject_cast<QMessageBox *>(d)) {
            seen << m->text() + m->informativeText();
            shot(m, "box" + QString::number(seen.size()));
            for (auto *b : m->buttons())
                if (auto r = m->buttonRole(b); r == QMessageBox::AcceptRole || r == QMessageBox::YesRole) {
                    b->click();
                    return;
                }
            m->reject();
        } else if (d->objectName() == "check") {
            shot(d, "check");
            for (auto *c : d->findChildren<QCheckBox *>())
                c->setChecked(true);
            d->findChild<QPushButton *>("primary")->click();
        } else if (d->objectName() == "height") {
            d->setProperty("busy", true);
            ++heights;
            auto *go = d->findChild<QPushButton *>("primary");
            chk(!go->isEnabled(), "Fräse: ohne Höhe geht der Start nicht");
            shot(d, "height" + QString::number(heights));
            auto *z = d->findChild<QComboBox *>("stepz");
            z->setCurrentIndex(3); // 1 mm
            for (int i = 0; i < 3 + heights; ++i) {
                d->findChild<QPushButton *>("zdown")->click();
                waitFor([] { return false; }, 500);
            }
            waitFor([&] { return w->st.base() == "Idle"; }, 9000);
            d->findChild<QPushButton *>("take")->click();
            waitFor([&] { return false; }, 600);
            waitFor([&] { return w->st.base() == "Idle" && w->st.wz > 4.99; }, 9000);
            chk(std::fabs(w->st.wz - 5) < 0.01, QString("Fräse: nach dem Papier steht der Fräser bei Z %1").arg(w->st.wz));
            shot(d, "heightok" + QString::number(heights));
            go->click();
        } else {
            seen << d->windowTitle();
            static_cast<QDialog *>(d)->reject();
        }
    });
    robot->start(300);
    w->setLanguage("de");
    w->setBed({300, 180});
    mode(true);
    waitFor([] { return false; }, 1500);
    chk(w->cv_()->stock == QSizeF(300, 180) && w->cv_()->bed == QSizeF(300, 180), "Carvinator: ganze Arbeitsfläche 300 x 180");
    shot(w, "area");
    w->setBed({280, 170});
    chk(w->cv_()->stock == QSizeF(280, 170) && w->millOptions().stock == QSizeF(280, 170), "Carvinator: Werkstück folgt der Arbeitsfläche");
    w->setBed({300, 180});
    w->sW->setValue(100);
    w->sH->setValue(100);
    chk(w->mill && !seen.isEmpty() && seen[0].contains("Laser"), "Fräse: Umschalter und Hinweis beim ersten Mal");
    Obj t;
    t.id = newId();
    t.isText = true;
    t.family = "DejaVu Sans";
    t.text = "Sascha";
    t.name = t.text;
    t.p.op = Params::Fill;
    rebuildText(t, 0.14);
    w->addObjects({t});
    w->doc[0].cy = 72;
    Obj r;
    r.id = newId();
    QPainterPath p;
    p.addRoundedRect(8, 8, 84, 84, 10, 10);
    p.addEllipse(QPointF(20, 80), 3, 3);
    r.setPath(p);
    r.name = "Schild";
    w->addObjects({r}, false);
    Obj q = rectObj(25, 20, 50, 30, 0);
    q.name = "Tasche";
    w->addObjects({q}, false);
    wait(400);
    for (auto *b : w->findChildren<QToolButton *>("op"))
        if (b->text() == "Tasche")
            b->click();
    wait(300);
    chk(w->doc[0].m.op == MillParams::Letter && w->doc[1].m.op == MillParams::Cut && w->doc[2].m.op == MillParams::Pocket,
        "Fräse: Vorschläge Schrift, Ausschneiden, gewählt Tasche");
    shot(w, "mill");
    button("Vorschau zeigen")->click();
    wait(500);
    shot(w, "result");
    for (auto *c : w->findChildren<QCheckBox *>("ways"))
        c->setChecked(true);
    wait(300);
    shot(w, "ways");
    button("Vorschau zeigen")->click();
    w->setLanguage("en");
    wait(400);
    chk(w->mill && w->doc.size() == 3, "Fräse: Sprache umschalten");
    shot(w, "mill_en");
    w->setLanguage("de");
    wait(300);
    { // own settings of the router; the work area is shared with the laser
        auto open = [&](std::function<void(QDialog *)> f) {
            robot->stop();
            QTimer::singleShot(500, w, [f] { f(qobject_cast<QDialog *>(QApplication::activeModalWidget())); });
            for (auto *a : w->findChildren<QAction *>())
                if (a->text().startsWith("Programm-Einst")) {
                    a->trigger();
                    break;
                }
            robot->start(300);
            wait(300);
        };
        bool own = false;
        open([&](QDialog *d) {
            own = d->objectName() == "millprefs";
            d->findChild<QDoubleSpinBox *>("bedW")->setValue(300);
            d->findChild<QDoubleSpinBox *>("safeZ")->setValue(8);
            shot(d, "prefs");
            d->accept();
        });
        auto j = generateMill(w->doc, w->millOptions());
        bool up = false;
        for (auto &l : j.steps[0].path.lines)
            up |= l == "G0Z8";
        chk(own && up && w->cv_()->bed.width() == 300, "Carvinator: eigene Einstellungen, sichere Höhe wirkt");
        mode(false);
        double bw = 0;
        open([&](QDialog *d) {
            bw = d->findChildren<QDoubleSpinBox *>()[0]->value();
            shot(d, "prefslaser");
            d->findChildren<QDoubleSpinBox *>()[0]->setValue(310);
            d->accept();
        });
        mode(true);
        chk(bw == 300 && w->cv_()->bed.width() == 310, QString("Arbeitsfläche gilt für beide (%1, %2)").arg(bw).arg(w->cv_()->bed.width()));
        w->cfg.setValue("millSafeZ", 5);
    }
    if (QFile::exists("/tmp/dt/photo.jpg")) { // photo to relief
        Doc keep = w->doc;
        w->doc.clear();
        w->openFiles({"/tmp/dt/photo.jpg"});
        wait(300);
        robot->stop();
        QTimer::singleShot(12000, w, [&] {
            auto *d = QApplication::activeModalWidget();
            shot(d, "ai");
            d->findChild<QPushButton *>("primary")->click();
        });
        button("Foto in Relief")->click();
        robot->start(300);
        wait(300);
        shot(w, "relief");
        button("Vorschau zeigen")->click();
        wait(600);
        chk(!w->cv_()->result.isNull(), "Fräse: Foto in Relief umgewandelt");
        shot(w, "reliefresult");
        button("Vorschau zeigen")->click();
        w->doc = keep;
        w->doc[0].id = w->doc[0].id;
    }
    if (offlineOnly) {
        printf("fertig\n");
        fflush(stdout);
        _exit(0);
    }
    // a small quick job with two bits
    chk(w->millOptions().spindle == 100, "Carvinator: Spindel ab Werk 100 %");
    w->cfg.setValue("millSpeed", 50);
    w->cfg.setValue("millT", 1.0);
    w->cfg.setValue("millMat", "foam");
    Obj a = rectObj(10, 10, 14, 10, 0), b = rectObj(30, 10, 14, 1.2, 1);
    a.m.op = MillParams::Cut;
    b.m.op = MillParams::Letter;
    b.m.depth = 0.6;
    w->doc = {a, b};
    w->rebuild();
    wait(500);
    for (auto *c : w->findChildren<QComboBox *>())
        if (c->isEditable() && c->lineEdit()->placeholderText().contains("IP"))
            c->setEditText(qEnvironmentVariable("OE_PORT"));
    button("Verbinden")->click();
    auto ready = [&] { return w->mc.isOpen() && w->grbl.size() > 20 && w->st.base() == "Idle"; };
    waitFor(ready, 25000);
    wait(500);
    chk(ready() && w->cv_()->bed.width() == 310, "Fräse: verbunden, eigene Arbeitsfläche bleibt");
    for (auto c : {"$100=80", "$101=80", "$102=80", "$110=1500", "$111=1500", "$112=800", "$120=200", "$121=200", "$122=100", "$30=1000", "$32=1", "$$"})
        w->mc.command(c);
    waitFor([&] { return gs(w->grbl, 122, 0) == 100 && gs(w->grbl, 32, 0) == 1; }, 9000);
    wait(300);
    button("Spindel kurz")->click();
    waitFor([&] { return w->st.spindle > 0; }, 6000);
    chk(std::fabs(w->st.spindle - 500) < 6 && gs(w->grbl, 32, 1) == 0, QString("Fräse: Spindeltest S=%1, Lasermodus aus").arg(w->st.spindle));
    waitFor([&] { return !w->mc.jobActive() && w->st.base() == "Idle"; }, 9000);
    wait(300);
    chk(w->st.spindle == 0, "Fräse: Spindel steht nach dem Test");
    double low = 0, smax = 0;
    bool dragged = false, spinning = true;
    QObject::connect(&w->mc, &Machine::statusChanged, w, [&](MachineStatus s) {
        static double lx, ly;
        if (w->mc.jobActive() && w->zeroZ_()) {
            low = qMin(low, s.wz);
            if (s.wz < -0.02 && s.spindle <= 0)
                spinning = false;
        }
        smax = qMax(smax, s.spindle);
        lx = s.wx;
        ly = s.wy;
        (void)lx, (void)ly;
    });
    bool ok = false;
    int jobs = 0;
    QObject::connect(&w->mc, &Machine::jobDone, w, [&](bool o, QString m) {
        printf("      jobDone %d %s\n", o, qPrintable(m));
        ++jobs;
        ok = o;
    });
    button("Fräsen starten")->click();
    waitFor([&] { return w->mc.jobActive() && w->st.wz < 0; }, 20000);
    shot(w, "running");
    waitFor([&] { return jobs >= 2 && !w->mc.jobActive(); }, 240000);
    wait(1200);
    chk(ok && jobs == 2 && heights == 2, QString("Fräse: Auftrag mit %1 Fräsern fertig").arg(jobs));
    chk(std::fabs(low + 1.3) < 0.03 && spinning && !dragged && smax < 506, QString("Fräse: tiefster Punkt Z %1, höchstes S %2").arg(low).arg(smax));
    chk(std::fabs(w->st.wx) < 0.01 && std::fabs(w->st.wy) < 0.01 && std::fabs(w->st.wz - 5) < 0.01 && w->st.spindle == 0, "Fräse: am Ende bei X0 Y0 Z5, Spindel aus");
    chk(seen.last().contains("Fertig"), "Fräse: Fertigmeldung");
    // pause keeps the spindle turning, stop switches it off and offers to lift
    jobs = 0;
    button("Fräsen starten")->click();
    waitFor([&] { return w->mc.jobActive() && w->st.wz < -0.1 && w->st.base() == "Run"; }, 60000);
    button("Pause")->click();
    waitFor([&] { return w->st.state == "Hold:0"; }, 5000);
    wait(700);
    chk(w->st.state == "Hold:0" && w->st.spindle > 0, QString("Fräse: Pause, Spindel läuft weiter (S=%1)").arg(w->st.spindle));
    button("Weiter")->click();
    waitFor([&] { return w->st.base() == "Run"; }, 3000);
    w->ovP->setValue(140);
    waitFor([&] { return w->st.spindle > 690; }, 4000);
    chk(std::fabs(w->st.spindle - 700) < 8, QString("Carvinator: Drehzahl im Lauf auf 140 % (S=%1)").arg(w->st.spindle));
    wait(400);
    QPointF at(w->st.wx, w->st.wy);
    button("Stopp")->click();
    waitFor([&] { return w->st.base() == "Idle" && !w->mc.jobActive(); }, 9000);
    chk(w->st.spindle == 0 && w->st.wz < 1, QString("Fräse: Stopp, Spindel aus bei Z %1").arg(w->st.wz));
    waitFor([&] { return w->st.wz > 4.98; }, 12000);
    wait(300);
    chk(std::fabs(w->st.wz - 5) < 0.01 && std::hypot(w->st.wx - at.x(), w->st.wy - at.y()) < 6, "Fräse: nach Stopp senkrecht hochgefahren");
    button("Rahmen")->click();
    waitFor([&] { return w->mc.jobActive(); }, 3000);
    double zlow = 99;
    waitFor([&] { zlow = qMin(zlow, w->st.wz); return !w->mc.jobActive() && w->st.base() == "Idle"; }, 60000);
    chk(zlow > 4.98, "Fräse: Rahmen auf sicherer Höhe");
    // foreign G-code cannot exceed the spindle limit
    auto lim = w->limitSpindle_({"M3S1000", "S999.5M3", "G1X1F100", "M3S200"});
    chk(lim[0] == "M3S500" && lim[1] == "S500M3" && lim[2] == "G1X1F100" && lim[3] == "M3S200", "Fräse: fremder G-Code begrenzt");
    wait(500);
    mode(false);
    waitFor([&] { return gs(w->grbl, 32, 0) == 1; }, 5000);
    wait(600);
    chk(!w->mill && gs(w->grbl, 32, 0) == 1 && button("Gravur starten")->isEnabled(), QString("Zurück zum Laser: Lasermodus wieder an (%1 %2 %3 %4 %5)").arg(w->mill).arg(gs(w->grbl, 32, -1)).arg(w->mc.jobActive()).arg(w->st.state).arg(w->cfg.value("mill32").toString()));
    shot(w, "laser");
    { // the zero point must survive switching off: the simulator restarts the controller on every connect, like the real board
        auto idle = [&] { waitFor([] { return false; }, 700); waitFor([&] { return w->st.base() == "Idle"; }, 30000); waitFor([] { return false; }, 700); };
        auto again = [&] {
            button("Trennen")->click();
            waitFor([&] { return !w->mc.isOpen(); }, 5000);
            waitFor([] { return false; }, 1500);
            button("Verbinden")->click();
            waitFor([&] { return w->mc.isOpen() && w->st.base() == "Idle"; }, 25000);
            waitFor([] { return false; }, 2500);
        };
        auto at = [&](double x, double y) { return std::fabs(w->st.wx - x) < 0.01 && std::fabs(w->st.wy - y) < 0.01; };
        auto where = [&] { return QString("X %1 Y %2").arg(w->st.wx).arg(w->st.wy); };
        w->cfg.setValue("homeOnConnect", 2);
        w->mc.command("$J=G91G21X-30Y-18F1500"); // from the middle to the lower left
        idle();
        button("Nullpunkt hier")->click();
        idle();
        again();
        chk(at(0, 0), "Nullpunkt nach Neustart unten links: " + where());
        w->mc.command("$J=G90G21X12.5Y7.25F1500");
        idle();
        again();
        chk(at(12.5, 7.25), "Nullpunkt bleibt, Kopf steht woanders: " + where());
        w->mc.command("G90G0X0Y0");
        idle();
        again();
        again();
        chk(at(0, 0), "Nullpunkt nach mehreren Neustarts: " + where());
        w->mc.command("$J=G90G21X12.5Y7.25F1500");
        idle();
        w->cfg.setValue("homeOnConnect", 0);
        int before = seen.size();
        again(); // the robot answers the question with yes
        idle();
        chk(at(0, 0) && seen.size() == before + 1 && seen.last().contains("Nullpunkt"), "Beim Verbinden nachgefragt und zum Nullpunkt gefahren: " + where());
        w->mc.command("$J=G90G21X9Y7.25F1500");
        idle();
        w->cfg.setValue("homeOnConnect", 1);
        before = seen.size();
        again();
        idle();
        chk(at(0, 0) && seen.size() == before, "Beim Verbinden ohne Frage zum Nullpunkt: " + where());
        w->doc = {rectObj(10, 8, 12, 9, 0)};
        w->refreshList();
        button("Rahmen")->click();
        waitFor([&] { return w->mc.jobActive(); }, 3000);
        waitFor([&] { return !w->mc.jobActive(); }, 60000);
        idle();
        chk(at(0, 0) && w->st.spindle == 0, "Nach dem Rahmen zurück zum Nullpunkt: " + where());
        // cable pulled while moving: the position is unknown then and must not be invented
        w->mc.command("$J=G90G21X40F300");
        waitFor([&] { return w->st.wx > 3; }, 8000);
        chk(!w->cfg.value("posValid").toBool(), "Nullpunkt: Lage gilt während der Fahrt als unbekannt");
        idle();
        chk(w->cfg.value("posValid").toBool() && std::fabs(w->cfg.value("posX").toDouble() - 40) < 0.01, "Nullpunkt: Lage im Stillstand gemerkt");
    }
    (void)stopLater;
    printf("fertig\n");
    fflush(stdout);
    _exit(0);
}

// Pictures for the project page: OE_UITEST=4, OE_SHOTS=folder, OE_LANG=de|en, OE_P1/OE_P2 projects, OE_PORT, OE_PHOTO
void uiShots(MainWindow *w) {
    const bool en = qgetenv("OE_LANG") == "en";
    const QString out = qEnvironmentVariable("OE_SHOTS");
    auto wait = [](int ms) { waitFor([] { return false; }, ms); };
    auto shot = [&](const QString &n) {
        wait(400);
        QGuiApplication::primaryScreen()->grabWindow(0).save(out + "/" + n + ".png");
    };
    w->cfg.setValue("millHello", true);
    w->setLanguage(en ? "en" : "de");
    w->showFullScreen();
    w->setBed({300, 180});
    wait(800);
    auto button = [&](const char *d, const char *e) {
        for (auto *b : w->findChildren<QPushButton *>())
            if (b->isVisible() && b->text().startsWith(QString::fromUtf8(en ? e : d)))
                return b;
        printf("no button %s\n", d);
        return new QPushButton;
    };
    auto action = [&](const char *d, const char *e) {
        for (auto *a : w->findChildren<QAction *>())
            if (a->text().startsWith(QString::fromUtf8(en ? e : d)))
                return a;
        printf("no action %s\n", d);
        return new QAction;
    };
    auto port = [&] {
        for (auto *c : w->findChildren<QComboBox *>())
            if (c->isEditable() && c->lineEdit()->placeholderText().contains("IP"))
                c->setEditText("/dev/ttyUSB0");
    };
    auto pick = [&](int i) {
        w->cv->sel = {w->doc[i].id};
        w->refreshList();
        w->loadProps();
        w->cv->update();
    };
    port();
    w->openFiles({qEnvironmentVariable("OE_P1")});
    pick(0);
    w->cv->fit();
    shot("1");
    pick(4);
    w->aPrev->setChecked(true);
    w->setPreview(true);
    w->cv->fitSelection(w->doc[4].bounds());
    shot("2");
    w->setPreview(false);
    w->aPrev->setChecked(false);
    w->dirty = false;
    w->openFiles({qEnvironmentVariable("OE_P2")});
    const Doc badge = w->doc;
    w->cv->fit();
    // a sign to be milled
    w->setMill(true);
    wait(600);
    port();
    w->sW->setValue(260);
    w->sH->setValue(150);
    w->sT->setValue(8);
    w->doc.clear();
    Obj plate;
    plate.id = newId();
    QPainterPath p;
    p.addRoundedRect(QRectF(10, 10, 240, 130), 18, 18);
    p.addEllipse(QPointF(24, 126), 3, 3);
    p.addEllipse(QPointF(236, 126), 3, 3);
    plate.setPath(p);
    plate.name = en ? "Sign" : "Schild";
    w->millDefaults(plate, MillParams::Cut);
    Obj inner;
    inner.id = newId();
    QPainterPath q;
    q.addRoundedRect(QRectF(16, 16, 228, 118), 13, 13);
    inner.setPath(q);
    inner.name = en ? "Border line" : "Zierlinie";
    w->millDefaults(inner, MillParams::Engrave);
    inner.m.depth = 0.8;
    auto text = [&](const QString &t, double size, double cx, double cy, double depth) {
        Obj o;
        o.id = newId();
        o.isText = true;
        o.bold = size > 0.2;
        o.family = "DejaVu Serif";
        o.text = o.name = t;
        rebuildText(o, size);
        o.cx = cx;
        o.cy = cy;
        w->millDefaults(o, MillParams::Letter);
        o.m.depth = depth;
        return o;
    };
    Doc d{text(en ? "Mountain" : "Bergzeit", en ? 0.2 : 0.245, 175, 86, 3), text(en ? "Peak · Forest · Freedom" : "Gipfel · Wald · Freiheit", 0.1, 175, 60, 1.5)};
    QRectF bb = docBounds(badge);
    for (auto o : badge) {
        o.id = newId();
        o.cx += 66 - bb.center().x();
        o.cy += 74 - bb.center().y();
        w->millDefaults(o, o.p.op == Params::Line ? MillParams::Engrave : MillParams::Letter);
        o.m.depth = o.p.op == Params::Line ? 1 : 2;
        d << o;
    }
    d << inner << plate;
    w->doc = d;
    pick(0);
    w->cv->fitSelection(QRectF(0, 0, 260, 150));
    shot("6");
    w->setPreview(true);
    w->cv->fitSelection(QRectF(0, 0, 260, 150));
    shot("7");
    w->setPreview(false);
    if (qEnvironmentVariableIsSet("OE_PHOTO")) {
        w->doc.clear();
        w->sW->setValue(150);
        w->sH->setValue(110);
        w->sT->setValue(12);
        w->openFiles({qEnvironmentVariable("OE_PHOTO")});
        w->doc[0].m.depth = 5;
        w->doc[0].name = en ? "Mountain photo" : "Foto Berge";
        QTimer::singleShot(12000, w, [&] {
            auto *a = QApplication::activeModalWidget();
            QGuiApplication::primaryScreen()->grabWindow(0).save(out + "/9.png");
            a->findChild<QPushButton *>("primary")->click();
        });
        button("Foto in Relief", "Turn photo")->click();
        pick(0);
        w->setPreview(true);
        w->cv->fitSelection(QRectF(0, 0, 150, 110));
        shot("8");
        w->setPreview(false);
    }
    // laser with the simulated machine
    w->setMill(false);
    wait(600);
    w->doc = badge;
    w->cv->sel.clear();
    w->refreshList();
    w->loadProps();
    port();
    button("Verbinden", "Connect")->click();
    waitFor([&] { return w->mc.isOpen() && w->grbl.size() > 20 && w->st.base() == "Idle"; }, 25000);
    for (auto c : {"$110=6000", "$111=6000", "$120=1500", "$121=1500", "$130=300", "$131=180", "$30=1000", "$32=1", "$$"})
        w->mc.command(c);
    wait(5000);
    w->cv->fit();
    QTimer::singleShot(1500, w, [] {
        auto *m = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
        for (auto *b : m->buttons())
            if (m->buttonRole(b) == QMessageBox::AcceptRole)
                return b->click();
    });
    button("Gravur starten", "Start engraving")->click();
    wait(50000);
    shot("3");
    button("Stopp", "Stop")->click();
    wait(4000);
    for (auto [n, a] : {std::pair{"4", action("GRBL akt", "Update GRBL")}, std::pair{"5", action("Materialtest", "Create material")}}) {
        QTimer::singleShot(2500, w, [&, n = n] {
            QGuiApplication::primaryScreen()->grabWindow(0).save(out + "/" + n + ".png");
            static_cast<QDialog *>(QApplication::activeModalWidget())->reject();
        });
        a->trigger();
        wait(500);
    }
    printf("fertig\n");
    fflush(stdout);
    _exit(0);
}
