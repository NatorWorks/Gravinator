// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Sascha Pape
#include "model.h"
#include <QBuffer>
#include <QFile>
#include <QSaveFile>
#include <QFont>
#include <QFontMetricsF>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

int newId() {
    static int n = 0;
    return ++n;
}

QTransform Obj::xf() const {
    double sx = nat.width() > 1e-9 ? w / nat.width() : 1, sy = nat.height() > 1e-9 ? h / nat.height() : 1;
    QTransform t;
    t.translate(cx, cy);
    t.rotate(rot);
    t.scale(fx ? -sx : sx, fy ? -sy : sy);
    if (kind == Image)
        t.scale(1, -1); // pixel rows run downwards
    QPointF c = nat.center();
    t.translate(-c.x(), -c.y());
    return t;
}
QRectF Obj::bounds() const {
    if (kind == Path && std::fabs(std::remainder(rot, 90)) > 1e-9)
        return xf().map(path).boundingRect();
    return xf().mapRect(nat);
}
void Obj::setPath(const QPainterPath &pp, bool reset) {
    path = pp;
    nat = pp.boundingRect();
    if (reset) {
        w = nat.width();
        h = nat.height();
        cx = nat.center().x();
        cy = nat.center().y();
    }
}
void Obj::moveTo(double l, double b) {
    QRectF r = bounds();
    cx += l - r.left();
    cy += b - r.top();
}

QRectF docBounds(const Doc &d) {
    QRectF r;
    bool first = true;
    for (auto &o : d) {
        if (!o.on)
            continue;
        QRectF b = o.bounds();
        if (first) {
            r = b;
            first = false;
            continue;
        }
        r = QRectF(QPointF(qMin(r.left(), b.left()), qMin(r.top(), b.top())),
                   QPointF(qMax(r.right(), b.right()), qMax(r.bottom(), b.bottom())));
    }
    return r;
}

QPainterPath textPath(const Obj &o) {
    QFont f(o.family);
    f.setPixelSize(100);
    f.setBold(o.bold);
    f.setItalic(o.italic);
    f.setHintingPreference(QFont::PreferNoHinting);
    QFontMetricsF fm(f);
    QPainterPath p;
    p.setFillRule(Qt::WindingFill);
    const auto lines = o.text.split('\n');
    double wmax = 0, y = 0;
    for (auto &l : lines)
        wmax = qMax(wmax, fm.horizontalAdvance(l));
    for (auto &l : lines) {
        double dx = (wmax - fm.horizontalAdvance(l)) * o.align / 2.0;
        p.addText(dx, y, f, l);
        y += 120;
    }
    return QTransform::fromScale(1, -1).map(p);
}
void rebuildText(Obj &o, double k) {
    double x = o.cx, y = o.cy;
    o.setPath(textPath(o));
    o.w *= k;
    o.h *= k;
    o.cx = x;
    o.cy = y;
}
QPainterPath ellipsePath(double w, double h) {
    // real points on the curve (deviation below 1/100000 of the radius) instead of a Bezier approximation
    QPainterPath p;
    const int N = 720;
    for (int i = 0; i < N; ++i) {
        double a = 2 * M_PI * i / N;
        QPointF q(w / 2 * std::cos(a), h / 2 * std::sin(a));
        if (i)
            p.lineTo(q);
        else
            p.moveTo(q);
    }
    p.closeSubpath();
    return p;
}

