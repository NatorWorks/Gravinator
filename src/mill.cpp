// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Sascha Pape
#include "mill.h"
#include "clipper2/clipper.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <algorithm>
#include <cmath>
#include <thread>
using namespace Clipper2Lib;

// ---- tools and materials ----------------------------------------------------
double Tool::radiusAt(double z) const {
    if (z <= 0)
        return type == V ? tip / 2 : type == Ball || type == Drill ? 0 : d / 2;
    if (type == V)
        return qMin(d / 2, tip / 2 + z * std::tan(angle / 2 * M_PI / 180));
    if (type == Ball)
        return z >= d / 2 ? d / 2 : std::sqrt(qMax(0.0, z * (d - z)));
    if (type == Drill) // 118 degree point
        return qMin(d / 2, z * std::tan(59 * M_PI / 180));
    return d / 2;
}
double Tool::heightAt(double r) const {
    if (r >= d / 2 + 1e-9)
        return 1e9;
    if (type == V)
        return r <= tip / 2 ? 0 : (r - tip / 2) / std::tan(angle / 2 * M_PI / 180);
    if (type == Ball)
        return d / 2 - std::sqrt(qMax(0.0, d * d / 4 - r * r));
    if (type == Drill)
        return r / std::tan(59 * M_PI / 180);
    return 0;
}
static const char *kOwn = "millTools";
QVector<Tool> millTools() {
    auto num = [](double v) { return QString(g_english ? "%1" : "%L1").arg(v).replace(g_english ? ',' : '.', g_english ? '.' : ','); };
    QVector<Tool> t;
    auto v = [&](const char *id, double a) {
        t << Tool{id, L("V-Stichel %1°, Spitze %2 mm", "V-bit %1°, tip %2 mm").arg(a).arg(num(0.1)), Tool::V, 3.175, a, 0.1, 0};
    };
    v("v20", 20);
    v("v30", 30);
    v("v60", 60);
    v("v90", 90);
    for (double d : {3.175, 2.0, 1.5, 1.0, 0.8})
        t << Tool{"f" + QString::number(d), L("Fräser %1 mm", "End mill %1 mm").arg(num(d)), Tool::Flat, d, 0, 0, 0};
    for (double d : {3.175, 2.0, 1.0})
        t << Tool{"b" + QString::number(d), L("Kugelfräser %1 mm", "Ball nose %1 mm").arg(num(d)), Tool::Ball, d, 0, 0, 0};
    for (double d : {0.8, 1.0, 1.2, 2.0, 3.0})
        t << Tool{"d" + QString::number(d), L("Bohrer %1 mm", "Drill %1 mm").arg(num(d)), Tool::Drill, d, 0, 0, 0};
    for (const auto &x : QJsonDocument::fromJson(QSettings().value(kOwn).toByteArray()).array()) {
        auto j = x.toObject();
        Tool o{j["id"].toString(), j["name"].toString(), qBound(0, j["type"].toInt(), 3), qBound(0.05, j["d"].toDouble(1), 50.0),
               qBound(1.0, j["angle"].toDouble(30), 170.0), qBound(0.0, j["tip"].toDouble(), 10.0), 0};
        if (o.id.startsWith("own") && !o.name.isEmpty())
            t << o;
    }
    return t;
}
bool isOwnTool(const QString &id) { return id.startsWith("own"); }
void saveOwnTools(const QVector<Tool> &own) {
    QJsonArray a;
    for (auto &t : own)
        a.append(QJsonObject{{"id", t.id}, {"name", t.name}, {"type", t.type}, {"d", t.d}, {"angle", t.angle}, {"tip", t.tip}});
    QSettings().setValue(kOwn, QJsonDocument(a).toJson(QJsonDocument::Compact));
}
// Careful values for the soft frame and the small motor of a 3018
QVector<Material> millMaterials() {
    return {{"soft", L("Weichholz (Kiefer, Fichte, Balsa)", "Softwood (pine, spruce, balsa)"), 600, 0.8, 200, {}},
            {"ply", L("Sperrholz, MDF", "Plywood, MDF"), 550, 0.7, 180,
             L("MDF-Staub ist gesundheitsschädlich: Absaugung und Staubmaske benutzen.",
               "MDF dust is harmful: use dust extraction and a mask.")},
            {"hard", L("Hartholz (Buche, Eiche)", "Hardwood (beech, oak)"), 400, 0.5, 120, {}},
            {"acryl", L("Acryl, Kunststoff", "Acrylic, plastic"), 450, 0.4, 100,
             L("Kunststoff schmilzt leicht: am besten einschneidiger Fräser, Späne wegblasen, gegossenes Acryl nehmen.",
               "Plastic melts easily: best use a single flute bit, blow chips away and use cast acrylic.")},
            {"pcb", L("Platine (FR4)", "Circuit board (FR4)"), 200, 0.3, 60,
             L("Platinenstaub enthält Glasfasern: unbedingt Staubmaske tragen und absaugen.",
               "Circuit board dust contains glass fibre: always wear a mask and use extraction.")},
            {"foam", L("Schaum, Wachs", "Foam, wax"), 900, 1.5, 300, {}}};
}
static Material materialOf(const MillOptions &m) {
    const auto l = millMaterials();
    for (auto &x : l)
        if (x.id == m.material)
            return x;
    return l[1];
}

