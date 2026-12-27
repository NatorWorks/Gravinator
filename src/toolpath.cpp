// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Sascha Pape
#include "toolpath.h"
#include "import.h"
#include <QPainter>
#include <QHash>
#include <algorithm>

namespace {
struct Run {
    double a, b, s;
}; // interval on a scan line, power in percent

class Emitter {
  public:
    Toolpath &t;
    const JobOptions &o;
    double smax;
    bool dyn = true, first = true;
    QByteArray lx, ly, ls, lf;
    int modal = -1;
    int spindle = 0;
    bool air = false;
    double x0 = 1e18, y0 = 1e18, x1 = -1e18, y1 = -1e18, bx0 = 1e18, by0 = 1e18, bx1 = -1e18, by1 = -1e18, px = 0, py = 0;
    Emitter(Toolpath &tp, const JobOptions &op) : t(tp), o(op), smax(op.maxS()) {}
    static QByteArray num(double v, int dec) {
        QByteArray s = QByteArray::number(v, 'f', dec);
        if (s.contains('.')) {
            while (s.endsWith('0'))
                s.chop(1);
            if (s.endsWith('.'))
                s.chop(1);
        }
        return s == "-0" ? QByteArray("0") : s;
    }
    void raw(const char *l) { t.lines << l; }
    void begin(const Params &p) {
        int want = p.dynamic && !o.oldGrbl ? 4 : 3;
        if (want != spindle) {
            t.lines << (want == 4 ? "M4S0" : "M3S0");
            ls = "0";
            spindle = want;
        }
        if (p.air != air) {
            air = p.air;
            raw(air ? "M8" : "M9");
        }
    }
    void go(double x, double y, double s, double f) { // s<0: rapid
        x += o.offset.x();
        y += o.offset.y();
        QByteArray X = num(x, 3), Y = num(y, 3), l;
        bool rapid = s < 0;
        int g = rapid ? 0 : 1;
        bool cx = X != lx, cy = Y != ly;
        if (!cx && !cy)
            return;
        if (g != modal) {
            l += rapid ? "G0" : "G1";
            modal = g;
        }
        if (cx)
            l += 'X' + X;
        if (cy)
            l += 'Y' + Y;
        // power 0 is sent with every rapid as well: keeps the beam off even without laser mode
        QByteArray S = num(rapid ? 0 : qBound(0.0, s, 100.0) * smax / 100, smax < 1000 ? 1 : 0);
        if (S != ls) {
            l += 'S' + S;
            ls = S;
        }
        if (!rapid) {
            QByteArray F = num(f, 0);
            if (F != lf) {
                l += 'F' + F;
                lf = F;
            }
        }
        t.lines << l;
        t.moves.push_back({x, y, float(s), float(f)});
        t.moveLine << t.lines.size() - 1;
        lx = X;
        ly = Y;
        x0 = qMin(x0, x);
        x1 = qMax(x1, x);
        y0 = qMin(y0, y);
        y1 = qMax(y1, y);
        if (s > 0) {
            bx0 = qMin(bx0, qMin(x, px));
            bx1 = qMax(bx1, qMax(x, px));
            by0 = qMin(by0, qMin(y, py));
            by1 = qMax(by1, qMax(y, py));
        }
        px = x;
        py = y;
    }
};

double overscan(const JobOptions &o, double f, double ang) {
    if (o.overscanMode == 2)
        return 0;
    if (o.overscanMode == 1)
        return o.overscan;
    double c = std::fabs(std::cos(ang)), s = std::fabs(std::sin(ang)), ax = gs(o.grbl, 120, 500), ay = gs(o.grbl, 121, 500);
    double a = qMin(c > 1e-6 ? ax / c : 1e9, s > 1e-6 ? ay / s : 1e9), v = f / 60;
    return qMin(v * v / (2 * qMax(a, 1.0)) * 1.1 + 0.1, 40.0); // distance to reach full speed
}
double snapped(const JobOptions &o, double pitch, double ang) {
    if (!o.snapPitch || o.grbl.isEmpty())
        return pitch;
    // rows advance perpendicular to the scan direction
    double c = std::fabs(std::cos(ang)), steps;
    if (c > 0.99999)
        steps = gs(o.grbl, 101, 0);
    else if (c < 1e-5)
        steps = gs(o.grbl, 100, 0);
    else
        return pitch;
    if (steps <= 0)
        return pitch;
    return qMax(1.0, std::round(pitch * steps)) / steps;
}
struct Scan {
    double ang, pitch, v0;
}; // rows at v0 + i*pitch in the coordinate system rotated by ang

// One scan line. Gaps wider than the run-up are crossed at rapid speed, burnt stretches always at constant speed.
void emitRow(Emitter &e, const Scan &sc, double v, const QVector<Run> &r, bool rev, double f, double os) {
    if (r.isEmpty())
        return;
    double c = std::cos(sc.ang), s = std::sin(sc.ang), sh = rev ? e.o.scanOffset : 0;
    auto P = [&](double u, double pw) {
        u += sh;
        e.go(u * c - v * s, u * s + v * c, pw, f);
    };
    int n = r.size();
    auto R = [&](int i) {
        Run q = r[rev ? n - 1 - i : i];
        if (rev)
            std::swap(q.a, q.b);
        return q;
    };
    double dir = rev ? -1 : 1;
    for (int i = 0; i < n;) {
        int j = i;
        while (j + 1 < n && std::fabs(R(j + 1).a - R(j).b) <= 2 * os + 2)
            ++j;
        P(R(i).a - dir * os, -1);
        double u = R(i).a - dir * os;
        for (int k = i; k <= j; ++k) {
            Run q = R(k);
            if (std::fabs(q.a - u) > 5e-4)
                P(q.a, 0);
            P(q.b, q.s);
            u = q.b;
        }
        if (os > 0)
            P(u + dir * os, 0);
        i = j + 1;
    }
}

struct Poly {
    QVector<QPointF> p;
    bool closed;
    QRectF box;
};
QVector<Poly> flatten(const Obj &o, double tol) {
    const double K = 0.5 / qMax(tol, 1e-4);
    QVector<Poly> out;
    for (auto &q : o.path.toSubpathPolygons(o.xf() * QTransform::fromScale(K, K))) {
        QVector<QPointF> v;
        for (auto &a : q) {
            QPointF b = a / K;
            if (v.isEmpty() || std::hypot(b.x() - v.last().x(), b.y() - v.last().y()) > 1e-6)
                v << b;
        }
        if (v.size() < 2)
            continue;
        bool cl = v.size() > 3 && std::hypot(v[0].x() - v.last().x(), v[0].y() - v.last().y()) < 1e-4;
        Poly g{v, cl, QPolygonF(v).boundingRect()};
        out << g;
    }
    return out;
}
// Joins loose segments (typical for DXF) into continuous contours
void joinPolys(QVector<Poly> &ps) {
    if (ps.size() > 20000)
        return;
    QHash<QPair<qint64, qint64>, QVector<int>> ends;
    auto key = [](QPointF p) { return qMakePair(qint64(std::llround(p.x() * 200)), qint64(std::llround(p.y() * 200))); };
    QVector<char> used(ps.size(), 0);
    for (int i = 0; i < ps.size(); ++i)
        if (!ps[i].closed) {
            ends[key(ps[i].p.first())] << i;
            ends[key(ps[i].p.last())] << i;
        }
    QVector<Poly> out;
    for (int i = 0; i < ps.size(); ++i) {
        if (used[i])
            continue;
        used[i] = 1;
        Poly c = ps[i];
        if (!c.closed)
            for (int side = 0; side < 2; ++side) {
                for (;;) {
                    if (c.p.size() > 3 && key(c.p.first()) == key(c.p.last())) {
                        c.closed = true;
                        c.p.last() = c.p.first();
                        break;
                    }
                    int f = -1;
                    for (int j : ends.value(key(c.p.last())))
                        if (!used[j]) {
                            f = j;
                            break;
                        }
                    if (f < 0)
                        break;
                    used[f] = 1;
                    auto q = ps[f].p;
                    if (key(q.first()) != key(c.p.last()))
                        std::reverse(q.begin(), q.end());
                    for (int k = 1; k < q.size(); ++k)
                        c.p << q[k];
                }
                if (c.closed)
                    break;
                std::reverse(c.p.begin(), c.p.end());
            }
        c.box = QPolygonF(c.p).boundingRect();
        out << c;
    }
    ps = out;
}
bool inside(const Poly &a, const Poly &b) { // a inside b
    if (!b.closed || !b.box.contains(a.box) || a.box == b.box)
        return false;
    QPointF q = a.p[0];
    bool in = false;
    for (int i = 0, j = b.p.size() - 1; i < b.p.size(); j = i++) {
        QPointF u = b.p[i], v = b.p[j];
        if ((u.y() > q.y()) != (v.y() > q.y()) && q.x() < (v.x() - u.x()) * (q.y() - u.y()) / (v.y() - u.y()) + u.x())
            in = !in;
    }
    return in;
}

void doLines(Emitter &e, const Obj &o) {
    auto ps = flatten(o, e.o.tolerance);
    joinPolys(ps);
    int n = ps.size();
    for (auto &p : ps) {
        if (p.closed && p.p.size() > 8) {
            int h = p.p.size() / 2;
            auto a = simplify(p.p.mid(0, h + 1), e.o.tolerance), b = simplify(p.p.mid(h), e.o.tolerance);
            a.removeLast();
            p.p = a + b;
        } else
            p.p = simplify(p.p, e.o.tolerance);
    }
    QVector<QVector<int>> parents(n);
    QVector<int> wait(n, 0);
    if (e.o.innerFirst && n <= 4000)
        for (int i = 0; i < n; ++i)
            for (int j = 0; j < n; ++j)
                if (i != j && inside(ps[i], ps[j])) {
                    parents[i] << j;
                    ++wait[j];
                }
    QVector<int> order;
    QVector<char> done(n, 0);
    QPointF cur(e.px - e.o.offset.x(), e.py - e.o.offset.y());
    for (int k = 0; k < n; ++k) {
        int best = -1, rev = 0;
        double bd = 1e300;
        for (int i = 0; i < n; ++i)
            if (!done[i] && !wait[i]) {
                auto D = [&](QPointF q) {
                    q -= cur;
                    return q.x() * q.x() + q.y() * q.y();
                };
                double d = D(ps[i].p.first());
                if (d < bd) {
                    bd = d;
                    best = i;
                    rev = 0;
                }
                if (!ps[i].closed) {
                    d = D(ps[i].p.last());
                    if (d < bd) {
                        bd = d;
                        best = i;
                        rev = 1;
                    }
                }
            }
        if (best < 0)
            break;
        done[best] = 1;
        if (rev)
            std::reverse(ps[best].p.begin(), ps[best].p.end());
        for (int q : parents[best])
            --wait[q];
        order << best;
        cur = ps[best].p.last();
    }
    for (int pass = 0; pass < o.p.passes; ++pass)
        for (int i : order) {
            auto &p = ps[i].p;
            e.go(p[0].x(), p[0].y(), -1, 0);
            for (int k = 1; k < p.size(); ++k)
                e.go(p[k].x(), p[k].y(), o.p.power, o.p.speed);
        }
}

void doFill(Emitter &e, const Obj &o, double angDeg) {
    auto ps = flatten(o, e.o.tolerance);
    double ang = angDeg * M_PI / 180, c = std::cos(ang), s = std::sin(ang);
    double pitch = snapped(e.o, 1 / o.p.lpmm, ang);
    struct Edge {
        double u0, v0, u1, v1;
        int d;
    };
    QVector<Edge> ed;
    double v0 = 1e18, v1 = -1e18;
    for (auto &p : ps) {
        int n = p.p.size();
        for (int i = 0; i < n; ++i) {
            QPointF a = p.p[i], b = p.p[(i + 1) % n];
            double ua = a.x() * c + a.y() * s, va = -a.x() * s + a.y() * c, ub = b.x() * c + b.y() * s,
                   vb = -b.x() * s + b.y() * c;
            v0 = qMin(v0, va);
            v1 = qMax(v1, va);
            if (va == vb)
                continue;
            if (va < vb)
                ed.push_back({ua, va, ub, vb, 1});
            else
                ed.push_back({ub, vb, ua, va, -1});
        }
    }
    if (ed.isEmpty())
        return;
    double st = std::ceil((v0 + pitch / 2) / pitch - 1e-9) * pitch;
    int rows = int(std::floor((v1 - st) / pitch + 1e-9)) + 1;
    if (rows < 1) {
        st = (v0 + v1) / 2;
        rows = 1;
    }
    QVector<QVector<QPair<double, int>>> x(rows);
    for (auto &q : ed) {
        int a = qMax(0, int(std::ceil((q.v0 - st) / pitch))), b = qMin(rows - 1, int(std::ceil((q.v1 - st) / pitch)) - 1);
        for (int i = a; i <= b; ++i)
            x[i] << qMakePair(q.u0 + (q.u1 - q.u0) * (st + i * pitch - q.v0) / (q.v1 - q.v0), q.d);
    }
    Scan sc{ang, pitch, st};
    double os = overscan(e.o, o.p.speed, ang);
    bool wind = o.path.fillRule() == Qt::WindingFill, rev = false;
    for (int i = 0; i < rows; ++i) {
        auto &q = x[i];
        std::sort(q.begin(), q.end());
        QVector<Run> r;
        int w = 0;
        double a = 0;
        for (auto &k : q) {
            bool was = wind ? w != 0 : w & 1;
            w += wind ? k.second : 1;
            bool is = wind ? w != 0 : w & 1;
            if (!was && is)
                a = k.first;
            else if (was && !is && k.first - a > 1e-3) {
                if (!r.isEmpty() && a - r.last().b < 1e-3)
                    r.last().b = k.first;
                else
                    r.push_back({a, k.first, o.p.power});
            }
        }
        if (r.isEmpty())
            continue;
        emitRow(e, sc, st + i * pitch, r, rev, o.p.speed, os);
        if (o.p.bidir)
            rev = !rev;
    }
}
} // namespace

