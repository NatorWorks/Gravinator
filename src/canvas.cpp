// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Sascha Pape
#include "canvas.h"
#include "mill.h"
#include <QApplication>
#include <QLocale>
#include <QDragEnterEvent>
#include <QFileInfo>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPathStroker>

static const QColor cPaper("#F3EFE6"), cDesk("#1B1E22"), cGrid("#DDD6C7"), cGrid2("#C8BFAB"), cInk("#3A2A1E"), cSel("#2F6FED"),
    cBeam("#FF3B2F");

Canvas::Canvas(QWidget *p) : QWidget(p) {
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setAcceptDrops(true);
    setMinimumSize(320, 240);
}
void Canvas::fitSelection(QRectF r) {
    if (r.width() < 1)
        r.adjust(-5, 0, 5, 0);
    if (r.height() < 1)
        r.adjust(0, -5, 0, 5);
    k = qMin((width() - 90) / r.width(), (height() - 80) / r.height());
    k = qBound(0.05, k, 400.0);
    org = QPointF(width() / 2.0 + 14 - r.center().x() * k, height() / 2.0 - 8 + r.center().y() * k);
    update();
}
void Canvas::fit() {
    QSizeF s = stock.isEmpty() ? bed : bed.expandedTo(stock); // the whole machine, like with the laser
    fitSelection(QRectF(0, 0, s.width(), s.height()));
}
void Canvas::resizeEvent(QResizeEvent *) {
    if (!userView)
        fit();
}
QRectF Canvas::selBox() const {
    Doc d;
    for (auto &o : *doc)
        if (sel.contains(o.id)) {
            d << o;
            d.last().on = true;
        }
    return docBounds(d);
}
QPointF Canvas::handlePos(int i, QRectF r) const {
    QPointF a = toPx(r.topLeft()), b = toPx(r.bottomRight());
    QRectF q(QPointF(a.x(), b.y()), QPointF(b.x(), a.y()));
    q.adjust(-5, -5, 5, 5);
    switch (i) {
    case 0:
        return q.topLeft();
    case 1:
        return {q.center().x(), q.top()};
    case 2:
        return q.topRight();
    case 3:
        return {q.right(), q.center().y()};
    case 4:
        return q.bottomRight();
    case 5:
        return {q.center().x(), q.bottom()};
    case 6:
        return q.bottomLeft();
    case 7:
        return {q.left(), q.center().y()};
    default:
        return {q.center().x(), q.top() - 24};
    }
}
int Canvas::handleAt(QPointF px) const {
    if (sel.isEmpty() || preview)
        return -1;
    QRectF r = selBox();
    for (int i = 8; i >= 0; --i) {
        QPointF d = handlePos(i, r) - px;
        if (std::hypot(d.x(), d.y()) < 9)
            return i;
    }
    return -1;
}
int Canvas::hit(QPointF mm) const {
    double t = 5 / k;
    for (int i = doc->size() - 1; i >= 0; --i) {
        auto &o = (*doc)[i];
        QRectF b = o.bounds().adjusted(-t, -t, t, t);
        if (!b.contains(mm))
            continue;
        if (o.kind != Obj::Path || sel.contains(o.id))
            return o.id;
        QPainterPath q = o.xf().map(o.path);
        if (q.contains(mm))
            return o.id;
        QPainterPathStroker s;
        s.setWidth(2 * t);
        if (q.elementCount() < 20000 ? s.createStroke(q).contains(mm) : true)
            return o.id;
    }
    return 0;
}