// ---- geometry ---------------------------------------------------------------
namespace {
const double K = 10000; // integer units per mm
Point64 P(QPointF p) { return Point64(int64_t(std::llround(p.x() * K)), int64_t(std::llround(p.y() * K))); }
QPointF Q(const Point64 &p) { return {p.x / K, p.y / K}; }
double dist(QPointF a, QPointF b) { return std::hypot(a.x() - b.x(), a.y() - b.y()); }

struct Line {
    QVector<QPointF> p; // closed: first point is not repeated
    bool closed = false;
};
QVector<Line> linesOf(const Obj &o) {
    QVector<Line> out;
    const double S = 100;
    for (auto &q : o.path.toSubpathPolygons(o.xf() * QTransform::fromScale(S, S))) {
        Line l;
        for (auto &a : q)
            if (l.p.isEmpty() || dist(a / S, l.p.last()) > 1e-4)
                l.p << a / S;
        if (l.p.size() > 3 && dist(l.p.first(), l.p.last()) < 0.01) {
            l.p.removeLast();
            l.closed = true;
        }
        if (l.p.size() > 1)
            out << l;
    }
    // join loose ends (typical for DXF)
    for (bool again = out.size() < 5000; again;) {
        again = false;
        for (int i = 0; i < out.size() && !again; ++i) {
            if (out[i].closed)
                continue;
            for (int j = i + 1; j < out.size() && !again; ++j) {
                if (out[j].closed)
                    continue;
                auto &a = out[i].p;
                auto b = out[j].p;
                if (dist(a.last(), b.last()) < 0.02 || dist(a.first(), b.last()) < 0.02)
                    std::reverse(b.begin(), b.end());
                if (dist(a.first(), b.first()) < 0.02 && dist(a.last(), b.first()) >= 0.02)
                    std::reverse(a.begin(), a.end());
                if (dist(a.last(), b.first()) < 0.02) {
                    b.removeFirst();
                    a << b;
                    if (a.size() > 3 && dist(a.first(), a.last()) < 0.02) {
                        a.removeLast();
                        out[i].closed = true;
                    }
                    out.removeAt(j);
                    again = true;
                }
            }
        }
    }
    return out;
}
Paths64 regionOf(const Obj &o) { // filled area; outer edges counter-clockwise, holes clockwise
    Paths64 a;
    for (auto &l : linesOf(o)) {
        if (l.p.size() < 3)
            continue;
        Path64 p;
        for (auto &q : l.p)
            p.push_back(P(q));
        a.push_back(p);
    }
    return SimplifyPaths(Union(a, o.path.fillRule() == Qt::WindingFill ? FillRule::NonZero : FillRule::EvenOdd), 0.003 * K);
}
Paths64 grow(const Paths64 &p, double mm) {
    if (std::fabs(mm) < 1e-6)
        return p;
    return SimplifyPaths(InflatePaths(p, mm * K, JoinType::Round, EndType::Polygon, 2.0, 0.004 * K), 0.002 * K);
}
double len(const Path64 &p) {
    double l = 0;
    for (size_t i = 0; i < p.size(); ++i)
        l += dist(Q(p[i]), Q(p[(i + 1) % p.size()]));
    return l;
}
int outers(const Paths64 &p) {
    int n = 0;
    for (auto &x : p)
        n += Area(x) > 0;
    return n;
}
QVector<QPointF> ring(const Path64 &p) {
    QVector<QPointF> r;
    for (auto &q : p)
        r << Q(q);
    return r;
}
void startNear(QVector<QPointF> &r, QPointF at) {
    int b = 0;
    double bd = 1e18;
    for (int i = 0; i < r.size(); ++i)
        if (double d = dist(r[i], at); d < bd) {
            bd = d;
            b = i;
        }
    std::rotate(r.begin(), r.begin() + b, r.end());
}

// ---- writes G-code and the moves for preview and result picture ----
struct Out {
    MillStep &s;
    const MillOptions &o;
    double x = 1e9, y = 1e9, z = 1e9, f = -1;
    bool up = false;
    int g = -1;
    QRectF area;
    Out(MillStep &s, const MillOptions &o) : s(s), o(o) {}
    static QByteArray n(double v) {
        QByteArray t = QByteArray::number(v, 'f', 3);
        while (t.endsWith('0'))
            t.chop(1);
        if (t.endsWith('.'))
            t.chop(1);
        return t == "-0" ? QByteArray("0") : t;
    }
    void raw(const QByteArray &l) { s.path.lines << l; }
    void to(bool rapid, double X, double Y, double Z, double F = 0) {
        QByteArray l;
        if (n(X) != n(x))
            l += "X" + n(X);
        if (n(Y) != n(y))
            l += "Y" + n(Y);
        if (n(Z) != n(z))
            l += "Z" + n(Z);
        if (l.isEmpty())
            return;
        if (g != (rapid ? 0 : 1)) {
            g = rapid ? 0 : 1;
            l.prepend(rapid ? "G0" : "G1");
        }
        if (!rapid && F != f) {
            l += "F" + n(std::round(F));
            f = F;
        }
        raw(l);
        x = X;
        y = Y;
        z = Z;
        if (Z < 0) {
            QRectF q(X, Y, 0, 0);
            double r = s.tool.radiusAt(-Z);
            q.adjust(-r, -r, r, r);
            area = area.isNull() ? q : area.united(q);
            s.deepest = qMin(s.deepest, Z);
        }
        s.path.moves.push_back(
            {X, Y, float(rapid ? -1 : Z < 0 ? qBound(5.0, -Z / qMax(0.1, o.thick) * 100, 100.0) : 0), float(F), float(Z)});
        s.path.moveLine << s.path.lines.size() - 1;
    }
    void lift() {
        if (z < o.safeZ - 1e-6 || z > 1e8) {
            QByteArray l = "G0Z" + n(o.safeZ);
            g = 0;
            raw(l);
            z = o.safeZ;
            if (x < 1e8) {
                s.path.moves.push_back({x, y, -1, 0, float(z)});
                s.path.moveLine << s.path.lines.size() - 1;
            }
        }
    }
    void above(QPointF p) { // over the point, close to the surface
        lift();
        to(true, p.x(), p.y(), o.safeZ);
        to(true, p.x(), p.y(), 0.5);
    }
};
int passesFor(double depth, double step) { return qMax(1, int(std::ceil(depth / step - 1e-6))); }

// Follows a closed contour down to the depth. Goes in on a gentle ramp instead of plunging; tabs hold the part.
void contour(Out &e, QVector<QPointF> r, double depth, const Cutting &c, int tabs, double tabTop, double tabLen) {
    if (r.size() < 3)
        return;
    { // start in the middle of the longest edge: marks are least visible there and corners stay sharp
        int b = 0;
        double bl = -1;
        for (int i = 0; i < r.size(); ++i)
            if (double l = dist(r[i], r[(i + 1) % r.size()]); l > bl + 1e-6) {
                bl = l;
                b = i;
            }
        if (bl > 2) {
            QPointF m = (r[b] + r[(b + 1) % r.size()]) / 2;
            r.insert(b + 1, m);
            ++b;
        }
        std::rotate(r.begin(), r.begin() + b, r.end());
    }
    QVector<double> at{0};
    for (int i = 0; i < r.size(); ++i)
        at << at.last() + dist(r[i], r[(i + 1) % r.size()]);
    const double L = at.last();
    if (L < 1e-3)
        return;
    QVector<QPair<double, double>> tb; // intervals along the contour
    if (tabs > 0 && tabLen * tabs < L * 0.6)
        for (int i = 0; i < tabs; ++i) {
            double m = L * (i + 0.5) / tabs;
            tb << qMakePair(m - tabLen / 2, m + tabLen / 2);
        }
    auto pos = [&](double s) {
        int i = int(std::upper_bound(at.begin(), at.end(), s) - at.begin()) - 1;
        i = qBound(0, i, int(r.size()) - 1);
        double k = at[i + 1] > at[i] ? (s - at[i]) / (at[i + 1] - at[i]) : 0;
        return r[i] + (r[(i + 1) % r.size()] - r[i]) * k;
    };
    const int n = passesFor(depth, c.step);
    const double dz = depth / n;
    // along the contour from s0 to s1 while the height goes from z0 to z1
    auto run = [&](double s0, double s1, double z0, double z1, double F) {
        QVector<double> cut{s0, s1};
        for (double a : at)
            if (a > s0 + 1e-6 && a < s1 - 1e-6)
                cut << a;
        for (auto &t : tb)
            for (double a : {t.first, t.second})
                if (a > s0 + 1e-6 && a < s1 - 1e-6)
                    cut << a;
        std::sort(cut.begin(), cut.end());
        for (int i = 1; i < cut.size(); ++i) {
            double m = (cut[i - 1] + cut[i]) / 2;
            bool tab = false;
            for (auto &t : tb)
                tab |= m > t.first && m < t.second;
            auto h = [&](double s) {
                double z = z0 + (z1 - z0) * (s - s0) / qMax(1e-9, s1 - s0);
                return tab ? qMax(z, tabTop) : z;
            };
            QPointF a = pos(cut[i - 1]), b = pos(cut[i]);
            if (h(cut[i - 1]) != e.z) // up or down at the side of a tab
                e.to(false, a.x(), a.y(), h(cut[i - 1]), h(cut[i - 1]) > e.z ? F : c.plunge);
            e.to(false, b.x(), b.y(), h(cut[i]), F);
        }
    };
    e.above(r[0]);
    e.to(false, r[0].x(), r[0].y(), 0, c.plunge);
    const double ramp = qMin(L, qMax(6.0, dz * 12));
    for (int i = 0; i < n; ++i) {
        run(0, ramp, -dz * i, -dz * (i + 1), qMin(c.feed, c.feed * 0.7));
        if (ramp < L - 1e-6)
            run(ramp, L, -dz * (i + 1), -dz * (i + 1), c.feed);
    }
    run(0, ramp, -depth, -depth, c.feed); // take away the last ramp
    e.lift();
}
void follow(Out &e, const Line &l, double depth, const Cutting &c) { // centre of the tool on the line
    const int n = passesFor(depth, c.step);
    auto p = l.p;
    if (l.closed)
        p << p.first();
    e.above(p[0]);
    for (int i = 1; i <= n; ++i) {
        double z = -depth * i / n;
        e.to(false, p[0].x(), p[0].y(), z, c.plunge);
        for (int k = 1; k < p.size(); ++k)
            e.to(false, p[k].x(), p[k].y(), z, c.feed);
        if (!l.closed && i < n)
            std::reverse(p.begin(), p.end());
    }
    e.lift();
}
struct Ring {
    QVector<QPointF> p;
    int level;
};
bool clearWay(const Paths64 &free, QPointF a, QPointF b) { // the straight way stays inside the area
    int n = qMax(2, int(dist(a, b) / 0.1));
    for (int i = 1; i < n; ++i) {
        Point64 q = P(a + (b - a) * (double(i) / n));
        int in = 0;
        for (auto &p : free) {
            auto r = PointInPolygon(q, p);
            if (r == PointInPolygonResult::IsOn) {
                in = 1;
                break;
            }
            in ^= r == PointInPolygonResult::IsInside;
        }
        if (!in)
            return false;
    }
    return true;
}
// Clears an area level by level, from the middle outwards. Returns false if the tool does not fit in anywhere.
bool pocket(Out &e, const Paths64 &area, double depth, const Cutting &c, double r) {
    const double over = r * 0.8; // 40 % of the diameter
    Paths64 edge = grow(area, -r);
    if (edge.empty())
        return false;
    Paths64 way = grow(edge, 0.01);
    QVector<Ring> rings;
    Paths64 cur = edge;
    for (int lv = 0; !cur.empty() && lv < 4000; ++lv) {
        for (auto &p : cur)
            if (p.size() > 2)
                rings << Ring{ring(p), lv};
        cur = grow(edge, -over * (lv + 1));
    }
    const int n = passesFor(depth, c.step);
    for (int i = 1; i <= n; ++i) {
        const double z0 = -depth * (i - 1) / n, z = -depth * i / n;
        QVector<char> done(rings.size(), 0);
        bool in = false;
        for (int k = 0; k < rings.size(); ++k) { // always the innermost remaining ring that can be reached, else a new entry
            int best = -1;
            double bd = 1e18;
            QPointF at(e.x < 1e8 ? e.x : 0, e.y < 1e8 ? e.y : 0);
            int inner = -1;
            for (int j = 0; j < rings.size(); ++j)
                if (!done[j])
                    inner = qMax(inner, rings[j].level);
            for (int j = 0; j < rings.size(); ++j) {
                if (done[j] || (in ? false : rings[j].level != inner))
                    continue;
                double d = 1e18;
                for (auto &q : rings[j].p)
                    d = qMin(d, dist(q, at));
                if (in && (d > over * 2.2 || std::any_of(rings.begin(), rings.end(), [&](const Ring &x) {
                        // rings further in must be finished first
                        int q = int(&x - rings.constData());
                        if (done[q] || x.level <= rings[j].level)
                            return false;
                        double m = 1e18;
                        for (auto &u : x.p)
                            m = qMin(m, dist(u, at));
                        return m <= over * 2.2;
                    })))
                    continue;
                if (d < bd) {
                    bd = d;
                    best = j;
                }
            }
            if (best < 0) {
                in = false;
                e.lift();
                --k;
                continue;
            }
            auto p = rings[best].p;
            startNear(p, at);
            done[best] = 1;
            if (in && !clearWay(way, at, p[0])) {
                e.lift();
                in = false;
            }
            double F = c.feed;
            if (in)
                e.to(false, p[0].x(), p[0].y(), z, F);
            else { // ramp down along the ring, back and forth if it is short
                e.above(p[0]);
                e.to(false, p[0].x(), p[0].y(), z0, c.plunge);
                double per = 0;
                for (int q = 0; q < p.size(); ++q)
                    per += dist(p[q], p[(q + 1) % p.size()]);
                double need = qMax(4.0, (z0 - z) * 12), gone = 0;
                int laps = per > 0.5 ? qBound(1, int(std::ceil(need / per)), 12) : 0;
                need = laps * per;
                for (int a = 0; a < laps; ++a)
                    for (int q = 0; q < p.size(); ++q) {
                        auto &w = p[(q + 1) % p.size()];
                        gone += dist(p[q], w);
                        e.to(false, w.x(), w.y(), z0 + (z - z0) * gone / need, F * 0.7);
                    }
                e.to(false, p[0].x(), p[0].y(), z, c.plunge);
            }
            for (int q = 1; q <= p.size(); ++q)
                e.to(false, p[q % p.size()].x(), p[q % p.size()].y(), z, F);
            in = true;
        }
        e.lift();
    }
    return true;
}
// Lettering with a V-bit: the narrower a place, the shallower the cut. Contours at growing distance from the edge do that.
bool letter(Out &e, const Paths64 &area, double depth, const Cutting &c, const Tool &t, bool *wide) {
    const double tn = std::tan(t.angle / 2 * M_PI / 180), full = t.tip / 2 + depth * tn;
    const double d = qBound(0.04, qMin(0.12, c.step * tn), 0.12), floor = qMax(0.1, t.tip * 0.8);
    struct R {
        QVector<QPointF> p;
        double z;
    };
    QVector<R> all;
    double in = t.tip / 2 + qMin(d, full - t.tip / 2);
    int flat = 0;
    for (int i = 0; i < 3000; ++i) {
        auto g = grow(area, -in);
        if (g.empty())
            break;
        double z = -qMin(depth, (in - t.tip / 2) / tn);
        for (auto &p : g)
            if (p.size() > 2)
                all << R{ring(p), z};
        if (in < full - 1e-9) {
            // where a stroke ends before the next distance, one more line runs along its middle
            for (auto &p : g) {
                if (Area(p) <= 0)
                    continue;
                Paths64 self{p};
                for (auto &h : g)
                    if (Area(h) < 0 && PointInPolygon(h[0], p) == PointInPolygonResult::IsInside)
                        self.push_back(h);
                const double nx = qMin(full, in + d) - in;
                if (!grow(self, -nx).empty())
                    continue;
                double lo = 0, hi = nx;
                for (int b = 0; b < 5; ++b)
                    (grow(self, -(lo + hi) / 2).empty() ? hi : lo) = (lo + hi) / 2;
                if (lo > 0.015)
                    for (auto &m : grow(self, -lo))
                        if (m.size() > 2)
                            all << R{ring(m), -qMin(depth, (in + lo - t.tip / 2) / tn)};
            }
            in = qMin(full, in + d);
        }
        else {
            in += floor;
            ++flat;
        }
    }
    *wide |= flat > 40;
    if (all.isEmpty())
        return false;
    QVector<char> done(all.size(), 0);
    bool down = false;
    for (int k = 0; k < all.size(); ++k) { // nearest next contour, never deeper than one step at once
        QPointF at(e.x < 1e8 ? e.x : 0, e.y < 1e8 ? e.y : 0);
        int b = -1;
        double bd = 1e18;
        for (int j = 0; j < all.size(); ++j) {
            if (done[j])
                continue;
            double m = 1e18;
            for (auto &q : all[j].p)
                m = qMin(m, dist(q, at));
            double cost = down ? m + (all[j].z > e.z + 1e-6 ? 0.5 : 0) : m + (depth + all[j].z) * 0; // near first
            if (!down)
                cost = m - all[j].z * 50; // enter at the shallow outer edge
            if (cost < bd - 1e-9) {
                bd = cost;
                b = j;
            }
        }
        auto p = all[b].p;
        startNear(p, at);
        done[b] = 1;
        if (!down || dist(p[0], at) > qMax(d, floor) * 2.5) {
            e.above(p[0]);
            e.to(false, p[0].x(), p[0].y(), all[b].z, c.plunge);
        } else
            e.to(false, p[0].x(), p[0].y(), all[b].z, c.plunge);
        for (int q = 1; q <= p.size(); ++q)
            e.to(false, p[q % p.size()].x(), p[q % p.size()].y(), all[b].z, c.feed);
        down = true;
    }
    e.lift();
    return true;
}
void drill(Out &e, QPointF p, double depth, const Cutting &c, double d) { // lifts regularly to clear the chips
    e.above(p);
    double peck = qBound(0.3, d, 2.0), z = 0;
    while (z < depth - 1e-6) {
        if (z > 0)
            e.to(true, p.x(), p.y(), -z + 0.2);
        z = qMin(depth, z + peck);
        e.to(false, p.x(), p.y(), -z, c.plunge);
        e.to(true, p.x(), p.y(), 0.5);
    }
    e.lift();
}

// ---- relief -----------------------------------------------------------------
struct Field {
    int w = 0, h = 0;
    double g = 0.1;
    QPointF o; // lower left corner
    std::vector<float> z;
    float at(int i, int j) const { return i < 0 || j < 0 || i >= w || j >= h ? 0.f : z[size_t(j) * w + i]; }
};
Field heights(const Obj &o, double depth, double g) { // 0 = surface; outside of the picture the wood stays
    Field f;
    QRectF b = o.bounds();
    f.g = g;
    f.o = b.topLeft();
    f.w = qMax(2, int(std::ceil(b.width() / g)));
    f.h = qMax(2, int(std::ceil(b.height() / g)));
    f.z.assign(size_t(f.w) * f.h, 0.f);
    QImage im = o.img.convertToFormat(QImage::Format_ARGB32);
    double ppm = im.width() / qMax(0.1, o.w) * g; // pixels per grid step: average first if there are many
    if (ppm > 1.5)
        im = im.scaled(qMax(2, int(im.width() / ppm)), qMax(2, int(im.height() / ppm)), Qt::IgnoreAspectRatio,
                       Qt::SmoothTransformation)
                 .convertToFormat(QImage::Format_ARGB32);
    float lut[256];
    const Params &p = o.p;
    for (int i = 0; i < 256; ++i) {
        double v = i / 255.0;
        if (p.invert)
            v = 1 - v;
        double k = p.contrast >= 0 ? 1 + p.contrast / 100.0 * 3 : 1 + p.contrast / 100.0;
        v = qBound(0.0, (v - 0.5) * k + 0.5 + p.brightness / 200.0, 1.0);
        lut[i] = float(-depth * (1 - std::pow(v, 1 / qMax(0.1, p.gamma))));
    }
    QTransform q = o.xf().inverted();
    double kx = double(im.width()) / o.img.width(), ky = double(im.height()) / o.img.height();
    auto px = [&](int x, int y, float *v, float *a) {
        QRgb c = im.pixel(qBound(0, x, im.width() - 1), qBound(0, y, im.height() - 1));
        *v = lut[qGray(c)];
        *a = qAlpha(c) / 255.f;
    };
    for (int j = 0; j < f.h; ++j)
        for (int i = 0; i < f.w; ++i) {
            QPointF n = q.map(f.o + QPointF((i + 0.5) * g, (j + 0.5) * g));
            if (n.x() < 0 || n.y() < 0 || n.x() > o.img.width() || n.y() > o.img.height())
                continue;
            double x = n.x() * kx - 0.5, y = n.y() * ky - 0.5;
            int x0 = int(std::floor(x)), y0 = int(std::floor(y));
            float s = 0, fx = float(x - x0), fy = float(y - y0);
            for (int a = 0; a < 2; ++a)
                for (int b = 0; b < 2; ++b) {
                    float v, al;
                    px(x0 + a, y0 + b, &v, &al);
                    s += v * al * (a ? fx : 1 - fx) * (b ? fy : 1 - fy); // transparent = surface stays
                }
            f.z[size_t(j) * f.w + i] = s;
        }
    return f;
}
void relief(Out &e, const Obj &o, double depth, const Cutting &c, const Tool &t, double lane) {
    const double g = qBound(0.05, qMin(lane / 2, t.d / 10), 0.2);
    const Field f = heights(o, depth, g);
    // how deep may the tip go without the tool touching the picture anywhere?
    struct Kn {
        int x, y;
        float h;
    };
    std::vector<Kn> kn;
    double reach = qMin(t.d / 2, t.radiusAt(depth) + g);
    int R = int(std::ceil(reach / g));
    for (int y = -R; y <= R; ++y)
        for (int x = -R; x <= R; ++x)
            if (double r = std::hypot(x, y) * g; r <= t.d / 2 + 1e-9 && t.heightAt(r) < depth)
                kn.push_back({x, y, float(t.heightAt(r))});
    const int rows = qMax(1, int(std::ceil(f.h * g / lane)));
    std::vector<std::vector<float>> tip(rows, std::vector<float>(f.w));
    auto rowY = [&](int r) { return qMin(f.h - 1, int((r + 0.5) * f.h / rows)); };
    int nt = int(qMax(1u, std::thread::hardware_concurrency()));
    std::vector<std::thread> th;
    for (int k = 0; k < nt; ++k)
        th.emplace_back([&, k] {
            for (int r = k; r < rows; r += nt)
                for (int i = 0; i < f.w; ++i) {
                    float m = float(-depth);
                    for (auto &q : kn)
                        m = qMax(m, f.at(i + q.x, rowY(r) + q.y) - q.h);
                    tip[r][i] = m;
                }
        });
    for (auto &x : th)
        x.join();
    auto X = [&](int i) { return f.o.x() + (i + 0.5) * g; };
    auto Y = [&](int r) { return f.o.y() + (rowY(r) + 0.5) * g; };
    // one row, points thinned out where the height changes evenly
    auto drive = [&](const std::vector<float> &z, int a, int b, double y, double F, bool enter) {
        int s = a < b ? 1 : -1;
        if (enter) {
            e.above({X(a), y});
            e.to(false, X(a), y, z[a], c.plunge);
        } else
            e.to(false, X(a), y, z[a], F);
        int from = a;
        while (from != b) {
            int to = from + s;
            double lo = -1e9, hi = 1e9; // slopes that stay within 0.008 mm
            for (int i = from + s;; i += s) {
                double d = std::abs(i - from), m = (z[i] - z[from]) / d;
                if (m < lo || m > hi)
                    break;
                to = i;
                lo = qMax(lo, (z[i] - 0.008 - z[from]) / d);
                hi = qMin(hi, (z[i] + 0.008 - z[from]) / d);
                if (i == b)
                    break;
            }
            // steep ways down must be slower
            double dx = std::abs(to - from) * g, dz = z[from] - z[to], q = std::hypot(dx, dz), v = F;
            if (dz > 0 && dz / q * v > c.plunge)
                v = c.plunge * q / dz;
            e.to(false, X(to), y, z[to], v);
            from = to;
        }
    };
    const int levels = passesFor(depth, c.step);
    const double left = levels > 1 ? 0.25 : 0; // stock left for the last pass
    const int skip = qMax(1, int(t.type == Tool::V ? 0.35 / lane : t.d * 0.4 / lane));
    for (int k = 1; k < levels || (k == levels && levels > 1); ++k) {
        bool rev = false;
        for (int r = 0; r < rows; r += skip) {
            std::vector<float> z(f.w);
            std::vector<char> need(f.w);
            for (int i = 0; i < f.w; ++i) {
                float w = tip[r][i];
                for (int q = 1; q < skip; ++q) // never deeper than the finished shape between the coarse rows
                    w = qMax(w, qMax(tip[qMin(rows - 1, r + q / 2)][i], tip[qMax(0, r - q / 2)][i]));
                w += float(left);
                z[i] = qMin(0.f, qMax(w, float(-depth * k / levels)));
                need[i] = w < -depth * (k - 1) / levels - 0.02;
            }
            struct Seg {
                int a, b;
            };
            std::vector<Seg> sg;
            for (int i = 0; i < f.w; ++i)
                if (need[i]) {
                    int b = i;
                    while (b + 1 < f.w && need[b + 1])
                        ++b;
                    if (!sg.empty() && (i - sg.back().b) * g < 3)
                        sg.back().b = b;
                    else
                        sg.push_back({i, b});
                    i = b;
                }
            if (rev) {
                std::reverse(sg.begin(), sg.end());
                for (auto &q : sg)
                    std::swap(q.a, q.b);
            }
            for (auto &q : sg)
                if (q.a != q.b)
                    drive(z, q.a, q.b, Y(r), c.feed, true);
            rev = !rev;
        }
        e.lift();
    }
    for (int r = 0; r < rows; ++r) // last pass over everything
        drive(tip[r], r % 2 ? f.w - 1 : 0, r % 2 ? 0 : f.w - 1, Y(r), c.feed, r == 0);
    e.lift();
}
} // namespace

