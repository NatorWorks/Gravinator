// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Sascha Pape
// Circuit board files: Gerber RS-274X/X2 (copper, outline) and Excellon (drill holes)
#include "clipper2/clipper.h"
#include "import.h"
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <cmath>
using namespace Clipper2Lib;

static const double K = 100000; // units per mm
static Point64 P(double x, double y) { return Point64(int64_t(std::llround(x * K)), int64_t(std::llround(y * K))); }
static Path64 circle(double x, double y, double d) {
    Path64 p;
    int n = qBound(16, int(d * 40), 96);
    for (int i = 0; i < n; ++i)
        p.push_back(P(x + d / 2 * std::cos(2 * M_PI * i / n), y + d / 2 * std::sin(2 * M_PI * i / n)));
    return p;
}
static Path64 rect(double x, double y, double w, double h) {
    return {P(x - w / 2, y - h / 2), P(x + w / 2, y - h / 2), P(x + w / 2, y + h / 2), P(x - w / 2, y + h / 2)};
}
static Paths64 turned(Paths64 p, double deg) {
    if (deg == 0)
        return p;
    double c = std::cos(deg * M_PI / 180), s = std::sin(deg * M_PI / 180);
    for (auto &a : p)
        for (auto &q : a)
            q = Point64(int64_t(std::llround(q.x * c - q.y * s)), int64_t(std::llround(q.x * s + q.y * c)));
    return p;
}
static Paths64 one(Paths64 p) { return Union(p, FillRule::NonZero); }
static Path64 ccw(Path64 p) {
    if (Area(p) < 0)
        std::reverse(p.begin(), p.end());
    return p;
}

// small calculator for aperture macros: numbers, $n, + - x / and brackets
struct Calc {
    const QString s;
    const QVector<double> &v;
    int i = 0;
    double sum() {
        double a = prod();
        while (i < s.size() && (s[i] == '+' || s[i] == '-')) {
            bool m = s[i++] == '-';
            double b = prod();
            a += m ? -b : b;
        }
        return a;
    }
    double prod() {
        double a = atom();
        while (i < s.size() && (s[i] == 'x' || s[i] == 'X' || s[i] == '/')) {
            bool d = s[i++] == '/';
            double b = atom();
            a = d ? (b != 0 ? a / b : 0) : a * b;
        }
        return a;
    }
    double atom() {
        if (i >= s.size())
            return 0;
        if (s[i] == '-' || s[i] == '+') {
            bool m = s[i++] == '-';
            double a = atom();
            return m ? -a : a;
        }
        if (s[i] == '(') {
            ++i;
            double a = sum();
            if (i < s.size())
                ++i;
            return a;
        }
        bool var = s[i] == '$';
        i += var;
        int b = i;
        while (i < s.size() && (s[i].isDigit() || (!var && s[i] == '.')))
            ++i;
        if (i == b) {
            ++i;
            return 0;
        }
        double n = s.mid(b, i - b).toDouble();
        return var ? v.value(int(n), 0) : n;
    }
};

struct Aperture {
    Paths64 shape; // around 0,0
    double d = 0;  // of a round one
    bool round = false;
};

