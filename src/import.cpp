// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Sascha Pape
#include "import.h"
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QImageReader>
#include <QPaintDevice>
#include <QPaintEngine>
#include <QPainter>
#include <QSvgRenderer>
#include <QXmlStreamReader>
#include <functional>

// ---------------------------------------------------------------- SVG
// Qt interprets the SVG (transforms, styles, text); this engine only collects the exact outlines.
namespace {
struct Collected {
    QPainterPath path;
    bool fill;
    QRgb col;
};
class PathEngine : public QPaintEngine {
  public:
    QVector<Collected> items;
    bool images = false;
    PathEngine() : QPaintEngine(AllFeatures) {}
    bool begin(QPaintDevice *) override { return true; }
    bool end() override { return true; }
    void updateState(const QPaintEngineState &) override {}
    Type type() const override { return User; }
    void add(const QPainterPath &p) {
        auto *q = painter();
        QPainterPath t = q->combinedTransform().map(p);
        if (t.isEmpty())
            return;
        bool f = q->brush().style() != Qt::NoBrush, s = q->pen().style() != Qt::NoPen;
        auto put = [&](bool fill, QRgb c) {
            for (auto &i : items)
                if (i.fill == fill && i.col == c && i.path.fillRule() == t.fillRule()) {
                    i.path.addPath(t);
                    return;
                }
            items.push_back({t, fill, c});
        };
        if (f)
            put(true, q->brush().color().rgb());
        if (s)
            put(false, q->pen().color().rgb());
    }
    void drawPath(const QPainterPath &p) override { add(p); }
    void drawPolygon(const QPointF *pt, int n, PolygonDrawMode m) override {
        QPainterPath p;
        p.setFillRule(m == WindingMode ? Qt::WindingFill : Qt::OddEvenFill);
        p.moveTo(pt[0]);
        for (int i = 1; i < n; ++i)
            p.lineTo(pt[i]);
        if (m != PolylineMode)
            p.closeSubpath();
        add(p);
    }
    void drawPolygon(const QPoint *pt, int n, PolygonDrawMode m) override {
        QVector<QPointF> v;
        for (int i = 0; i < n; ++i)
            v << pt[i];
        drawPolygon(v.constData(), n, m);
    }
    void drawRects(const QRectF *r, int n) override {
        for (int i = 0; i < n; ++i) {
            QPainterPath p;
            p.addRect(r[i]);
            add(p);
        }
    }
    void drawRects(const QRect *r, int n) override {
        for (int i = 0; i < n; ++i) {
            QPainterPath p;
            p.addRect(r[i]);
            add(p);
        }
    }
    void drawLines(const QLineF *l, int n) override {
        for (int i = 0; i < n; ++i) {
            QPainterPath p;
            p.moveTo(l[i].p1());
            p.lineTo(l[i].p2());
            add(p);
        }
    }
    void drawLines(const QLine *l, int n) override {
        for (int i = 0; i < n; ++i) {
            QPainterPath p;
            p.moveTo(l[i].p1());
            p.lineTo(l[i].p2());
            add(p);
        }
    }
    void drawEllipse(const QRectF &r) override { add(ellipsePath(r.width(), r.height()).translated(r.center())); }
    void drawEllipse(const QRect &r) override { drawEllipse(QRectF(r)); }
    void drawPixmap(const QRectF &, const QPixmap &, const QRectF &) override { images = true; }
    void drawImage(const QRectF &, const QImage &, const QRectF &, Qt::ImageConversionFlags) override { images = true; }
};
class PathDevice : public QPaintDevice {
  public:
    mutable PathEngine e;
    QPaintEngine *paintEngine() const override { return &e; }
    int metric(PaintDeviceMetric m) const override {
        switch (m) {
        case PdmWidth:
        case PdmHeight:
            return 100000;
        case PdmWidthMM:
        case PdmHeightMM:
            return 26458;
        case PdmNumColors:
            return 1 << 24;
        case PdmDepth:
            return 32;
        case PdmDevicePixelRatio:
            return 1;
        case PdmDevicePixelRatioScaled:
            return int(devicePixelRatioFScale());
        default:
            return 96;
        }
    }
};
double svgLen(QString s, double rel) {
    static const QVector<QPair<QString, double>> u{{"mm", 1},         {"cm", 10},       {"in", 25.4},
                                                   {"pt", 25.4 / 72}, {"pc", 25.4 / 6}, {"px", 25.4 / 96}};
    s = s.trimmed();
    double k = 25.4 / 96;
    if (s.endsWith('%'))
        return rel;
    for (auto &q : u)
        if (s.endsWith(q.first)) {
            s.chop(2);
            k = q.second;
            break;
        }
    bool ok;
    double v = s.trimmed().toDouble(&ok);
    return ok && v > 0 ? v * k : rel;
}
} // namespace