// ---- suggestions ------------------------------------------------------------
QVector<int> millOpsFor(const Obj &o) {
    using M = MillParams;
    if (o.kind == Obj::Image)
        return {M::Relief};
    if (o.kind == Obj::Program)
        return {};
    if (o.pcb == 1)
        return {M::Isolate, M::Cut};
    if (o.pcb == 3)
        return {M::Drill};
    bool area = false;
    for (auto &l : linesOf(o))
        area |= l.closed;
    if (!area)
        return {M::Engrave};
    return {M::Cut, M::Hole, M::Engrave, M::Letter, M::Pocket, M::Drill};
}
int millOpOf(const Obj &o) {
    using M = MillParams;
    if (o.m.op != M::Auto)
        return millOpsFor(o).contains(o.m.op) ? o.m.op : int(M::Auto);
    if (o.isText)
        return M::Letter;
    auto l = millOpsFor(o);
    return l.isEmpty() ? int(M::Auto) : l[0];
}
static double biggestHole(const Obj &o) {
    double d = 0;
    for (auto &l : linesOf(o)) {
        QRectF b = QPolygonF(l.p).boundingRect();
        d = qMax(d, qMin(b.width(), b.height()));
    }
    return d;
}
Tool toolFor(const Obj &o, const MillOptions &m) {
    const auto all = millTools();
    auto by = [&](const QString &id) {
        for (auto &t : all)
            if (t.id == id)
                return t;
        return all[4];
    };
    if (!o.m.tool.isEmpty())
        for (auto &t : all)
            if (t.id == o.m.tool)
                return t;
    const bool pcb = m.material == "pcb";
    switch (millOpOf(o)) {
    case MillParams::Engrave: return by("v20");
    case MillParams::Letter: return by("v60");
    case MillParams::Isolate: return by("v20");
    case MillParams::Relief: return by("b2");
    case MillParams::Drill:
        if (pcb)
            return by(biggestHole(o) < 0.95 ? "d0.8" : "d1");
        return by(biggestHole(o) >= 3.1 ? "f3.175" : biggestHole(o) >= 1.95 ? "f2" : "f1");
    default: return by(pcb ? "f1.5" : "f3.175");
    }
}
double depthFor(const Obj &o, const MillOptions &m) {
    int op = millOpOf(o);
    if (op == MillParams::Cut || op == MillParams::Hole || (op == MillParams::Drill && o.m.through))
        return m.thick + m.through;
    return o.m.depth;
}
Cutting cuttingFor(const Tool &t, const Obj &o, const MillOptions &m) {
    Material a = materialOf(m);
    Cutting c{a.feed, a.plunge, a.step};
    int op = millOpOf(o);
    double k = qMin(1.0, t.d / 3.175);
    if (t.type == Tool::V) { // only the thin tip cuts
        c.feed *= op == MillParams::Isolate ? 0.8 : 0.7;
        c.step = qMin(c.step, 0.5);
        c.plunge *= 0.6;
    } else {
        c.feed *= std::pow(k, 0.6);
        c.plunge *= std::pow(k, 0.7);
        c.step *= k;
    }
    if (op == MillParams::Relief)
        c.feed *= 1.2;
    c.feed *= m.tempo;
    c.plunge *= m.tempo;
    if (o.m.feed > 0)
        c.feed = o.m.feed;
    if (o.m.step > 0)
        c.step = o.m.step;
    c.feed = qMin(c.feed, qMin(gs(m.grbl, 110, 1e9), gs(m.grbl, 111, 1e9)));
    c.plunge = qMin(c.plunge, qMin(c.feed, gs(m.grbl, 112, 1e9)));
    c.feed = std::round(qMax(10.0, c.feed));
    c.plunge = std::round(qMax(5.0, c.plunge));
    c.step = qMax(0.02, c.step);
    return c;
}