static Paths64 macroShape(const QStringList &body, QVector<double> v, double u) {
    Paths64 dark;
    for (const QString &raw : body) {
        QString l = QString(raw).remove(' ');
        if (l.isEmpty() || l.startsWith("0"))
            continue;
        static const QRegularExpression as("^\\$(\\d+)=(.*)$");
        if (auto m = as.match(l); m.hasMatch()) {
            int n = qBound(0, m.captured(1).toInt(), 999);
            if (v.size() <= n)
                v.resize(n + 1);
            v[n] = Calc{m.captured(2), v}.sum();
            continue;
        }
        QVector<double> a;
        for (auto &t : l.split(','))
            a << Calc{t, v}.sum();
        auto A = [&](int i) { return a.value(i, 0); };
        Paths64 p;
        bool on = A(1) != 0;
        int code = int(A(0));
        if (code == 1)
            p = turned({circle(A(3) * u, A(4) * u, A(2) * u)}, A(5));
        else if (code == 20 || code == 2) {
            double x0 = A(3) * u, y0 = A(4) * u, x1 = A(5) * u, y1 = A(6) * u, l = std::hypot(x1 - x0, y1 - y0), w = A(2) * u / 2;
            if (l < 1e-9)
                continue;
            double nx = -(y1 - y0) / l * w, ny = (x1 - x0) / l * w;
            p = turned({ccw({P(x0 + nx, y0 + ny), P(x0 - nx, y0 - ny), P(x1 - nx, y1 - ny), P(x1 + nx, y1 + ny)})}, A(7));
        } else if (code == 21)
            p = turned({rect(A(4) * u, A(5) * u, A(2) * u, A(3) * u)}, A(6));
        else if (code == 4) {
            int n = int(A(2));
            Path64 q;
            for (int i = 0; i < n && 4 + 2 * i < a.size(); ++i)
                q.push_back(P(A(3 + 2 * i) * u, A(4 + 2 * i) * u));
            p = turned({ccw(q)}, a.last());
        } else if (code == 5) {
            Path64 q;
            int n = qBound(3, int(A(2)), 12);
            for (int i = 0; i < n; ++i)
                q.push_back(P(A(3) * u + A(5) * u / 2 * std::cos(2 * M_PI * i / n), A(4) * u + A(5) * u / 2 * std::sin(2 * M_PI * i / n)));
            p = turned({q}, A(6));
        } else if (code == 7) { // thermal: ring with four gaps; exposure is always on
            p = Difference({circle(A(1) * u, A(2) * u, A(3) * u)}, {circle(A(1) * u, A(2) * u, A(4) * u)}, FillRule::NonZero);
            p = Difference(p, one({rect(A(1) * u, A(2) * u, A(3) * u * 1.1, A(5) * u), rect(A(1) * u, A(2) * u, A(5) * u, A(3) * u * 1.1)}),
                           FillRule::NonZero);
            p = turned(p, A(6));
            on = true;
        }
        dark = on ? Union(dark, p, FillRule::NonZero) : Difference(dark, p, FillRule::NonZero);
    }
    return dark;
}