static bool importSvg(const QString &file, Doc *out, QString *err, QString *warn) {
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly)) {
        *err = f.errorString();
        return false;
    }
    QByteArray data = f.readAll();
    QSvgRenderer r;
    if (!r.load(data) || !r.isValid()) {
        *err = L("SVG-Datei ist nicht lesbar", "SVG file is not readable");
        return false;
    }
    QRectF vb = r.viewBoxF();
    double w = vb.width() * 25.4 / 96, h = vb.height() * 25.4 / 96;
    QXmlStreamReader x(data);
    while (!x.atEnd())
        if (x.readNext() == QXmlStreamReader::StartElement) {
            auto a = x.attributes();
            bool hw = a.hasAttribute("width"), hh = a.hasAttribute("height");
            double W = svgLen(a.value("width").toString(), w), H = svgLen(a.value("height").toString(), h);
            if (hw && !hh)
                H = W * h / w;
            else if (hh && !hw)
                W = H * w / h;
            // SVG default "meet": keep the proportions
            double k = qMin(W / w, H / h);
            w *= k;
            h *= k;
            break;
        }
    PathDevice dev;
    QPainter p;
    // render at 100 units per mm: curves keep full double precision and stay far away from any pixel rounding
    const double K = 100;
    p.begin(&dev);
    r.setAspectRatioMode(Qt::IgnoreAspectRatio);
    r.render(&p, QRectF(0, 0, w * K, h * K));
    p.end();
    QTransform t;
    t.translate(0, h);
    t.scale(1 / K, -1 / K);
    int n = 0;
    QString base = QFileInfo(file).completeBaseName();
    for (auto &c : dev.e.items) {
        Obj o;
        o.id = newId();
        o.kind = Obj::Path;
        o.setPath(t.map(c.path));
        if (o.nat.width() < 1e-6 && o.nat.height() < 1e-6)
            continue;
        o.name = base + (dev.e.items.size() > 1 ? QString(" %1").arg(++n) : QString());
        o.p.op = c.fill ? Params::Fill : Params::Line;
        out->push_back(o);
    }
    if (dev.e.images)
        *warn += L("Eingebettete Pixelbilder im SVG wurden übersprungen; bitte einzeln importieren.\n",
                   "Embedded bitmaps in the SVG were skipped; please import them separately.\n");
    if (out->isEmpty()) {
        *err = L("Die SVG-Datei enthält keine Formen", "The SVG file contains no shapes");
        return false;
    }
    return true;
}

