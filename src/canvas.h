// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Sascha Pape
#pragma once
#include "model.h"
#include "toolpath.h"
#include <QCache>
#include <QPixmap>
#include <QSet>
#include <QWidget>

class Canvas : public QWidget {
    Q_OBJECT
  public:
    explicit Canvas(QWidget *p = nullptr);
    Doc *doc = nullptr;
    QSet<int> sel;
    QSizeF bed{300, 300};
    QPointF head;
    int startMode = 0; // 0 as drawn, 1/2 the job runs at the laser head
    bool headOn = false, beam = false;
    QSizeF stock;       // milling: size of the workpiece, else empty
    QPixmap result;     // milling: picture of the finished workpiece
    QRectF resultArea;  // mm
    bool showWays = false;
    const Toolpath *preview = nullptr;
    int previewUpTo = -1;
    QPointF previewShift;
    void fit();
    void fitSelection(QRectF r);
    void invalidatePreview() {
        pcache = {};
        update();
    }
  signals:
    void selected();
    void changed(); // finished edit
    void live();    // while dragging
    void aboutToChange();
    void moveHead(QPointF p);
    void editText();
    void contextMenu(QPoint global, QPointF mm);
    void filesDropped(QStringList files);

  protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void mouseDoubleClickEvent(QMouseEvent *) override;
    void wheelEvent(QWheelEvent *) override;
    void keyPressEvent(QKeyEvent *) override;
    void resizeEvent(QResizeEvent *) override;
    void dragEnterEvent(QDragEnterEvent *) override;
    void dropEvent(QDropEvent *) override;

  private:
    double k = 2;
    QPointF org;
    bool userView = false; // pixel = org + (x*k, -y*k)
    QPointF toPx(QPointF m) const { return {org.x() + m.x() * k, org.y() - m.y() * k}; }
    QPointF toMm(QPointF p) const { return {(p.x() - org.x()) / k, (org.y() - p.y()) / k}; }
    QRectF selBox() const;
    int hit(QPointF mm) const;
    int handleAt(QPointF px) const;
    QPointF handlePos(int i, QRectF r) const;
    void drawObj(QPainter &p, const Obj &o);
    QPixmap imgPix(const Obj &o);
    enum Mode { None, Pan, MoveSel, Scale, Rotate, Rubber } mode = None;
    int hnd = -1;
    QPointF start, last;
    bool dragged = false, handTool = false;
    Doc before;
    QRectF box0;
    QPointF rubber;
    struct CI {
        Params p;
        double w, h, rot;
        bool fx, fy;
        qint64 key;
        QPixmap pm;
        QTransform g;
    };
    QHash<int, CI> cache;
    struct Pic {
        qint64 key;
        bool inv;
        QPixmap pm;
    };
    QHash<int, Pic> pics;
    QPixmap pcache;
    QPointF pcOrg;
    double pcK = 0;
    int pcUp = -2;
};