struct Gerber {
    Paths64 copper;
    QVector<QVector<QPointF>> strokes; // centre lines, for outlines
    QString function;
    int unknown = 0;
};
static bool parseGerber(const QByteArray &data, Gerber *g) {
    double u = 1, div = 1e6;
    int digits = 10;
    bool lead = true; // leading zeros omitted
    QHash<int, Aperture> ap;
    QHash<QString, QStringList> mac;
    int cur = 0, interp = 1;
    double x = 0, y = 0;
    bool region = false, dark = true, any = false;
    Path64 poly;
    Paths64 batch;
    auto flush = [&] {
        if (batch.empty())
            return;
        g->copper = dark ? Union(g->copper, one(batch), FillRule::NonZero) : Difference(g->copper, one(batch), FillRule::NonZero);
        batch.clear();
    };
    auto closePoly = [&] {
        if (poly.size() > 2)
            batch.push_back(ccw(poly));
        poly.clear();
    };
    auto num = [&](const QString &t) {
        QString q = t;
        bool m = q.startsWith('-');
        q.remove(QRegularExpression("[+-]"));
        if (q.contains('.'))
            return (m ? -1 : 1) * q.toDouble() * u;
        if (!lead)
            q = q.leftJustified(digits, '0');
        return (m ? -1 : 1) * q.toDouble() / div * u;
    };
    const QString s = QString::fromLatin1(data).remove('\r').remove('\n');
    static const QRegularExpression rc("([GXYIJDM])([+-]?[\\d.]+)");
    for (int i = 0; i < s.size();) {
        if (s[i] == '%') {
            int e = s.indexOf('%', i + 1);
            if (e < 0)
                break;
            QString b = s.mid(i + 1, e - i - 1);
            i = e + 1;
            QStringList c = b.split('*', Qt::SkipEmptyParts);
            if (c.isEmpty())
                continue;
            if (c[0].startsWith("AM")) {
                mac[c[0].mid(2)] = c.mid(1);
                continue;
            }
            for (auto &q : c) {
                if (q.startsWith("FS")) {
                    static const QRegularExpression f("FS([LT])[AI]X(\\d)(\\d)");
                    auto m = f.match(q);
                    if (m.hasMatch()) {
                        lead = m.captured(1) == "L";
                        digits = m.captured(2).toInt() + m.captured(3).toInt();
                        div = std::pow(10, m.captured(3).toInt());
                        any = true;
                    }
                } else if (q.startsWith("MOIN"))
                    u = 25.4;
                else if (q.startsWith("MOMM"))
                    u = 1;
                else if (q.startsWith("LP")) {
                    flush();
                    dark = !q.startsWith("LPC");
                } else if (q.startsWith("TF.FileFunction,"))
                    g->function = q.mid(16);
                else if (q.startsWith("AB") || q.startsWith("SR") || q.startsWith("LM") || q.startsWith("LR") || q.startsWith("LS")) {
                    if (q.size() > 2 && !q.startsWith("LMN") && q != "LR0" && q != "LR0.0" && q != "LS1" && q != "LS1.0" &&
                        !q.startsWith("SRX1Y1"))
                        ++g->unknown;
                } else if (q.startsWith("ADD")) {
                    static const QRegularExpression f("^ADD(\\d+)([^,]+),?(.*)$");
                    auto m = f.match(q);
                    if (!m.hasMatch())
                        continue;
                    QVector<double> v;
                    for (auto &t : m.captured(3).split('X', Qt::SkipEmptyParts))
                        v << t.toDouble();
                    QString n = m.captured(2);
                    auto A = [&](int k) { return v.value(k, 0) * u; };
                    Aperture a;
                    double hole = 0;
                    if (n == "C") {
                        a.round = true;
                        a.d = A(0);
                        if (a.d > 0)
                            a.shape = {circle(0, 0, a.d)};
                        hole = A(1);
                    } else if (n == "R") {
                        a.shape = {rect(0, 0, A(0), A(1))};
                        hole = A(2);
                    } else if (n == "O") {
                        double w = A(0), h = A(1), r = qMin(w, h);
                        a.shape = w > h ? one({circle(-(w - r) / 2, 0, r), circle((w - r) / 2, 0, r), rect(0, 0, w - r, h)})
                                        : one({circle(0, -(h - r) / 2, r), circle(0, (h - r) / 2, r), rect(0, 0, w, h - r)});
                        hole = A(2);
                    } else if (n == "P") {
                        Path64 p;
                        int k = qBound(3, int(v.value(1, 3)), 12);
                        for (int z = 0; z < k; ++z) {
                            double w = 2 * M_PI * z / k + v.value(2, 0) * M_PI / 180;
                            p.push_back(P(A(0) / 2 * std::cos(w), A(0) / 2 * std::sin(w)));
                        }
                        a.shape = {p};
                        hole = A(3);
                    } else if (mac.contains(n)) {
                        QVector<double> w{0};
                        w << v;
                        a.shape = macroShape(mac[n], w, u);
                    } else
                        ++g->unknown;
                    if (hole > 0)
                        a.shape = Difference(a.shape, {circle(0, 0, hole)}, FillRule::NonZero);
                    ap[m.captured(1).toInt()] = a;
                }
            }
            continue;
        }
        int e = s.indexOf('*', i);
        if (e < 0)
            break;
        QString w = s.mid(i, e - i);
        i = e + 1;
        if (w.startsWith("G04") || w.startsWith("G4 "))
            continue;
        double nx = x, ny = y, ci = 0, cj = 0;
        int op = 0;
        bool xy = false;
        for (auto it = rc.globalMatch(w); it.hasNext();) {
            auto m = it.next();
            char k = m.captured(1)[0].toLatin1();
            QString t = m.captured(2);
            if (k == 'G') {
                int n = t.toInt();
                if (n >= 1 && n <= 3)
                    interp = n;
                else if (n == 36)
                    region = true;
                else if (n == 37) {
                    closePoly();
                    region = false;
                } else if (n == 70)
                    u = 25.4;
                else if (n == 71)
                    u = 1;
            } else if (k == 'X') {
                nx = num(t);
                xy = true;
            } else if (k == 'Y') {
                ny = num(t);
                xy = true;
            } else if (k == 'I')
                ci = num(t);
            else if (k == 'J')
                cj = num(t);
            else if (k == 'D') {
                int n = t.toInt();
                if (n >= 10)
                    cur = n;
                else
                    op = n;
            }
        }
        if (!op && xy)
            op = 1; // old files leave the repeated D01 out
        if (op == 1) {
            QVector<QPointF> way{{x, y}};
            if (interp == 1)
                way << QPointF(nx, ny);
            else {
                double cx = x + ci, cy = y + cj, r = std::hypot(ci, cj), a0 = std::atan2(y - cy, x - cx), a1 = std::atan2(ny - cy, nx - cx);
                double sw = a1 - a0;
                if (interp == 3 && sw <= 1e-9)
                    sw += 2 * M_PI;
                if (interp == 2 && sw >= -1e-9)
                    sw -= 2 * M_PI;
                int n = qBound(4, int(std::fabs(sw) * std::sqrt(qMax(r, 0.01)) * 12), 400);
                for (int k = 1; k < n; ++k)
                    way << QPointF(cx + r * std::cos(a0 + sw * k / n), cy + r * std::sin(a0 + sw * k / n));
                way << QPointF(nx, ny);
            }
            if (region) {
                if (poly.empty())
                    poly.push_back(P(x, y));
                for (int k = 1; k < way.size(); ++k)
                    poly.push_back(P(way[k].x(), way[k].y()));
            } else {
                if (!g->strokes.isEmpty() && std::hypot(g->strokes.last().last().x() - x, g->strokes.last().last().y() - y) < 1e-6)
                    g->strokes.last() << way.mid(1);
                else
                    g->strokes << way;
                auto &a = ap[cur];
                if (a.round && a.d > 0) {
                    Path64 l;
                    for (auto &q : way)
                        l.push_back(P(q.x(), q.y()));
                    for (auto &q : InflatePaths(Paths64{l}, a.d / 2 * K, JoinType::Round, EndType::Round, 2, 0.002 * K))
                        batch.push_back(q);
                } else if (!a.shape.empty())
                    for (int k = 1; k < way.size(); ++k) // any other shape: swept along the line
                        for (auto &sh : a.shape) {
                            Path64 l{P(way[k - 1].x(), way[k - 1].y()), P(way[k].x(), way[k].y())};
                            for (auto &q : MinkowskiSum(sh, l, false))
                                batch.push_back(ccw(q));
                        }
            }
        } else if (op == 2) {
            if (region)
                closePoly();
        } else if (op == 3)
            for (auto &p : ap[cur].shape)
                batch.push_back(TranslatePath(p, int64_t(std::llround(nx * K)), int64_t(std::llround(ny * K))));
        if (op) {
            x = nx;
            y = ny;
        }
        if (batch.size() > 4000 && dark) {
            batch = one(batch);
            if (batch.size() > 3000)
                flush();
        }
    }
    closePoly();
    flush();
    return any;
}