// ---------------------------------------------------------------- DXF
namespace {
struct Pair {
    int c;
    QString v;
};
struct Ent {
    QString type;
    QVector<Pair> p;
    QVector<Ent> sub;
    double d(int c, double def = 0) const {
        for (auto &q : p)
            if (q.c == c)
                return q.v.trimmed().toDouble();
        return def;
    }
    QString s(int c) const {
        for (auto &q : p)
            if (q.c == c)
                return q.v;
        return {};
    }
};
void arcTo(QPainterPath &p, QPointF c, double rx, double a0, double a1, bool move) {
    int n = qMax(2, int(std::ceil(std::fabs(a1 - a0) / (2 * M_PI) * 720)));
    for (int i = 0; i <= n; ++i) {
        double a = a0 + (a1 - a0) * i / n;
        QPointF q(c.x() + rx * std::cos(a), c.y() + rx * std::sin(a));
        if (i == 0) {
            if (move)
                p.moveTo(q);
        } else
            p.lineTo(q);
    }
}
void bulge(QPainterPath &p, QPointF a, QPointF b, double k) {
    if (std::fabs(k) < 1e-9) {
        p.lineTo(b);
        return;
    }
    double th = 4 * std::atan(k), dx = b.x() - a.x(), dy = b.y() - a.y(), h = (1 - k * k) / (4 * k);
    QPointF c((a.x() + b.x()) / 2 - dy * h, (a.y() + b.y()) / 2 + dx * h);
    double r = std::hypot(a.x() - c.x(), a.y() - c.y()), a0 = std::atan2(a.y() - c.y(), a.x() - c.x());
    arcTo(p, c, r, a0, a0 + th, false);
}
void spline(QPainterPath &out, const Ent &e) {
    int deg = int(e.d(71, 3));
    QVector<double> k, w;
    QVector<QPointF> c, fit;
    double px = 0, fx = 0;
    for (auto &q : e.p) {
        double v = q.v.trimmed().toDouble();
        if (q.c == 40)
            k << v;
        else if (q.c == 41)
            w << v;
        else if (q.c == 10)
            px = v;
        else if (q.c == 20)
            c << QPointF(px, v);
        else if (q.c == 11)
            fx = v;
        else if (q.c == 21)
            fit << QPointF(fx, v);
    }
    int n = c.size();
    if (n <= deg || k.size() < n + deg + 1 || deg < 1 || deg > 15) {
        for (int i = 0; i < fit.size(); ++i) {
            if (i)
                out.lineTo(fit[i]);
            else
                out.moveTo(fit[i]);
        }
        return;
    }
    while (w.size() < n)
        w << 1;
    bool first = true;
    for (int s = deg; s < n; ++s) {
        if (k[s + 1] - k[s] < 1e-12)
            continue;
        const int N = 48;
        for (int i = first ? 0 : 1; i <= N; ++i) {
            double u = k[s] + (k[s + 1] - k[s]) * i / N;
            double X[16], Y[16], W[16];
            for (int j = 0; j <= deg; ++j) {
                int q = s - deg + j;
                X[j] = c[q].x() * w[q];
                Y[j] = c[q].y() * w[q];
                W[j] = w[q];
            }
            for (int r = 1; r <= deg; ++r)
                for (int j = deg; j >= r; --j) {
                    int q = s - deg + j;
                    double den = k[q + deg - r + 1] - k[q], a = den > 0 ? (u - k[q]) / den : 0;
                    X[j] = (1 - a) * X[j - 1] + a * X[j];
                    Y[j] = (1 - a) * Y[j - 1] + a * Y[j];
                    W[j] = (1 - a) * W[j - 1] + a * W[j];
                }
            QPointF pt(X[deg] / W[deg], Y[deg] / W[deg]);
            if (first) {
                out.moveTo(pt);
                first = false;
            } else
                out.lineTo(pt);
        }
    }
}
} // namespace
static bool importDxf(const QString &file, Doc *out, QString *err, QString *warn) {
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly)) {
        *err = f.errorString();
        return false;
    }
    QByteArray raw = f.readAll();
    if (raw.startsWith("AutoCAD Binary DXF")) {
        *err = L("Binäres DXF wird nicht unterstützt, bitte als ASCII-DXF speichern",
                 "Binary DXF is not supported, please save as ASCII DXF");
        return false;
    }
    const auto lines = raw.replace("\r\n", "\n").replace('\r', '\n').split('\n');
    QVector<Pair> ps;
    for (int i = 0; i + 1 < lines.size(); i += 2) {
        bool ok;
        int c = lines[i].trimmed().toInt(&ok);
        if (!ok)
            break;
        ps.push_back({c, QString::fromUtf8(lines[i + 1]).trimmed()});
    }
    double unit = 1;
    QString sec;
    QHash<QString, QVector<Ent>> blocks;
    QHash<QString, QPointF> bases;
    QVector<Ent> ents, *dst = nullptr;
    auto store = [&](const Ent &e) {
        if (!dst)
            return;
        if ((e.type == "VERTEX" || e.type == "SEQEND") && !dst->isEmpty() && dst->last().type == "POLYLINE") {
            if (e.type == "VERTEX")
                dst->last().sub.push_back(e);
        } else
            dst->push_back(e);
    };
    for (int i = 0; i < ps.size();) {
        if (ps[i].c == 9 && ps[i].v == "$INSUNITS" && i + 1 < ps.size()) {
            static const QMap<int, double> U{{1, 25.4},    {2, 304.8},  {4, 1},      {5, 10},  {6, 1000},
                                             {8, 25.4e-6}, {9, 0.0254}, {13, 0.001}, {14, 100}};
            unit = U.value(ps[i + 1].v.toInt(), 1);
        }
        if (ps[i].c != 0) {
            ++i;
            continue;
        }
        Ent e;
        e.type = ps[i].v.toUpper();
        ++i;
        while (i < ps.size() && ps[i].c != 0) {
            if (ps[i].c == 9)
                break;
            e.p.push_back(ps[i++]);
        }
        if (e.type == "SECTION") {
            sec = e.s(2).toUpper();
            dst = sec == "ENTITIES" ? &ents : nullptr;
        } else if (e.type == "ENDSEC") {
            sec.clear();
            dst = nullptr;
        } else if (sec == "BLOCKS" && e.type == "BLOCK") {
            QString n = e.s(2);
            bases[n] = {e.d(10), e.d(20)};
            dst = &blocks[n];
        } else if (sec == "BLOCKS" && e.type == "ENDBLK")
            dst = nullptr;
        else
            store(e);
    }
    QMap<QString, QPainterPath> layers;
    QStringList order;
    QMap<QString, int> skipped;
    std::function<void(const QVector<Ent> &, QTransform, QString, int)> walk = [&](const QVector<Ent> &es, QTransform t,
                                                                                   QString parent, int depth) {
        for (auto &e : es) {
            QPainterPath p;
            const QString &T = e.type;
            const double R = M_PI / 180;
            if (T == "LINE") {
                p.moveTo(e.d(10), e.d(20));
                p.lineTo(e.d(11), e.d(21));
            } else if (T == "CIRCLE") {
                double r = e.d(40);
                p = ellipsePath(2 * r, 2 * r).translated(e.d(10), e.d(20));
            } else if (T == "ARC") {
                double a = e.d(50) * R, b = e.d(51) * R;
                if (b <= a)
                    b += 2 * M_PI;
                arcTo(p, {e.d(10), e.d(20)}, e.d(40), a, b, true);
            } else if (T == "ELLIPSE") {
                double mx = e.d(11), my = e.d(21), q = e.d(40, 1), a = e.d(41, 0), b = e.d(42, 2 * M_PI);
                if (b <= a)
                    b += 2 * M_PI;
                double L0 = std::hypot(mx, my);
                QPainterPath u;
                arcTo(u, {0, 0}, 1, a, b, true);
                QTransform s(mx, my, -my * q, mx * q, e.d(10), e.d(20));
                if (L0 > 0)
                    p = s.map(u);
            } else if (T == "LWPOLYLINE" || T == "POLYLINE") {
                QVector<QPointF> v;
                QVector<double> b;
                int fl = int(e.d(70));
                if (T == "POLYLINE") {
                    if (fl & (16 | 64)) {
                        ++skipped[T + "-3D"];
                        continue;
                    }
                    for (auto &s : e.sub) {
                        if (int(s.d(70)) & 16)
                            continue;
                        v << QPointF(s.d(10), s.d(20));
                        b << s.d(42);
                    }
                } else
                    for (auto &q : e.p) {
                        double d = q.v.toDouble();
                        if (q.c == 10) {
                            v << QPointF(d, 0);
                            b << 0;
                        } else if (v.isEmpty())
                            continue;
                        else if (q.c == 20)
                            v.last().setY(d);
                        else if (q.c == 42)
                            b.last() = d;
                    }
                if (v.size() < 2)
                    continue;
                p.moveTo(v[0]);
                for (int i = 1; i < v.size(); ++i)
                    bulge(p, v[i - 1], v[i], b[i - 1]);
                if (fl & 1) {
                    if (std::fabs(b.last()) > 1e-9)
                        bulge(p, v.last(), v[0], b.last());
                    p.closeSubpath();
                }
            } else if (T == "SPLINE") {
                spline(p, e);
                if (int(e.d(70)) & 1)
                    p.closeSubpath();
            } else if (T == "TEXT" || T == "MTEXT") {
                Obj o;
                o.family = UI_SANS;
                o.text = e.s(1);
                o.text.replace("\\P", "\n");
                double k = e.d(40, 2.5) / 72;
                QTransform q;
                q.translate(e.d(10), e.d(20));
                q.rotate(e.d(50));
                q.scale(k, k);
                if (T == "MTEXT" && int(e.d(71, 1)) <= 3)
                    q.translate(0, -72);
                p = q.map(textPath(o));
            } else if (T == "INSERT") {
                if (depth > 8)
                    continue;
                QString n = e.s(2);
                QPointF b = bases.value(n);
                QTransform q = t;
                q.translate(e.d(10), e.d(20));
                q.rotate(e.d(50));
                q.scale(e.d(41, 1), e.d(42, 1));
                q.translate(-b.x(), -b.y());
                walk(blocks.value(n), q, e.s(8), depth + 1);
                continue;
            } else {
                if (T != "SEQEND" && T != "VIEWPORT" && T != "ATTRIB" && T != "POINT")
                    ++skipped[T];
                continue;
            }
            if (e.d(230, 1) < 0 && T != "LINE" && T != "ELLIPSE" && T != "SPLINE")
                p = QTransform::fromScale(-1, 1).map(p);
            QString lay = e.s(8);
            if (lay == "0" && !parent.isEmpty())
                lay = parent;
            if (!layers.contains(lay))
                order << lay;
            layers[lay].addPath(t.map(p));
        }
    };
    walk(ents, QTransform::fromScale(unit, unit), {}, 0);
    for (auto &n : order) {
        Obj o;
        o.id = newId();
        o.kind = Obj::Path;
        o.setPath(layers[n]);
        o.name = QFileInfo(file).completeBaseName() + (order.size() > 1 ? " · " + n : QString());
        if (o.nat.width() > 1e-9 || o.nat.height() > 1e-9)
            out->push_back(o);
    }
    if (!skipped.isEmpty()) {
        QStringList l;
        for (auto i = skipped.begin(); i != skipped.end(); ++i)
            l << QString("%1× %2").arg(i.value()).arg(i.key());
        *warn += L("Nicht unterstützte DXF-Elemente übersprungen: ", "Unsupported DXF elements skipped: ") + l.join(", ") + "\n";
    }
    if (out->isEmpty()) {
        *err = L("Die DXF-Datei enthält keine unterstützten Formen", "The DXF file contains no supported shapes");
        return false;
    }
    return true;
}