QPixmap Canvas::imgPix(const Obj &o) {
    auto it = cache.find(o.id);
    Params key = o.p;
    key.power = key.minPower = key.speed = 0;
    key.passes = 1;
    if (it != cache.end() && it->p == key &&
        (mode == Scale || mode == Rotate || (it->w == o.w && it->h == o.h && it->rot == o.rot)) && it->fx == o.fx &&
        it->fy == o.fy && it->key == o.img.cacheKey())
        return it->pm;
    double pitch = 1 / o.p.lpmm, px = o.w * o.h / pitch / pitch;
    if (px > 2.5e6)
        pitch *= std::sqrt(px / 2.5e6);
    CI c{key, o.w, o.h, o.rot, o.fx, o.fy, o.img.cacheKey(), {}, {}};
    QImage g = renderImage(o, pitch, &c.g, 2e7, o.p.angle);
    QImage a(g.size(), QImage::Format_ARGB32_Premultiplied);
    for (int y = 0; y < g.height(); ++y) {
        auto s = g.constScanLine(y);
        auto d = reinterpret_cast<QRgb *>(a.scanLine(y));
        for (int x = 0; x < g.width(); ++x)
            d[x] = qPremultiply(qRgba(cInk.red(), cInk.green(), cInk.blue(), 255 - s[x]));
    }
    c.pm = QPixmap::fromImage(a); // remember grid -> natural so the preview follows while dragging
    c.g = c.g * o.xf().inverted();
    cache[o.id] = c;
    return c.pm;
}
void Canvas::drawObj(QPainter &p, const Obj &o) {
    QTransform v(k, 0, 0, -k, org.x(), org.y());
    p.save();
    p.setOpacity(o.on ? 1 : 0.25);
    if (o.kind == Obj::Image && !stock.isEmpty()) { // router: brightness is height
        auto &c = pics[o.id];
        if (c.key != o.img.cacheKey() || c.inv != o.p.invert || c.pm.isNull()) {
            QImage a = o.img;
            if (qMax(a.width(), a.height()) > 1400)
                a = a.scaled(1400, 1400, Qt::KeepAspectRatio, Qt::SmoothTransformation);
            a = a.convertToFormat(QImage::Format_ARGB32);
            for (int y = 0; y < a.height(); ++y) {
                auto d = reinterpret_cast<QRgb *>(a.scanLine(y));
                for (int x = 0; x < a.width(); ++x) {
                    int v = o.p.invert ? 255 - qGray(d[x]) : qGray(d[x]);
                    d[x] = qRgba(v, v, v, qAlpha(d[x]));
                }
            }
            c = {o.img.cacheKey(), o.p.invert, QPixmap::fromImage(a)};
        }
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        p.setTransform(o.xf() * v);
        p.drawPixmap(o.nat, c.pm, QRectF(c.pm.rect()));
    } else if (o.kind == Obj::Path && !stock.isEmpty()) {
        QPainterPath q = (o.xf() * v).map(o.path);
        using M = MillParams;
        const int op = millOpOf(o);
        QPen pen(QColor("#2459C8"), 2);
        if (op == M::Hole)
            pen.setStyle(Qt::DashLine);
        if (op == M::Engrave)
            pen = QPen(QColor("#6B3F1D"), 1.6);
        if (op == M::Letter || op == M::Pocket || op == M::Drill || op == M::Isolate) {
            pen = QPen(QColor("#6B3F1D"), 1);
            p.setBrush(op == M::Isolate ? QColor(200, 116, 52, 220) : op == M::Drill ? QColor(30, 34, 40, 220) : QColor(107, 63, 29, op == M::Pocket ? 110 : 190));
        }
        p.setPen(pen);
        p.drawPath(q);
    } else if (o.kind == Obj::Image) {
        QPixmap pm = imgPix(o);
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        p.setTransform(cache[o.id].g * o.xf() * v);
        p.drawPixmap(0, 0, pm);
    } else if (o.kind == Obj::Path) {
        QPainterPath q = (o.xf() * v).map(o.path);
        QColor f = cInk;
        f.setAlphaF(0.75);
        if (o.p.op != Params::Line)
            p.fillPath(q, f);
        if (o.p.op != Params::Fill) {
            p.setPen(QPen(cInk, 1.4));
            p.setBrush(Qt::NoBrush);
            p.drawPath(q);
        }
    } else {
        QTransform t = o.xf() * v;
        QPainterPath q;
        QPointF a;
        bool up = true;
        for (auto &m : o.prog) {
            QPointF b = t.map(QPointF(m.x, m.y));
            if (m.s > 0) {
                if (up)
                    q.moveTo(a);
                q.lineTo(b);
                up = false;
            } else
                up = true;
            a = b;
        }
        p.setPen(QPen(cInk, 1));
        p.drawPath(q);
    }
    p.restore();
}