struct Hole {
    double x, y, d, x2, y2;
};
static bool parseDrill(const QByteArray &data, QVector<Hole> *out) {
    double u = 1, x = 0, y = 0;
    bool any = false, trail = false, metric = true, head = true;
    int di = 3, dd = 3;
    QHash<int, double> t;
    int cur = 0;
    auto num = [&](const QString &q) {
        if (q.contains('.'))
            return q.toDouble() * u;
        QString a = q;
        bool m = a.startsWith('-');
        a.remove(QRegularExpression("[+-]"));
        if (trail) // leading zeros kept, trailing ones omitted
            a = a.leftJustified(di + dd, '0');
        return (m ? -1 : 1) * a.toDouble() / std::pow(10, dd) * u;
    };
    static const QRegularExpression tool("^T(\\d+).*?C([\\d.]+)"), sel("^T(\\d+)"), xy("X([+-]?[\\d.]+)|Y([+-]?[\\d.]+)"),
        fmt("(\\d):(\\d)");
    for (QString l : QString::fromLatin1(data).split('\n')) {
        l = l.trimmed();
        if (l.startsWith(';')) {
            if (l.contains("FORMAT") || l.contains("FILE_FORMAT"))
                if (auto m = fmt.match(l); m.hasMatch()) {
                    di = m.captured(1).toInt();
                    dd = m.captured(2).toInt();
                }
            continue;
        }
        if (l == "M48")
            any = true;
        else if (l.startsWith("METRIC") || l == "M71") {
            metric = true;
            u = 1;
            di = 3;
            dd = 3;
            trail = l.contains("LZ");
        } else if (l.startsWith("INCH") || l == "M72") {
            metric = false;
            u = 25.4;
            di = 2;
            dd = 4;
            trail = l.contains("LZ");
        } else if (l == "%" || l == "M95")
            head = false;
        else if (auto m = tool.match(l); m.hasMatch() && head)
            t[m.captured(1).toInt()] = m.captured(2).toDouble() * (metric ? 1 : 25.4);
        else if (auto m = sel.match(l); m.hasMatch())
            cur = m.captured(1).toInt();
        else if (l.startsWith('X') || l.startsWith('Y') || l.startsWith("G00X") || l.startsWith("G01X") || l.startsWith("G01Y")) {
            QStringList part = l.split("G85");
            double a[2][2] = {{x, y}, {0, 0}};
            for (int k = 0; k < qMin<int>(2, part.size()); ++k) {
                if (k) {
                    a[1][0] = a[0][0];
                    a[1][1] = a[0][1];
                }
                for (auto i = xy.globalMatch(part[k]); i.hasNext();) {
                    auto m = i.next();
                    if (!m.captured(1).isEmpty())
                        a[k][0] = num(m.captured(1));
                    if (!m.captured(2).isEmpty())
                        a[k][1] = num(m.captured(2));
                }
            }
            if (part.size() < 2) {
                a[1][0] = a[0][0];
                a[1][1] = a[0][1];
            }
            bool route = l.startsWith("G01") && !out->isEmpty();
            if (route) // milled slot: from the last position to here
                *out << Hole{x, y, t.value(cur, 0.8), a[0][0], a[0][1]};
            else if (!l.startsWith("G00"))
                *out << Hole{a[0][0], a[0][1], t.value(cur, 0.8), a[1][0], a[1][1]};
            x = a[1][0];
            y = a[1][1];
        }
    }
    return any && !out->isEmpty();
}