// ---------------------------------------------------------------- G-code
bool parseGcode(const QByteArray &data, QVector<Move> *out, QString *warn) {
    double x = 0, y = 0, f = 1000, s = 0, k = 1;
    bool abs = true, on = false, ijAbs = false, bad = false;
    int g = 0;
    for (QByteArray l : data.split('\n')) {
        int c = l.indexOf(';');
        if (c >= 0)
            l.truncate(c);
        while ((c = l.indexOf('(')) >= 0) {
            int e = l.indexOf(')', c);
            l.remove(c, e < 0 ? l.size() : e - c + 1);
        }
        l = l.toUpper();
        if (l.contains('$') || l.contains('%'))
            continue;
        double X = NAN, Y = NAN, I = 0, J = 0, R = NAN;
        bool IJ = false;
        bool g53 = false, setpos = false;
        for (int i = 0; i < l.size();) {
            char w = l[i++];
            if (w < 'A' || w > 'Z')
                continue;
            int b = i;
            while (i < l.size() && (isdigit((unsigned char)l[i]) || l[i] == '.' || l[i] == '-' || l[i] == '+' || l[i] == ' '))
                ++i;
            double v = QByteArray(l.mid(b, i - b)).replace(" ", "").toDouble();
            switch (w) {
            case 'G': {
                int n = int(std::lround(v * 10));
                if (n <= 30)
                    g = n / 10;
                else if (n == 200)
                    k = 25.4;
                else if (n == 210)
                    k = 1;
                else if (n == 900)
                    abs = true;
                else if (n == 910)
                    abs = false;
                else if (n == 901)
                    ijAbs = true;
                else if (n == 911)
                    ijAbs = false;
                else if (n == 530)
                    g53 = true;
                else if (n == 920 || n == 100)
                    setpos = true;
                else if (n == 280 || n == 300 || n == 40 || n == 180 || n == 190) {
                    if (n == 180 || n == 190)
                        bad = true;
                    else
                        setpos = true;
                }
                break;
            }
            case 'M': {
                int n = int(v);
                if (n == 3 || n == 4)
                    on = true;
                else if (n == 5 || n == 2 || n == 30)
                    on = false;
                break;
            }
            case 'X':
                X = v * k;
                break;
            case 'Y':
                Y = v * k;
                break;
            case 'I':
                I = v * k;
                IJ = true;
                break;
            case 'J':
                J = v * k;
                IJ = true;
                break;
            case 'R':
                R = v * k;
                break;
            case 'F':
                f = v * k;
                break;
            case 'S':
                s = v;
                break;
            }
        }
        if (g53)
            continue;
        if (setpos) {
            if (!std::isnan(X) || !std::isnan(Y))
                bad = true;
            continue;
        }
        if (std::isnan(X) && std::isnan(Y) && !(g >= 2 && IJ))
            continue;
        double nx = std::isnan(X) ? x : abs ? X : x + X, ny = std::isnan(Y) ? y : abs ? Y : y + Y;
        float sv = g == 0 ? -1.f : on ? float(s) : 0.f;
        if (g >= 2) {
            double cx, cy;
            bool cw = g == 2;
            if (!std::isnan(R)) {
                double dx = nx - x, dy = ny - y, d = std::hypot(dx, dy);
                if (d < 1e-9)
                    continue;
                double h = std::sqrt(qMax(0.0, R * R - d * d / 4));
                if (cw == (R > 0))
                    h = -h;
                cx = (x + nx) / 2 - dy / d * h;
                cy = (y + ny) / 2 + dx / d * h;
            } else if (ijAbs) {
                cx = I;
                cy = J;
            } else {
                cx = x + I;
                cy = y + J;
            }
            double r = std::hypot(x - cx, y - cy), a0 = std::atan2(y - cy, x - cx), a1 = std::atan2(ny - cy, nx - cx);
            if (cw) {
                if (a1 >= a0 - 1e-9)
                    a1 -= 2 * M_PI;
            } else if (a1 <= a0 + 1e-9)
                a1 += 2 * M_PI;
            int n = qBound(2, int(std::ceil(std::fabs(a1 - a0) / (2 * std::acos(qMax(0.0, 1 - 0.002 / qMax(r, 0.004)))))), 20000);
            for (int i = 1; i < n; ++i) {
                double a = a0 + (a1 - a0) * i / n;
                out->push_back({cx + r * std::cos(a), cy + r * std::sin(a), sv, float(f)});
            }
        }
        out->push_back({nx, ny, sv, float(f)});
        x = nx;
        y = ny;
    }
    if (bad)
        *warn += L(
            "Die Datei verschiebt ihren Nullpunkt oder nutzt andere Ebenen. Bitte über „G-Code unverändert senden“ ausführen.\n",
            "The file shifts its origin or uses other planes. Please run it with “Send G-code unchanged”.\n");
    return !out->isEmpty();
}