QImage renderImage(const Obj &o, double pitch, QTransform *g2w, double maxPx, double angDeg) {
    QTransform rot;
    rot.rotate(-angDeg);
    QTransform toScan = o.xf() * rot;
    QRectF b = toScan.mapRect(o.nat);
    double nw = b.width() / pitch, nh = b.height() / pitch;
    if (nw * nh > maxPx)
        return {};
    int W = qMax(1, int(std::lround(nw))), H = qMax(1, int(std::lround(nh)));
    double v0 = std::ceil((b.top() + pitch / 2) / pitch - 0.5) * pitch - pitch / 2; // rows on the step grid
    double u0 = b.left();
    // grid pixel (i,j) covers u0+i*pitch, rows counted from the bottom; image rows from the top
    QTransform g(pitch, 0, 0, -pitch, u0, v0 + H * pitch);
    if (g2w)
        *g2w = g * rot.inverted();
    QImage src(o.img.size(), QImage::Format_ARGB32_Premultiplied);
    src.fill(Qt::white);
    {
        QPainter p(&src);
        p.drawImage(0, 0, o.img);
    }
    // average source pixels first, so no detail is lost when shrinking
    int tw = qMax(1, int(std::lround(o.w / pitch))), th = qMax(1, int(std::lround(o.h / pitch)));
    if (tw < src.width() || th < src.height())
        src = src.scaled(qMin(tw, src.width()), qMin(th, src.height()), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    QImage out(W, H, QImage::Format_ARGB32_Premultiplied);
    out.fill(Qt::white);
    {
        QPainter p(&out);
        p.setRenderHint(QPainter::SmoothPixmapTransform, src.size() != QSize(W, H) || o.rot != angDeg);
        p.setTransform(QTransform::fromScale(o.nat.width() / src.width(), o.nat.height() / src.height()) * toScan * g.inverted());
        p.drawImage(QPointF(0, 0), src);
    }
    // where the picture is transparent or outside, nothing may be burnt - not even when inverted
    QImage mask(W, H, QImage::Format_Alpha8);
    mask.fill(0);
    {
        QPainter p(&mask);
        p.setTransform(toScan * g.inverted());
        if (o.img.hasAlphaChannel()) {
            p.setRenderHint(QPainter::SmoothPixmapTransform);
            p.drawImage(QPointF(0, 0), o.img);
        } else
            p.fillRect(o.nat, Qt::black);
    }
    QImage gray = out.convertToFormat(QImage::Format_Grayscale8);
    const Params &p = o.p;
    uchar lut[256];
    double cf = p.contrast >= 100 ? 1e4 : std::tan((p.contrast + 100) / 200.0 * M_PI / 2);
    for (int i = 0; i < 256; ++i) {
        double v = i / 255.0;
        if (p.invert)
            v = 1 - v;
        v = (v - 0.5) * cf + 0.5 + p.brightness / 100.0;
        v = std::pow(qBound(0.0, v, 1.0), 1 / p.gamma);
        lut[i] = uchar(std::lround(v * 255));
    }
    for (int y = 0; y < H; ++y) {
        uchar *l = gray.scanLine(y);
        const uchar *m = mask.constScanLine(y);
        for (int x = 0; x < W; ++x)
            l[x] = m[x] > 127 ? lut[l[x]] : 255;
    }
    if (p.img == Params::Threshold) {
        for (int y = 0; y < H; ++y) {
            uchar *l = gray.scanLine(y);
            for (int x = 0; x < W; ++x)
                l[x] = l[x] < p.threshold ? 0 : 255;
        }
    } else if (p.img == Params::Bayer) {
        static const uchar B[8][8] = {{0, 32, 8, 40, 2, 34, 10, 42},  {48, 16, 56, 24, 50, 18, 58, 26},
                                      {12, 44, 4, 36, 14, 46, 6, 38}, {60, 28, 52, 20, 62, 30, 54, 22},
                                      {3, 35, 11, 43, 1, 33, 9, 41},  {51, 19, 59, 27, 49, 17, 57, 25},
                                      {15, 47, 7, 39, 13, 45, 5, 37}, {63, 31, 55, 23, 61, 29, 53, 21}};
        for (int y = 0; y < H; ++y) {
            uchar *l = gray.scanLine(y);
            for (int x = 0; x < W; ++x)
                l[x] = l[x] < B[y & 7][x & 7] * 4 + 2 ? 0 : 255;
        }
    } else if (p.img == Params::Floyd || p.img == Params::Atkinson) {
        bool at = p.img == Params::Atkinson;
        QVector<float> e0(W + 4), e1(W + 4), e2(W + 4);
        for (int y = 0; y < H; ++y) { // serpentine, avoids worm patterns
            uchar *l = gray.scanLine(y);
            int d = y & 1 ? -1 : 1;
            for (int k = 0, x = d > 0 ? 0 : W - 1; k < W; ++k, x += d) {
                if (l[x] == 255 && e0[x + 2] > -127) {
                    l[x] = 255;
                    continue;
                } // pure white stays clean
                float v = l[x] + e0[x + 2];
                uchar q = v < 128 ? 0 : 255;
                float r = v - q;
                l[x] = q;
                if (at) {
                    r /= 8;
                    e0[x + 2 + d] += r;
                    e0[x + 2 + 2 * d] += r;
                    e1[x + 2 - d] += r;
                    e1[x + 2] += r;
                    e1[x + 2 + d] += r;
                    e2[x + 2] += r;
                } else {
                    r /= 16;
                    e0[x + 2 + d] += r * 7;
                    e1[x + 2 - d] += r * 3;
                    e1[x + 2] += r * 5;
                    e1[x + 2 + d] += r;
                }
            }
            e0.swap(e1);
            e1.swap(e2);
            e2.fill(0);
        }
    }
    return gray;
}

namespace {
bool doImage(Emitter &e, const Obj &o, QString *err) {
    double ang = o.p.angle * M_PI / 180, pitch = snapped(e.o, 1 / o.p.lpmm, ang);
    QTransform g;
    QImage im = renderImage(o, pitch, &g, 60e6, o.p.angle);
    if (im.isNull()) {
        *err = L("„%1“ ist für diese Auflösung zu groß. Bitte Linien/mm verringern.",
                 "“%1” is too large for this resolution. Please lower lines/mm.")
                   .arg(o.name);
        return false;
    }
    QTransform rot;
    rot.rotate(-o.p.angle);
    QTransform q = g * rot;
    double u0 = q.dx(), vt = q.dy();
    int W = im.width(), H = im.height();
    double pw[256];
    for (int i = 0; i < 256; ++i) {
        double d = (255 - i) / 255.0;
        pw[i] = i == 255                  ? 0
                : o.p.img == Params::Gray ? o.p.minPower + (qMax(o.p.power, o.p.minPower) - o.p.minPower) * d
                                          : o.p.power;
    }
    double os = overscan(e.o, o.p.speed, ang);
    Scan sc{ang, pitch, 0};
    bool rev = false;
    for (int j = H - 1; j >= 0; --j) {
        const uchar *l = im.constScanLine(j);
        QVector<Run> r;
        for (int x = 0; x < W;) {
            int k = x;
            while (k + 1 < W && l[k + 1] == l[x])
                ++k;
            if (pw[l[x]] > 0)
                r.push_back({u0 + x * pitch, u0 + (k + 1) * pitch, pw[l[x]]});
            x = k + 1;
        }
        if (r.isEmpty())
            continue;
        emitRow(e, sc, vt - (j + 0.5) * pitch, r, rev, o.p.speed, os);
        if (o.p.bidir)
            rev = !rev;
    }
    return true;
}
} // namespace

Toolpath generate(const Doc &d, const JobOptions &o) {
    Toolpath t;
    Emitter e(t, o);
    double vx = gs(o.grbl, 110, 1e9), vy = gs(o.grbl, 111, 1e9);
    bool fast = false;
    e.raw("G21");
    e.raw("G90");
    e.raw("G94");
    e.raw("G17");
    for (auto &q : d) {
        if (!q.on)
            continue;
        e.begin(q.p);
        if (q.kind != Obj::Program && q.p.speed > qMin(vx, vy))
            fast = true;
        if (q.kind == Obj::Path) {
            if (q.p.op != Params::Line)
                for (int i = 0; i < q.p.passes; ++i) {
                    doFill(e, q, q.p.angle);
                    if (q.p.cross)
                        doFill(e, q, q.p.angle + 90);
                }
            if (q.p.op != Params::Fill)
                doLines(e, q);
        } else if (q.kind == Obj::Image) {
            for (int i = 0; i < q.p.passes; ++i)
                if (!doImage(e, q, &t.error))
                    return t;
        } else {
            QTransform m = q.xf();
            for (int i = 0; i < q.p.passes; ++i)
                for (auto &a : q.prog) {
                    QPointF p = m.map(QPointF(a.x, a.y));
                    e.go(p.x(), p.y(), a.s < 0 ? -1 : a.s / o.maxS() * q.p.power, qMax(1.0, a.f * q.p.speed / 100));
                }
        }
    }
    if (t.moves.isEmpty()) {
        t.error = L("Es gibt nichts zu gravieren", "There is nothing to engrave");
        return t;
    }
    if (e.air)
        e.raw("M9");
    e.raw("M5S0"); // GRBL finishes all burning moves before it switches the laser off
    if (o.returnHome) {
        e.raw("G90");
        e.raw("G0X0Y0");
        t.moves.push_back({0, 0, -1.f, 0.f});
        t.moveLine << t.lines.size() - 1;
    } else
        e.raw("G0");
    t.travel = QRectF(QPointF(e.x0, e.y0), QPointF(e.x1, e.y1));
    if (e.bx1 >= e.bx0)
        t.burn = QRectF(QPointF(e.bx0, e.by0), QPointF(e.bx1, e.by1));
    if (fast)
        t.notes << L("Mindestens ein Objekt ist schneller eingestellt, als die Maschine erlaubt (%1 mm/min).",
                     "At least one object is set faster than the machine allows (%1 mm/min).")
                       .arg(qMin(vx, vy));
    // Can the serial line (115200 baud = 11520 bytes/s) deliver the shortest segments in time?
    const int N = 200;
    double tm = 0;
    int by = 0;
    QVector<double> dt(t.moves.size());
    bool slow = false;
    for (int i = 0; i < t.moves.size() && !slow; ++i) {
        const Move &m = t.moves[i];
        double l = i ? std::hypot(m.x - t.moves[i - 1].x, m.y - t.moves[i - 1].y) : 0;
        dt[i] = l / qMax(1.0, m.s < 0 ? qMin(vx, vy) : qMin(double(m.f), qMin(vx, vy))) * 60;
        tm += dt[i];
        by += t.lines[t.moveLine[i]].size() + 1;
        if (i >= N) {
            tm -= dt[i - N];
            by -= t.lines[t.moveLine[i - N]].size() + 1;
            slow = by > 10000 * tm;
        }
    }
    if (slow)
        t.notes << L(
            "Feine Stellen brauchen mehr Daten, als bei 115200 Baud ankommen. Der Laser kann dort kurz bremsen; mit weniger "
            "Tempo oder Auflösung läuft es gleichmäßig.",
            "Fine details need more data than 115200 baud can deliver. The laser may slow down briefly there; lower speed or "
            "resolution keeps it smooth.");
    t.seconds = estimateSeconds(t.moves, o.grbl);
    return t;
}

// Same look-ahead model as the GRBL planner (trapezoids, junction deviation)
double estimateSeconds(const QVector<Move> &m, const GrblSettings &g) {
    double vx = gs(g, 110, 6000) / 60, vy = gs(g, 111, 6000) / 60, ax = gs(g, 120, 500), ay = gs(g, 121, 500),
           jd = gs(g, 11, 0.01);
    int n = m.size();
    QVector<double> len(n), vm(n), ac(n), ve(n + 1, 0.0);
    double px = 0, py = 0, ux = 0, uy = 0;
    for (int i = 0; i < n; ++i) {
        double dx = m[i].x - px, dy = m[i].y - py, l = std::hypot(dx, dy);
        len[i] = l;
        double x = l > 0 ? dx / l : 0, y = l > 0 ? dy / l : 0;
        double a = 1e9, v = 1e9;
        if (std::fabs(x) > 1e-9) {
            a = qMin(a, ax / std::fabs(x));
            v = qMin(v, vx / std::fabs(x));
        }
        if (std::fabs(y) > 1e-9) {
            a = qMin(a, ay / std::fabs(y));
            v = qMin(v, vy / std::fabs(y));
        }
        if (m[i].s >= 0)
            v = qMin(v, m[i].f / 60.0);
        ac[i] = a;
        vm[i] = qMax(v, 0.01);
        double c = -(ux * x + uy * y), j;
        if (i == 0 || c > 0.999999)
            j = 0;
        else if (c < -0.999999)
            j = 1e9;
        else {
            double st = std::sqrt(0.5 * (1 - c));
            j = std::sqrt(a * jd * st / (1 - st));
        }
        ve[i] = qMin(j, qMin(vm[i], i ? vm[i - 1] : 0.0));
        px = m[i].x;
        py = m[i].y;
        ux = x;
        uy = y;
    }
    for (int i = n - 1; i >= 0; --i)
        ve[i] = qMin(ve[i], std::sqrt(ve[i + 1] * ve[i + 1] + 2 * ac[i] * len[i]));
    double t = 0;
    for (int i = 0; i < n; ++i) {
        ve[i + 1] = qMin(ve[i + 1], std::sqrt(ve[i] * ve[i] + 2 * ac[i] * len[i]));
        double a = ac[i], v0 = ve[i], v1 = ve[i + 1], vp = std::sqrt((2 * a * len[i] + v0 * v0 + v1 * v1) / 2);
        if (vp <= vm[i])
            t += (vp - v0 + vp - v1) / a;
        else {
            double s0 = (vm[i] * vm[i] - v0 * v0) / (2 * a), s1 = (vm[i] * vm[i] - v1 * v1) / (2 * a);
            t += (2 * vm[i] - v0 - v1) / a + (len[i] - s0 - s1) / vm[i];
        }
    }
    return t;
}