void Canvas::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.fillRect(rect(), cDesk);
    if (!doc)
        return;
    QRectF b(toPx({0, bed.height()}), toPx({bed.width(), 0}));
    const bool router = !stock.isEmpty();
    p.fillRect(b, cPaper);
    const QRectF wood = router ? QRectF(toPx({0, stock.height()}), toPx({stock.width(), 0})) : QRectF();
    if (router)
        p.fillRect(wood, QColor("#E2C79C"));
    const QSizeF grid = bed;
    double step = 1000;
    for (double c : {1., 2., 5., 10., 20., 50., 100., 200., 500.})
        if (c * k >= 9) {
            step = c;
            break;
        }
    for (double c : {0.5, 0.2, 0.1})
        if (c * k >= 14)
            step = c;
    p.setRenderHint(QPainter::Antialiasing, false);
    p.setClipRect(b);
    for (int i = 0; i * step <= grid.width(); ++i) {
        p.setPen(i % 5 ? cGrid : cGrid2);
        double x = toPx({i * step, 0}).x();
        p.drawLine(QPointF(x, b.top()), QPointF(x, b.bottom()));
    }
    for (int i = 0; i * step <= grid.height(); ++i) {
        p.setPen(i % 5 ? cGrid : cGrid2);
        double y = toPx({0, i * step}).y();
        p.drawLine(QPointF(b.left(), y), QPointF(b.right(), y));
    }
    p.setClipping(false);
    if (router && stock != bed) { // edge of the workpiece on the work area
        p.setPen(QPen(QColor("#A9793F"), 1.5));
        p.setBrush(Qt::NoBrush);
        p.drawRect(wood);
        QFont wf = font();
        wf.setPointSizeF(9);
        p.setFont(wf);
        p.setPen(QColor("#8A5F2C"));
        p.drawText(wood.adjusted(6, 4, -4, 0), Qt::AlignLeft | Qt::AlignTop,
                   L("Werkstück %1 × %2 mm", "Workpiece %1 × %2 mm").arg(QLocale().toString(stock.width(), 'g', 5), QLocale().toString(stock.height(), 'g', 5)));
    }
    p.setRenderHint(QPainter::Antialiasing);
    if (!result.isNull()) {
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        p.drawPixmap(QRectF(toPx(resultArea.bottomLeft()), toPx(resultArea.topRight())), result, QRectF(result.rect()));
    }
    if (preview && router && !showWays) {
    } else if (preview) {
        if (pcache.isNull() || pcOrg != org || pcK != k || pcUp != previewUpTo || pcache.size() != size() * devicePixelRatioF()) {
            pcache = QPixmap(size() * devicePixelRatioF());
            pcache.setDevicePixelRatio(devicePixelRatioF());
            pcache.fill(Qt::transparent);
            pcOrg = org;
            pcK = k;
            pcUp = previewUpTo;
            QPainter q(&pcache);
            q.setRenderHint(QPainter::Antialiasing, preview->moves.size() < 200000);
            QPointF a = toPx(QPointF(0, 0) - previewShift);
            int n = previewUpTo < 0 ? preview->moves.size() : previewUpTo;
            QVector<QLineF> rap;
            QHash<int, QVector<QLineF>> cut;
            QHash<int, QVector<QLineF>> lead;
            for (int i = 0; i < n; ++i) {
                auto &m = preview->moves[i];
                QPointF c = toPx(QPointF(m.x, m.y) - previewShift);
                if (m.s < 0)
                    rap << QLineF(a, c);
                else if (m.s == 0)
                    lead[0] << QLineF(a, c);
                else
                    cut[int(m.s / 5)] << QLineF(a, c);
                a = c;
            }
            q.setPen(QPen(QColor("#A9BDF0"), 1));
            q.drawLines(rap);
            q.setPen(QPen(QColor("#D3E2D2"), 1));
            q.drawLines(lead[0]);
            for (auto i = cut.begin(); i != cut.end(); ++i) {
                double s = qMin(1.0, i.key() / 20.0);
                q.setPen(QPen(QColor(int(200 - 170 * s), int(120 - 95 * s), int(70 - 50 * s)), 1.3));
                q.drawLines(i.value());
            }
            if (n > 0 && previewUpTo >= 0) {
                q.setPen(Qt::NoPen);
                q.setBrush(cBeam);
                q.drawEllipse(a, 4, 4);
            }
        }
        p.drawPixmap(0, 0, pcache);
    } else {
        for (auto &o : *doc)
            drawObj(p, o);
        if (!sel.isEmpty()) {
            QRectF r = selBox();
            QPointF a = toPx(r.topLeft()), c = toPx(r.bottomRight());
            p.setPen(QPen(cSel, 1, Qt::DashLine));
            p.setBrush(Qt::NoBrush);
            p.drawRect(QRectF(QPointF(a.x(), c.y()), QPointF(c.x(), a.y())).adjusted(-5, -5, 5, 5));
            p.setPen(QPen(cSel, 1.5));
            p.setBrush(Qt::white);
            p.drawLine(handlePos(1, r), handlePos(8, r));
            for (int i = 0; i < 8; ++i) {
                QPointF h = handlePos(i, r);
                p.drawRect(QRectF(h.x() - 4, h.y() - 4, 8, 8));
            }
            p.drawEllipse(handlePos(8, r), 5, 5);
            p.setPen(cSel);
            QFont f = font();
            f.setPointSizeF(9);
            p.setFont(f);
            p.drawText(QRectF(a.x() - 60, a.y() + 10, c.x() - a.x() + 120, 18), Qt::AlignCenter,
                       QString("%1 × %2 mm").arg(QLocale().toString(r.width(), 'f', 2), QLocale().toString(r.height(), 'f', 2)));
        }
    }
    if (mode == Rubber) {
        p.setPen(QPen(cSel, 1));
        p.setBrush(QColor(47, 111, 237, 30));
        p.drawRect(QRectF(toPx(start), toPx(rubber)).normalized());
    }
    // rulers along the edges
    p.fillRect(0, 0, width(), 20, cDesk);
    p.fillRect(0, 0, 38, height(), cDesk);
    p.setPen(QColor("#9AA3AD"));
    QFont f = font();
    f.setPointSizeF(8);
    p.setFont(f);
    double lab = step * 5;
    while (lab * k < 45)
        lab *= 2;
    QPointF m0 = toMm({38, 20}), m1 = toMm({double(width()), double(height())});
    for (double x = std::ceil(m0.x() / lab) * lab; x < m1.x(); x += lab) {
        double X = toPx({x, 0}).x();
        p.drawLine(QPointF(X, 15), QPointF(X, 20));
        p.drawText(QRectF(X - 30, 1, 60, 14), Qt::AlignCenter, QString::number(x, 'g', 6));
    }
    for (double y = std::ceil(m1.y() / lab) * lab; y < m0.y(); y += lab) {
        double Y = toPx({0, y}).y();
        if (Y < 26)
            continue;
        p.drawLine(QPointF(33, Y), QPointF(38, Y));
        p.drawText(QRectF(0, Y - 7, 31, 14), Qt::AlignRight | Qt::AlignVCenter, QString::number(y, 'g', 6));
    }
    p.setPen(QPen(cBeam, 1.6));
    QPointF z = toPx({0, 0});
    p.drawLine(z, z + QPointF(26, 0));
    p.setPen(QPen(QColor("#1E9E6A"), 1.6));
    p.drawLine(z, z - QPointF(0, 26));
    if (headOn && startMode && !doc->isEmpty()) { // show where the job will really be engraved
        QRectF b = docBounds(*doc);
        b.translate(head - (startMode == 1 ? b.topLeft() : b.center()));
        QPointF a = toPx(b.topLeft()), c = toPx(b.bottomRight());
        QRectF q(QPointF(a.x(), c.y()), QPointF(c.x(), a.y()));
        p.setPen(QPen(QColor("#E07A00"), 2, Qt::DashLine));
        p.setBrush(QColor(224, 122, 0, 28));
        p.drawRect(q);
        QFont f = font();
        f.setPointSizeF(9);
        p.setFont(f);
        p.setPen(QColor("#B35F00"));
        p.drawText(QRectF(q.left() - 80, q.top() - 20, q.width() + 160, 18), Qt::AlignCenter,
                   L("wird hier graviert", "engraved here"));
    }
    if (headOn) {
        QPointF h = toPx(head);
        if (beam) {
            QRadialGradient g(h, 16);
            g.setColorAt(0, QColor(255, 120, 40, 230));
            g.setColorAt(1, QColor(255, 120, 40, 0));
            p.setPen(Qt::NoPen);
            p.setBrush(g);
            p.drawEllipse(h, 16, 16);
        }
        p.setPen(QPen(cBeam, 1.5));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(h, 6, 6);
        p.drawLine(h - QPointF(11, 0), h + QPointF(11, 0));
        p.drawLine(h - QPointF(0, 11), h + QPointF(0, 11));
    }
    if (doc->isEmpty()) {
        p.setPen(QColor("#8A7F6C"));
        f.setPointSizeF(12);
        p.setFont(f);
        p.drawText(b, Qt::AlignCenter, L("Bild, SVG, DXF oder G-Code hierher ziehen", "Drop an image, SVG, DXF or G-code here"));
    }
}