// ---------------------------------------------------------------- tracing
QVector<QPointF> simplify(const QVector<QPointF> &p, double tol) {
    if (p.size() < 3)
        return p;
    QVector<char> keep(p.size(), 0);
    keep[0] = keep[p.size() - 1] = 1;
    QVector<QPair<int, int>> st{{0, int(p.size()) - 1}};
    while (!st.isEmpty()) {
        auto [a, b] = st.takeLast();
        QPointF d = p[b] - p[a];
        double len2 = d.x() * d.x() + d.y() * d.y(), best = -1;
        int bi = -1;
        for (int i = a + 1; i < b; ++i) {
            QPointF q = p[i] - p[a];
            double t = len2 > 0 ? qBound(0.0, (q.x() * d.x() + q.y() * d.y()) / len2, 1.0) : 0;
            QPointF e = q - t * d;
            double m = e.x() * e.x() + e.y() * e.y();
            if (m > best) {
                best = m;
                bi = i;
            }
        }
        if (bi > 0 && best > tol * tol) {
            keep[bi] = 1;
            st << qMakePair(a, bi) << qMakePair(bi, b);
        }
    }
    QVector<QPointF> o;
    for (int i = 0; i < p.size(); ++i)
        if (keep[i])
            o << p[i];
    return o;
}
// Marching squares with sub-pixel interpolation. Result in pixel coordinates (y down).
QPainterPath traceImage(const QImage &src, int thr, bool inv, double tol) {
    QImage w(src.size(), QImage::Format_ARGB32_Premultiplied);
    w.fill(Qt::white);
    {
        QPainter p(&w);
        p.drawImage(0, 0, src);
    }
    QImage g = w.convertToFormat(QImage::Format_Grayscale8);
    int W = g.width(), H = g.height();
    auto V = [&](int x, int y) -> double {
        double v = x < 0 || y < 0 || x >= W || y >= H ? 255 : g.constScanLine(y)[x];
        if (inv && !(x < 0 || y < 0 || x >= W || y >= H))
            v = 255 - v;
        return v - thr + 0.5;
    };
    // each crossing sits on a unique grid edge: key = 2*(cell index) + (0 horizontal | 1 vertical)
    const qint64 S = W + 3;
    auto key = [&](int x, int y, int v) { return ((y + 1) * S + (x + 1)) * 2 + v; };
    QHash<qint64, qint64> next;
    QHash<qint64, QPointF> pos;
    auto he = [&](int x, int y) {
        double a = V(x, y), b = V(x + 1, y);
        qint64 k = key(x, y, 0);
        pos[k] = {x + a / (a - b) + 0.5, y + 0.5};
        return k;
    };
    auto ve = [&](int x, int y) {
        double a = V(x, y), b = V(x, y + 1);
        qint64 k = key(x, y, 1);
        pos[k] = {x + 0.5, y + a / (a - b) + 0.5};
        return k;
    };
    for (int y = -1; y < H; ++y)
        for (int x = -1; x < W; ++x) {
            double a = V(x, y), b = V(x + 1, y), c = V(x + 1, y + 1), d = V(x, y + 1);
            int m = (a < 0) | (b < 0) << 1 | (c < 0) << 2 | (d < 0) << 3;
            if (m == 0 || m == 15)
                continue;
            enum { T, R, B, Lf };
            auto E = [&](int e) { return e == T ? he(x, y) : e == B ? he(x, y + 1) : e == Lf ? ve(x, y) : ve(x + 1, y); };
            auto seg = [&](int p, int q) { next[E(p)] = E(q); };
            bool mid = a + b + c + d < 0;
            switch (m) {
            case 1:
                seg(T, Lf);
                break;
            case 2:
                seg(R, T);
                break;
            case 3:
                seg(R, Lf);
                break;
            case 4:
                seg(B, R);
                break;
            case 6:
                seg(B, T);
                break;
            case 7:
                seg(B, Lf);
                break;
            case 8:
                seg(Lf, B);
                break;
            case 9:
                seg(T, B);
                break;
            case 11:
                seg(R, B);
                break;
            case 12:
                seg(Lf, R);
                break;
            case 13:
                seg(T, R);
                break;
            case 14:
                seg(Lf, T);
                break;
            case 5:
                if (mid) {
                    seg(T, R);
                    seg(B, Lf);
                } else {
                    seg(T, Lf);
                    seg(B, R);
                }
                break;
            case 10:
                if (mid) {
                    seg(R, B);
                    seg(Lf, T);
                } else {
                    seg(R, T);
                    seg(Lf, B);
                }
                break;
            }
        }
    QPainterPath out;
    out.setFillRule(Qt::OddEvenFill);
    while (!next.isEmpty()) {
        qint64 s = next.begin().key(), k = s;
        QVector<QPointF> pl;
        do {
            pl << pos[k];
            auto it = next.find(k);
            if (it == next.end())
                break;
            qint64 n = it.value();
            next.erase(it);
            k = n;
        } while (k != s);
        if (pl.size() < 6)
            continue; // single specks
        // split at the farthest point so that the closed curve simplifies evenly
        int far = 0;
        double bd = -1;
        for (int i = 0; i < pl.size(); ++i) {
            QPointF q = pl[i] - pl[0];
            double d = q.x() * q.x() + q.y() * q.y();
            if (d > bd) {
                bd = d;
                far = i;
            }
        }
        auto A = simplify(pl.mid(0, far + 1), tol);
        QVector<QPointF> rest = pl.mid(far);
        rest << pl[0];
        auto B = simplify(rest, tol);
        out.moveTo(A[0]);
        for (int i = 1; i < A.size(); ++i)
            out.lineTo(A[i]);
        for (int i = 1; i + 1 < B.size(); ++i)
            out.lineTo(B[i]);
        out.closeSubpath();
    }
    return out;
}