// ---- project files -------------------------------------------------------
static QJsonObject toJson(const Params &p) {
    return {{"op", p.op},
            {"img", p.img},
            {"power", p.power},
            {"minPower", p.minPower},
            {"speed", p.speed},
            {"lpmm", p.lpmm},
            {"angle", p.angle},
            {"passes", p.passes},
            {"cross", p.cross},
            {"bidir", p.bidir},
            {"dynamic", p.dynamic},
            {"air", p.air},
            {"invert", p.invert},
            {"brightness", p.brightness},
            {"contrast", p.contrast},
            {"threshold", p.threshold},
            {"gamma", p.gamma}};
}
static Params fromJson(const QJsonObject &j) {
    Params p, d;
    auto D = [&](const char *k, double v, double lo, double hi) { return qBound(lo, j[QLatin1String(k)].toDouble(v), hi); };
    p.op = D("op", d.op, 0, 2);
    p.img = D("img", d.img, 0, 4);
    p.power = D("power", d.power, 0, 100);
    p.minPower = D("minPower", 0, 0, 100);
    p.speed = D("speed", d.speed, 1, 100000);
    p.lpmm = D("lpmm", d.lpmm, 0.1, 100);
    p.angle = D("angle", 0, -360, 360);
    p.passes = D("passes", 1, 1, 999);
    p.cross = j["cross"].toBool();
    p.bidir = j["bidir"].toBool(true);
    p.dynamic = j["dynamic"].toBool(true);
    p.air = j["air"].toBool();
    p.invert = j["invert"].toBool();
    p.brightness = D("brightness", 0, -100, 100);
    p.contrast = D("contrast", 0, -100, 100);
    p.threshold = D("threshold", 128, 0, 255);
    p.gamma = D("gamma", 1, 0.1, 5);
    return p;
}
static QJsonObject toJson(const MillParams &p) {
    return {{"op", p.op},     {"depth", p.depth}, {"through", p.through}, {"tabs", p.tabs}, {"tool", p.tool},
            {"feed", p.feed}, {"step", p.step},   {"fine", p.fine},       {"lanes", p.lanes}};
}
static MillParams millFromJson(const QJsonObject &j) {
    MillParams p;
    p.op = qBound(0, j["op"].toInt(), int(MillParams::Isolate));
    p.depth = qBound(0.01, j["depth"].toDouble(1), 100.0);
    p.through = j["through"].toBool();
    p.tabs = j["tabs"].toBool(true);
    p.tool = j["tool"].toString();
    p.feed = qBound(0.0, j["feed"].toDouble(), 10000.0);
    p.step = qBound(0.0, j["step"].toDouble(), 20.0);
    p.fine = qBound(0, j["fine"].toInt(1), 2);
    p.lanes = qBound(1, j["lanes"].toInt(2), 20);
    return p;
}
bool saveDoc(const QString &file, const Doc &d, QString *err) {
    QJsonArray a;
    for (auto &o : d) {
        QJsonObject j{{"kind", o.kind}, {"name", o.name}, {"on", o.on}, {"cx", o.cx}, {"cy", o.cy},           {"w", o.w},
                      {"h", o.h},       {"rot", o.rot},   {"fx", o.fx}, {"fy", o.fy}, {"params", toJson(o.p)}};
        j["mill"] = toJson(o.m);
        if (o.pcb)
            j["pcb"] = o.pcb;
        if (o.kind == Obj::Image) {
            QByteArray b;
            QBuffer buf(&b);
            buf.open(QIODevice::WriteOnly);
            o.img.save(&buf, "PNG");
            j["png"] = QString::fromLatin1(b.toBase64());
        }
        if (o.isText) {
            j["text"] = o.text;
            j["family"] = o.family;
            j["bold"] = o.bold;
            j["italic"] = o.italic;
            j["align"] = o.align;
        }
        if (o.kind == Obj::Path) {
            QJsonArray e;
            e.append(o.path.fillRule());
            for (int i = 0; i < o.path.elementCount(); ++i) {
                auto q = o.path.elementAt(i);
                e.append(int(q.type));
                e.append(q.x);
                e.append(q.y);
            }
            j["path"] = e;
        }
        if (o.kind == Obj::Program) {
            QJsonArray e;
            for (auto &m : o.prog) {
                e.append(m.x);
                e.append(m.y);
                e.append(m.s);
                e.append(m.f);
            }
            j["prog"] = e;
        }
        a.append(j);
    }
    QSaveFile f(file);
    if (!f.open(QIODevice::WriteOnly)) {
        *err = f.errorString();
        return false;
    }
    f.write(QJsonDocument(QJsonObject{{"format", "gravinator"}, {"version", 1}, {"objects", a}}).toJson(QJsonDocument::Compact));
    if (!f.commit()) {
        *err = f.errorString();
        return false;
    }
    return true;
}
bool loadDoc(const QString &file, Doc *d, QString *err) {
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly)) {
        *err = f.errorString();
        return false;
    }
    auto root = QJsonDocument::fromJson(f.readAll()).object();
    if (root["format"].toString() != "gravinator" && root["format"].toString() != "open-engraver") {
        *err = L("Keine Gravinator-Datei", "Not an Gravinator file");
        return false;
    }
    Doc out;
    for (const auto &v : root["objects"].toArray()) {
        auto j = v.toObject();
        Obj o;
        o.id = newId();
        o.kind = Obj::Kind(qBound(0, j["kind"].toInt(), 2));
        o.name = j["name"].toString();
        o.on = j["on"].toBool(true);
        o.p = fromJson(j["params"].toObject());
        o.m = millFromJson(j["mill"].toObject());
        o.pcb = qBound(0, j["pcb"].toInt(), 3);
        if (o.kind == Obj::Image) {
            o.img.loadFromData(QByteArray::fromBase64(j["png"].toString().toLatin1()));
            if (o.img.isNull())
                continue;
            o.nat = QRectF(0, 0, o.img.width(), o.img.height());
        }
        if (j.contains("text")) {
            o.isText = true;
            o.text = j["text"].toString();
            o.family = j["family"].toString();
            o.bold = j["bold"].toBool();
            o.italic = j["italic"].toBool();
            o.align = j["align"].toInt();
        }
        if (o.kind == Obj::Path) {
            auto e = j["path"].toArray();
            QPainterPath p;
            p.setFillRule(e.at(0).toInt() ? Qt::WindingFill : Qt::OddEvenFill);
            auto P = [&](int i) { return QPointF(e.at(i + 1).toDouble(), e.at(i + 2).toDouble()); };
            for (int i = 1; i + 2 < e.size(); i += 3) {
                int t = e.at(i).toInt();
                if (t == QPainterPath::MoveToElement)
                    p.moveTo(P(i));
                else if (t == QPainterPath::LineToElement)
                    p.lineTo(P(i));
                else if (t == QPainterPath::CurveToElement && i + 8 < e.size()) {
                    p.cubicTo(P(i), P(i + 3), P(i + 6));
                    i += 6;
                }
            }
            o.setPath(p);
        }
        if (o.kind == Obj::Program) {
            auto e = j["prog"].toArray();
            QPainterPath b;
            for (int i = 0; i + 3 < e.size(); i += 4) {
                Move m{e.at(i).toDouble(), e.at(i + 1).toDouble(), float(e.at(i + 2).toDouble()), float(e.at(i + 3).toDouble())};
                o.prog.push_back(m);
            }
            double x0 = 1e18, y0 = 1e18, x1 = -1e18, y1 = -1e18;
            for (auto &m : o.prog) {
                x0 = qMin(x0, m.x);
                x1 = qMax(x1, m.x);
                y0 = qMin(y0, m.y);
                y1 = qMax(y1, m.y);
            }
            if (o.prog.isEmpty())
                continue;
            o.nat = QRectF(x0, y0, x1 - x0, y1 - y0);
        }
        o.cx = j["cx"].toDouble();
        o.cy = j["cy"].toDouble();
        o.w = j["w"].toDouble();
        o.h = j["h"].toDouble();
        o.rot = j["rot"].toDouble();
        o.fx = j["fx"].toBool();
        o.fy = j["fy"].toBool();
        out.push_back(o);
    }
    *d = out;
    return true;
}