// ---- the whole job ----------------------------------------------------------
MillJob generateMill(const Doc &d, const MillOptions &o) {
    MillJob j;
    struct Item {
        const Obj *o;
        Tool t;
        int op, rank;
    };
    QVector<Item> it;
    bool prog = false;
    for (auto &q : d) {
        if (!q.on)
            continue;
        int op = millOpOf(q);
        if (op == MillParams::Auto) {
            prog |= q.kind == Obj::Program;
            if (q.kind != Obj::Program)
                j.notes << L("„%1“ lässt sich so nicht fräsen und wird ausgelassen.", "“%1” cannot be milled like this and is skipped.")
                               .arg(q.name);
            continue;
        }
        static const QMap<int, int> rank{{MillParams::Relief, 0},  {MillParams::Isolate, 1}, {MillParams::Engrave, 2},
                                         {MillParams::Letter, 2},  {MillParams::Pocket, 3},  {MillParams::Drill, 4},
                                         {MillParams::Hole, 5},    {MillParams::Cut, 6}};
        it << Item{&q, toolFor(q, o), op, rank.value(op)};
    }
    if (prog)
        j.notes << L("Importierter G-Code lässt sich hier nicht umrechnen. Er geht über das Menü „Laser → G-Code unverändert senden“.",
                     "Imported G-code cannot be converted here. Use the menu “Laser → Send G-code unchanged”.");
    if (it.isEmpty()) {
        j.error = L("Es gibt nichts zu fräsen", "There is nothing to mill");
        return j;
    }
    // cutting out comes last so that the part stays firm; otherwise as few tool changes as possible
    std::stable_sort(it.begin(), it.end(), [](const Item &a, const Item &b) { return a.rank < b.rank; });
    QVector<QVector<Item>> groups;
    for (auto &x : it) {
        int g = -1;
        for (int k = groups.size() - 1; k >= 0; --k) {
            if (groups[k][0].t.id == x.t.id)
                g = k;
            if (g >= 0 || (x.rank >= 5 && groups[k].last().rank >= 5))
                break;
        }
        // a tool may be used earlier than its last work only if nothing gets cut loose by that
        if (g >= 0 && x.rank >= 5 && g != groups.size() - 1)
            g = -1;
        if (g < 0)
            groups << QVector<Item>{x};
        else
            groups[g] << x;
    }
    for (auto &gr : groups) {
        MillStep s;
        s.tool = gr[0].t;
        Out e(s, o);
        for (const char *l : {"G21", "G90", "G94", "G17"})
            e.raw(l);
        e.lift();
        if (!o.spindleByHand) {
            e.raw("M3S" + Out::n(o.maxS() * qBound(1.0, o.spindle, 100.0) / 100));
            e.raw("G4P" + Out::n(o.spinUp)); // let the motor reach its speed
        }
        for (auto &x : gr) {
            const Obj &q = *x.o;
            const Tool &t = x.t;
            Cutting c = cuttingFor(t, q, o);
            double depth = depthFor(q, o);
            if (depth > o.thick + o.through + 1e-6) {
                j.notes << L("„%1“ ist mit %2 mm tiefer als das Werkstück dick ist und wird begrenzt.",
                             "“%1” is %2 mm deep, more than the workpiece is thick, and is limited.")
                               .arg(q.name)
                               .arg(depth);
                depth = o.thick;
            }
            const double r = t.type == Tool::V ? t.radiusAt(depth) : t.d / 2;
            static const QMap<int, QPair<const char *, const char *>> nm{
                {MillParams::Cut, {"%1 ausschneiden", "cut out %1"}},       {MillParams::Hole, {"Öffnung %1 ausschneiden", "cut opening %1"}},
                {MillParams::Engrave, {"%1 gravieren", "engrave %1"}},      {MillParams::Letter, {"Schrift/Fläche %1 gravieren", "letter %1"}},
                {MillParams::Pocket, {"Tasche %1", "pocket %1"}},           {MillParams::Drill, {"%1 bohren", "drill %1"}},
                {MillParams::Relief, {"Relief %1", "relief %1"}},           {MillParams::Isolate, {"Leiterbahnen %1 freilegen", "isolate %1"}}};
            auto w = nm.value(x.op);
            s.work << L(w.first, w.second).arg("„" + q.name + "“");
            int before = s.path.moves.size();
            if (x.op == MillParams::Cut || x.op == MillParams::Hole) {
                Paths64 reg = regionOf(q), a = grow(reg, x.op == MillParams::Cut ? r : -r);
                int hin = int(reg.size()) - outers(reg), hout = int(a.size()) - outers(a);
                if (x.op == MillParams::Cut && hout < hin)
                    j.notes << L("„%1“: %2 Öffnung(en) sind schmaler als der Fräser und bleiben zu.",
                                 "“%1”: %2 opening(s) are narrower than the bit and stay closed.")
                                   .arg(q.name)
                                   .arg(hin - hout);
                if (x.op == MillParams::Cut && outers(a) < outers(reg))
                    j.notes << L("„%1“: Teile liegen zu dicht beieinander für diesen Fräser und hängen zusammen.",
                                 "“%1”: parts are too close together for this bit and stay connected.")
                                   .arg(q.name);
                // small inner contours first, the outer edge last
                std::sort(a.begin(), a.end(), [](const Path64 &u, const Path64 &v) {
                    double p = Area(u), k = Area(v);
                    bool hu = p < 0, hv = k < 0;
                    return hu != hv ? hu : std::fabs(p) < std::fabs(k);
                });
                for (auto &p : a) {
                    double l = len(p), th = qBound(0.6, o.thick * 0.35, 1.5);
                    bool big = Area(p) > 0 || std::fabs(Area(p)) / K / K > 150;
                    int tabs = q.m.tabs && big && o.thick > 0.8 && l > 25 ? qBound(2, int(std::lround(l / 80)), 12) : 0;
                    if (tabs == 2 && l > 60)
                        tabs = 3;
                    contour(e, ring(p), depth, c, tabs, -(o.thick - th), t.d + qBound(1.5, l / 60, 4.0));
                }
            } else if (x.op == MillParams::Engrave) {
                auto ls = linesOf(q);
                QPointF at;
                while (!ls.isEmpty()) { // short ways between the lines
                    int b = 0;
                    double bd = 1e18;
                    for (int i = 0; i < ls.size(); ++i)
                        for (bool end : {false, true})
                            if (double m = dist(end ? ls[i].p.last() : ls[i].p.first(), at); m < bd - 1e-9) {
                                bd = m;
                                b = i;
                            }
                    Line l = ls.takeAt(b);
                    if (!l.closed && dist(l.p.last(), at) < dist(l.p.first(), at))
                        std::reverse(l.p.begin(), l.p.end());
                    follow(e, l, depth, c);
                    at = QPointF(e.x, e.y);
                }
            } else if (x.op == MillParams::Letter) {
                bool wide = false, ok;
                if (t.type == Tool::V)
                    ok = letter(e, regionOf(q), depth, c, t, &wide);
                else
                    ok = pocket(e, regionOf(q), depth, c, t.d / 2);
                if (!ok)
                    j.notes << L("„%1“ ist zu fein für diesen Fräser.", "“%1” is too fine for this bit.").arg(q.name);
                if (wide)
                    j.notes << L("„%1“ hat breite Flächen, mit dem V-Stichel dauert das lange. „Tasche“ mit einem Fräser geht schneller.",
                                 "“%1” has wide areas; this takes long with a V-bit. A “Pocket” with an end mill is faster.")
                                   .arg(q.name);
            } else if (x.op == MillParams::Pocket) {
                Paths64 reg = regionOf(q);
                double pr = t.type == Tool::V ? qMax(t.tip / 2, 0.05) : t.d / 2;
                if (t.type == Tool::V)
                    reg = grow(reg, -(t.radiusAt(depth) - pr));
                if (!pocket(e, reg, depth, c, pr))
                    j.notes << L("„%1“ ist zu schmal für diesen Fräser.", "“%1” is too narrow for this bit.").arg(q.name);
            } else if (x.op == MillParams::Drill) {
                auto ls = linesOf(q);
                QPointF at;
                int small = 0;
                while (!ls.isEmpty()) {
                    int b = 0;
                    double bd = 1e18;
                    for (int i = 0; i < ls.size(); ++i)
                        if (double m = dist(QPolygonF(ls[i].p).boundingRect().center(), at); m < bd) {
                            bd = m;
                            b = i;
                        }
                    Line l = ls.takeAt(b);
                    QRectF bx = QPolygonF(l.p).boundingRect();
                    double hd = qMin(bx.width(), bx.height());
                    if (hd > t.d + 0.05 && t.type == Tool::Flat) { // the bit walks around to make the hole larger
                        Path64 p;
                        for (auto &v : l.p)
                            p.push_back(P(v));
                        Paths64 one = Union(Paths64{p}, FillRule::NonZero);
                        if (!pocket(e, one, depth, c, t.d / 2))
                            drill(e, bx.center(), depth, c, t.d);
                    } else {
                        small += hd < t.d - 0.11;
                        drill(e, bx.center(), depth, c, t.d);
                    }
                    at = bx.center();
                }
                if (small)
                    j.notes << L("„%1“: %2 Löcher werden größer als gezeichnet, weil der Bohrer %3 mm hat.",
                                 "“%1”: %2 holes become larger than drawn because the drill measures %3 mm.")
                                   .arg(q.name)
                                   .arg(small)
                                   .arg(t.d);
            } else if (x.op == MillParams::Isolate) {
                Paths64 reg = regionOf(q);
                double tr = t.radiusAt(depth);
                Paths64 a = grow(reg, tr);
                if (outers(a) < outers(reg))
                    j.notes << L("„%1“: An %2 Stelle(n) ist der Abstand enger als die Fräsbreite (%3 mm). Dort bleiben Leiterbahnen "
                                 "verbunden.",
                                 "“%1”: in %2 place(s) the gap is narrower than the cut (%3 mm). Tracks stay connected there.")
                                   .arg(q.name)
                                   .arg(outers(reg) - outers(a))
                                   .arg(2 * tr, 0, 'f', 2);
                for (int k = 0; k < q.m.lanes; ++k) {
                    if (k)
                        a = grow(reg, tr + k * tr * 1.4);
                    QVector<Line> ls;
                    for (auto &p : a)
                        ls << Line{ring(p), true};
                    while (!ls.isEmpty()) {
                        QPointF at(e.x < 1e8 ? e.x : 0, e.y < 1e8 ? e.y : 0);
                        int b = 0;
                        double bd = 1e18;
                        for (int i = 0; i < ls.size(); ++i)
                            for (auto &v : ls[i].p)
                                if (double m = dist(v, at); m < bd) {
                                    bd = m;
                                    b = i;
                                }
                        Line l = ls.takeAt(b);
                        startNear(l.p, at);
                        follow(e, l, depth, c);
                    }
                }
            } else if (x.op == MillParams::Relief) {
                double lane = (t.type == Tool::Flat ? 0.25 : 0.12) * t.d;
                if (t.type == Tool::V)
                    lane = 0.2;
                lane *= q.m.fine == 0 ? 1.8 : q.m.fine == 2 ? 0.6 : 1;
                relief(e, q, depth, c, t, qMax(0.05, lane));
            }
            if (s.path.moves.size() == before)
                s.work.removeLast();
        }
        if (s.work.isEmpty())
            continue;
        e.lift();
        if (!o.spindleByHand)
            e.raw("M5");
        if (o.returnHome) {
            e.raw("G0X0Y0");
            s.path.moves.push_back({0, 0, -1, 0, float(o.safeZ)});
            s.path.moveLine << s.path.lines.size() - 1;
        }
        // time: the look-ahead of GRBL knows only X and Y here, moves in Z are added
        double z = o.safeZ, extra = 0, vz = qMax(1.0, gs(o.grbl, 112, 500));
        QPointF at;
        for (auto &m : s.path.moves) {
            if (dist(at, {m.x, m.y}) < 1e-6)
                extra += std::fabs(m.z - z) / (m.s < 0 ? vz : qMin(vz, double(qMax(1.f, m.f)))) * 60 + 0.05;
            z = m.z;
            at = {m.x, m.y};
        }
        s.path.seconds = estimateSeconds(s.path.moves, o.grbl) + extra + 2;
        s.path.burn = s.path.travel = e.area;
        j.area = j.area.isNull() ? e.area : j.area.united(e.area);
        j.seconds += s.path.seconds;
        j.deepest = qMin(j.deepest, s.deepest);
        j.steps << s;
    }
    if (j.steps.isEmpty()) {
        j.error = L("Es gibt nichts zu fräsen", "There is nothing to mill") + (j.notes.isEmpty() ? "" : "\n\n• " + j.notes.join("\n• "));
        return j;
    }
    if (j.area.right() > o.stock.width() + 0.01 || j.area.bottom() > o.stock.height() + 0.01 || j.area.left() < -0.01 ||
        j.area.top() < -0.01)
        j.notes << L("Der Fräser kommt über den Rand des Werkstücks hinaus (X %1 bis %2, Y %3 bis %4 mm). Dort dürfen keine Klemmen sein.",
                     "The bit goes beyond the edge of the workpiece (X %1 to %2, Y %3 to %4 mm). No clamps may be there.")
                       .arg(j.area.left(), 0, 'f', 1)
                       .arg(j.area.right(), 0, 'f', 1)
                       .arg(j.area.top(), 0, 'f', 1)
                       .arg(j.area.bottom(), 0, 'f', 1);
    if (j.deepest < -o.thick - 1e-6)
        j.notes << L("Es wird durch das Werkstück hindurch gefräst: bitte eine Opferplatte unterlegen.",
                     "The bit goes right through the workpiece: please put a waste board underneath.");
    j.notes.removeDuplicates();
    return j;
}