bool isBoardFile(const QString &file) {
    static const QStringList ext{"gbr", "ger", "gerber", "gtl", "gbl", "gko", "gm1", "gml", "drl", "xln", "exc", "cnc_drl", "gtp", "gbp"};
    if (ext.contains(QFileInfo(file).suffix().toLower()))
        return true;
    QFile f(file);
    if (!QStringList{"txt", "art", "pho", "ncd"}.contains(QFileInfo(file).suffix().toLower()) || !f.open(QIODevice::ReadOnly))
        return false;
    QByteArray h = f.read(2000);
    return h.contains("%FSLA") || h.startsWith("M48");
}
bool importBoard(const QString &file, Doc *out, QString *err, QString *warn, bool *bottom) {
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly)) {
        *err = f.errorString();
        return false;
    }
    const QByteArray data = f.readAll();
    const QString base = QFileInfo(file).completeBaseName(), ext = QFileInfo(file).suffix().toLower(), low = base.toLower();
    Obj o;
    o.id = newId();
    o.p.op = Params::Fill;
    if (data.contains("M48") && !data.contains("%FS")) {
        QVector<Hole> h;
        if (!parseDrill(data, &h)) {
            *err = L("Keine Bohrungen in der Datei gefunden", "No holes found in the file");
            return false;
        }
        // one object per diameter, because each needs its own drill
        QMap<int, QPainterPath> by;
        int slots_ = 0;
        for (auto &a : h) {
            double l = std::hypot(a.x2 - a.x, a.y2 - a.y);
            slots_ += l > 0.05;
            int n = l > 0.05 ? qMax(1, int(std::ceil(l / (a.d * 0.5)))) : 0;
            for (int k = 0; k <= n; ++k) {
                double t = n ? double(k) / n : 0;
                by[int(std::lround(a.d * 1000))].addEllipse(QPointF(a.x + (a.x2 - a.x) * t, a.y + (a.y2 - a.y) * t), a.d / 2, a.d / 2);
            }
        }
        for (auto i = by.begin(); i != by.end(); ++i) {
            Obj q = o;
            q.id = newId();
            q.pcb = 3;
            q.m.op = MillParams::Drill;
            q.m.through = true;
            QPainterPath p = i.value();
            p.setFillRule(Qt::WindingFill);
            q.setPath(p);
            q.cx = q.nat.center().x();
            q.cy = q.nat.center().y();
            q.name = L("Löcher %1 mm", "Holes %1 mm").arg(i.key() / 1000.0);
            *out << q;
        }
        if (slots_)
            *warn += L("%1 Langloch/Langlöcher werden als Reihe von Bohrungen gefräst.\n", "%1 slot(s) are made as a row of holes.\n").arg(slots_);
        return true;
    }
    Gerber g;
    if (!parseGerber(data, &g)) {
        *err = L("Das ist keine lesbare Gerber-Datei", "This is not a readable Gerber file");
        return false;
    }
    if (g.unknown)
        *warn += L("%1: Einige seltene Gerber-Befehle wurden nicht verstanden. Bitte die Leiterbahnen genau prüfen.\n",
                   "%1: some rare Gerber commands were not understood. Please check the tracks carefully.\n")
                     .arg(base);
    const bool edge = g.function.startsWith("Profile") || low.contains("edge_cuts") || low.contains("outline") || low.contains("profile") ||
                      low.contains("boardoutline") || ext == "gko" || ext == "gm1" || ext == "gml";
    QPainterPath p;
    if (edge && !g.strokes.isEmpty()) {
        for (auto &l : g.strokes) {
            p.moveTo(l[0]);
            for (int i = 1; i < l.size(); ++i)
                p.lineTo(l[i]);
        }
        o.pcb = 2;
        o.m.op = MillParams::Cut;
        o.p.op = Params::Line;
        o.name = L("Platinenumriss", "Board outline");
    } else {
        for (auto &a : SimplifyPaths(g.copper, 0.002 * K)) {
            if (a.size() < 3)
                continue;
            p.moveTo(a[0].x / K, a[0].y / K);
            for (size_t i = 1; i < a.size(); ++i)
                p.lineTo(a[i].x / K, a[i].y / K);
            p.closeSubpath();
        }
        p.setFillRule(Qt::OddEvenFill);
        o.pcb = 1;
        o.m.op = MillParams::Isolate;
        o.m.depth = 0.1;
        o.name = L("Leiterbahnen", "Copper tracks");
        *bottom |= g.function.contains("Bot") || low.contains("b_cu") || low.contains("b.cu") || low.contains("bottom") || ext == "gbl";
    }
    if (p.isEmpty()) {
        *err = L("Die Datei ist leer", "The file is empty");
        return false;
    }
    o.setPath(p);
    o.cx = o.nat.center().x();
    o.cy = o.nat.center().y();
    *out << o;
    return true;
}