bool importFile(const QString &file, double smax, Doc *out, QString *err, QString *warn) {
    QString ext = QFileInfo(file).suffix().toLower();
    if (ext == "svg" || ext == "svgz")
        return importSvg(file, out, err, warn);
    if (ext == "dxf")
        return importDxf(file, out, err, warn);
    if (QStringList{"nc", "gcode", "gc", "ngc", "tap", "cnc", "txt"}.contains(ext)) {
        QFile f(file);
        if (!f.open(QIODevice::ReadOnly)) {
            *err = f.errorString();
            return false;
        }
        Obj o;
        o.id = newId();
        o.kind = Obj::Program;
        o.name = QFileInfo(file).completeBaseName();
        if (!parseGcode(f.readAll(), &o.prog, warn)) {
            *err = L("Keine Bewegungen in der Datei gefunden", "No moves found in the file");
            return false;
        }
        double x0 = 1e18, y0 = 1e18, x1 = -1e18, y1 = -1e18, px = 0, py = 0;
        float top = 0;
        for (auto &m : o.prog)
            top = qMax(top, m.s);
        // bounds of the burnt part only
        for (auto &m : o.prog) {
            if (m.s > 0) {
                x0 = qMin(x0, qMin(px, m.x));
                x1 = qMax(x1, qMax(px, m.x));
                y0 = qMin(y0, qMin(py, m.y));
                y1 = qMax(y1, qMax(py, m.y));
            }
            px = m.x;
            py = m.y;
        }
        if (x1 < x0) {
            *err = L("Die Datei schaltet den Laser nirgends ein", "The file never switches the laser on");
            return false;
        }
        if (top > smax * 1.001)
            *warn +=
                L("Die Datei nutzt S-Werte bis %1, deine Maschine erlaubt höchstens %2 ($30). Höhere Werte laufen mit voller "
                  "Leistung.\n",
                  "The file uses S values up to %1, your machine allows %2 at most ($30). Higher values run at full power.\n")
                    .arg(top)
                    .arg(smax);
        o.nat = QRectF(x0, y0, x1 - x0, y1 - y0);
        o.w = x1 - x0;
        o.h = y1 - y0;
        o.cx = o.nat.center().x();
        o.cy = o.nat.center().y();
        o.p.power = 100;
        o.p.speed = 100;
        out->push_back(o);
        return true;
    }
    QImageReader r(file);
    r.setAutoTransform(true);
    QImageReader::setAllocationLimit(1024);
    QImage im = r.read();
    if (im.isNull()) {
        *err = r.errorString();
        return false;
    }
    Obj o;
    o.id = newId();
    o.kind = Obj::Image;
    o.name = QFileInfo(file).completeBaseName();
    double dpm = im.dotsPerMeterX(),
           ppmm = dpm > 2500 && dpm < 200000 && std::fabs(dpm - 2835) > 5 && std::fabs(dpm - 3780) > 5 ? dpm / 1000 : 10;
    o.img = im.convertToFormat(QImage::Format_ARGB32);
    o.nat = QRectF(0, 0, im.width(), im.height());
    o.w = im.width() / ppmm;
    o.h = im.height() / ppmm;
    double m = qMax(o.w, o.h);
    if (m > 150) {
        o.w *= 100 / m;
        o.h *= 100 / m;
    }
    o.cx = o.w / 2;
    o.cy = o.h / 2;
    o.p.op = Params::Fill;
    out->push_back(o);
    return true;
}