void Canvas::mousePressEvent(QMouseEvent *e) {
    QPointF px = e->position(), mm = toMm(px);
    start = mm;
    last = px;
    dragged = false;
    if (e->button() == Qt::MiddleButton || (e->button() == Qt::LeftButton && (handTool || preview))) {
        mode = Pan;
        setCursor(Qt::ClosedHandCursor);
        return;
    }
    if (e->button() == Qt::RightButton) {
        int id = hit(mm);
        if (id && !sel.contains(id)) {
            sel = {id};
            emit selected();
            update();
        }
        emit contextMenu(e->globalPosition().toPoint(), mm);
        return;
    }
    before = *doc;
    box0 = selBox();
    hnd = handleAt(px);
    if (hnd >= 0) {
        mode = hnd == 8 ? Rotate : Scale;
        return;
    }
    int id = hit(mm);
    bool add = e->modifiers() & (Qt::ShiftModifier | Qt::ControlModifier);
    if (!id) {
        if (!add)
            sel.clear();
        mode = Rubber;
        rubber = mm;
        emit selected();
        update();
        return;
    }
    if (add) {
        if (sel.contains(id))
            sel.remove(id);
        else
            sel << id;
    } else if (!sel.contains(id))
        sel = {id};
    mode = sel.contains(id) ? MoveSel : None;
    emit selected();
    update();
}
void Canvas::mouseMoveEvent(QMouseEvent *e) {
    QPointF px = e->position(), mm = toMm(px);
    if (mode == None) {
        static const Qt::CursorShape c[9] = {Qt::SizeFDiagCursor, Qt::SizeVerCursor,   Qt::SizeBDiagCursor,
                                             Qt::SizeHorCursor,   Qt::SizeFDiagCursor, Qt::SizeVerCursor,
                                             Qt::SizeBDiagCursor, Qt::SizeHorCursor,   Qt::PointingHandCursor};
        int h = handleAt(px);
        setCursor(h >= 0 ? c[h] : preview || handTool ? Qt::OpenHandCursor : Qt::ArrowCursor);
        return;
    }
    if (mode == Pan) {
        org += px - last;
        last = px;
        dragged = userView = true;
        update();
        return;
    }
    if (mode == Rubber) {
        rubber = mm;
        update();
        return;
    }
    QPointF d0 = px - last;
    if (!dragged && std::hypot(d0.x(), d0.y()) < 3)
        return;
    if (!dragged) {
        emit aboutToChange();
        dragged = true;
    }
    QPointF d = mm - start;
    if (e->modifiers() & Qt::ShiftModifier && mode == MoveSel) {
        if (std::fabs(d.x()) > std::fabs(d.y()))
            d.setY(0);
        else
            d.setX(0);
    }
    double sx = 1, sy = 1, ang = 0;
    QPointF fix = box0.center();
    if (mode == Scale) {
        // handle order: 0..7 clockwise from top left; box0 has y pointing up (top() is the lower edge)
        bool l = hnd == 0 || hnd == 6 || hnd == 7, r = hnd == 2 || hnd == 3 || hnd == 4, t = hnd <= 2, bo = hnd >= 4 && hnd <= 6;
        double W = qMax(box0.width(), 1e-6), H = qMax(box0.height(), 1e-6);
        if (l) {
            fix.setX(box0.right());
            sx = (W - d.x()) / W;
        }
        if (r) {
            fix.setX(box0.left());
            sx = (W + d.x()) / W;
        }
        if (t) {
            fix.setY(box0.top());
            sy = (H + d.y()) / H;
        }
        if (bo) {
            fix.setY(box0.bottom());
            sy = (H - d.y()) / H;
        }
        if (hnd % 2 == 0 && !(e->modifiers() & Qt::ShiftModifier))
            sx = sy = qMax(sx, sy);
        sx = qMax(sx, 0.2 / W);
        sy = qMax(sy, 0.2 / H);
    } else if (mode == Rotate) {
        QPointF a = start - fix, b = mm - fix;
        ang = (std::atan2(b.y(), b.x()) - std::atan2(a.y(), a.x())) * 180 / M_PI;
        if (!(e->modifiers() & Qt::ShiftModifier))
            ang = std::round(ang);
        else
            ang = std::round(ang / 15) * 15;
    }
    for (int i = 0; i < doc->size(); ++i) {
        Obj &o = (*doc)[i];
        if (!sel.contains(o.id))
            continue;
        const Obj &b = before[i];
        if (mode == MoveSel) {
            o.cx = b.cx + d.x();
            o.cy = b.cy + d.y();
        } else if (mode == Scale) {
            bool sw = std::fabs(std::fabs(std::remainder(b.rot, 180)) - 90) < 45;
            o.cx = fix.x() + (b.cx - fix.x()) * sx;
            o.cy = fix.y() + (b.cy - fix.y()) * sy;
            o.w = b.w * (sw ? sy : sx);
            o.h = b.h * (sw ? sx : sy);
        } else {
            double c = std::cos(ang * M_PI / 180), s = std::sin(ang * M_PI / 180), x = b.cx - fix.x(), y = b.cy - fix.y();
            o.cx = fix.x() + x * c - y * s;
            o.cy = fix.y() + x * s + y * c;
            o.rot = std::remainder(b.rot + ang, 360);
        }
    }
    emit live();
    update();
}
void Canvas::mouseReleaseEvent(QMouseEvent *) {
    Mode m = mode;
    mode = None;
    setCursor(Qt::ArrowCursor);
    if (m == Rubber) {
        QRectF r = QRectF(start, rubber).normalized();
        if (r.width() * k > 3 || r.height() * k > 3) {
            for (auto &o : *doc)
                if (r.contains(o.bounds()))
                    sel << o.id;
            emit selected();
        }
    }
    if (dragged && m != Pan)
        emit changed();
    before.clear();
    update();
}
void Canvas::mouseDoubleClickEvent(QMouseEvent *e) {
    int id = hit(toMm(e->position()));
    for (auto &o : *doc)
        if (o.id == id && o.isText) {
            sel = {id};
            emit selected();
            emit editText();
            return;
        }
}
void Canvas::wheelEvent(QWheelEvent *e) {
    double f = std::pow(1.0015, e->angleDelta().y());
    double nk = qBound(0.05, k * f, 400.0);
    QPointF m = toMm(e->position());
    k = nk;
    org = e->position() - QPointF(m.x() * k, -m.y() * k);
    userView = true;
    update();
}
void Canvas::keyPressEvent(QKeyEvent *e) {
    if (sel.isEmpty() || preview) {
        QWidget::keyPressEvent(e);
        return;
    }
    double s = e->modifiers() & Qt::ShiftModifier ? 10 : e->modifiers() & Qt::AltModifier ? 0.1 : 1;
    QPointF d;
    switch (e->key()) {
    case Qt::Key_Left:
        d = {-s, 0};
        break;
    case Qt::Key_Right:
        d = {s, 0};
        break;
    case Qt::Key_Up:
        d = {0, s};
        break;
    case Qt::Key_Down:
        d = {0, -s};
        break;
    default:
        QWidget::keyPressEvent(e);
        return;
    }
    emit aboutToChange();
    for (auto &o : *doc)
        if (sel.contains(o.id)) {
            o.cx += d.x();
            o.cy += d.y();
        }
    emit changed();
    update();
}
void Canvas::dragEnterEvent(QDragEnterEvent *e) {
    if (e->mimeData()->hasUrls())
        e->acceptProposedAction();
}
void Canvas::dropEvent(QDropEvent *e) {
    QStringList l;
    for (auto &u : e->mimeData()->urls())
        if (u.isLocalFile())
            l << u.toLocalFile();
    if (!l.isEmpty())
        emit filesDropped(l);
}