// ---- result picture ---------------------------------------------------------
QVector<float> millHeights(const MillJob &j, const QRectF &a, double g, int *W, int *H) {
    const int w = *W = qMax(1, int(std::ceil(a.width() / g))), h = *H = qMax(1, int(std::ceil(a.height() / g)));
    QVector<float> z(qsizetype(w) * h, 0.f);
    float *out = z.data();
    for (auto &s : j.steps) {
        struct Kn {
            int y, x0, x1;
            const float *h;
        };
        const int R = int(std::ceil(s.tool.d / 2 / g));
        std::vector<float> prof(size_t(2 * R + 1) * (2 * R + 1));
        for (int y = -R; y <= R; ++y)
            for (int x = -R; x <= R; ++x) {
                double r = std::hypot(x, y) * g;
                prof[size_t(y + R) * (2 * R + 1) + x + R] = float(s.tool.heightAt(r <= s.tool.d / 2 + g * 0.35 ? qMin(r, s.tool.d / 2) : 1e9));
            }
        // strips are worked on in parallel, each thread only touches its own rows
        int nt = int(qMax(1u, std::thread::hardware_concurrency()));
        std::vector<std::thread> th;
        for (int k = 0; k < nt; ++k)
            th.emplace_back([&, k] {
                int lo = int(qint64(h) * k / nt), hi = int(qint64(h) * (k + 1) / nt);
                double px = 0, py = 0, pz = 1;
                for (auto &m : s.path.moves) {
                    if (m.z < 0 || pz < 0) {
                        double l = std::hypot(m.x - px, m.y - py), top = qMax(m.y, py), bot = qMin(m.y, py);
                        if ((top - a.top()) / g + R >= lo && (bot - a.top()) / g - R <= hi) {
                            int n = qMax(1, int(std::ceil(l / qMax(g, qMin(s.tool.d * 0.04, 0.5)))));
                            for (int i = 0; i <= n; ++i) {
                                double t = double(i) / n, zz = pz + (m.z - pz) * t;
                                if (zz >= 0)
                                    continue;
                                int cx = int(std::floor((px + (m.x - px) * t - a.left()) / g)),
                                    cy = int(std::floor((py + (m.y - py) * t - a.top()) / g));
                                int r = qMin(R, int(std::ceil(s.tool.radiusAt(-zz) / g)));
                                for (int y = qMax(lo, cy - r); y <= qMin(hi - 1, cy + r); ++y) {
                                    const float *q = prof.data() + size_t(y - cy + R) * (2 * R + 1) + R - cx;
                                    float *d = out + qsizetype(y) * w;
                                    for (int x = qMax(0, cx - r); x <= qMin(w - 1, cx + r); ++x)
                                        d[x] = qMin(d[x], float(zz) + q[x]);
                                }
                            }
                        }
                    }
                    px = m.x;
                    py = m.y;
                    pz = m.z;
                }
            });
        for (auto &x : th)
            x.join();
    }
    return z;
}
QImage millResult(const MillJob &j, const MillOptions &o, QRectF *area) {
    QRectF a(0, 0, o.stock.width(), o.stock.height());
    if (!j.area.isNull())
        a = a.united(j.area.adjusted(-1, -1, 1, 1));
    *area = a;
    double g = qMax(0.08, std::sqrt(a.width() * a.height() / 2.2e6));
    int w, h;
    auto z = millHeights(j, a, g, &w, &h);
    static const QMap<QString, QRgb> col{{"soft", qRgb(226, 190, 138)}, {"ply", qRgb(214, 178, 128)}, {"hard", qRgb(176, 122, 78)},
                                         {"acryl", qRgb(176, 205, 222)}, {"pcb", qRgb(202, 128, 74)}, {"foam", qRgb(222, 224, 226)}};
    const QRgb c = col.value(o.material, qRgb(214, 178, 128)), inner = o.material == "pcb" ? qRgb(196, 186, 130) : c;
    QImage im(w, h, QImage::Format_ARGB32_Premultiplied);
    im.fill(Qt::transparent);
    const float lim = float(-o.thick - 1e-3);
    for (int y = 0; y < h; ++y) {
        auto d = reinterpret_cast<QRgb *>(im.scanLine(h - 1 - y));
        for (int x = 0; x < w; ++x) {
            double X = a.left() + (x + 0.5) * g, Y = a.top() + (y + 0.5) * g;
            float v = z[qsizetype(y) * w + x];
            if (X < 0 || Y < 0 || X > o.stock.width() || Y > o.stock.height())
                continue;
            if (v <= lim) { // cut right through
                d[x] = qRgb(38, 42, 47);
                continue;
            }
            float zl = x ? z[qsizetype(y) * w + x - 1] : v, zr = x + 1 < w ? z[qsizetype(y) * w + x + 1] : v,
                  zd = y ? z[qsizetype(y - 1) * w + x] : v, zu = y + 1 < h ? z[qsizetype(y + 1) * w + x] : v;
            zl = qMax(zl, v - 3);
            zr = qMax(zr, v - 3);
            zd = qMax(zd, v - 3);
            zu = qMax(zu, v - 3);
            double nx = (zl - zr) / (2 * g), ny = (zd - zu) / (2 * g), nn = std::sqrt(nx * nx + ny * ny + 1);
            double li = (-0.45 * nx + 0.45 * ny + 0.77) / nn; // light from the upper left
            double sh = qBound(0.25, 0.3 + 0.9 * li, 1.25) * (1 - 0.35 * qBound(0.0, double(-v) / qMax(0.5, o.thick), 1.0));
            QRgb b = v < -0.02 ? inner : c;
            d[x] = qRgb(qBound(0, int(qRed(b) * sh), 255), qBound(0, int(qGreen(b) * sh), 255), qBound(0, int(qBlue(b) * sh), 255));
        }
    }
    return im;
}
