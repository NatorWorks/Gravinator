// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Sascha Pape
#pragma once
#include "model.h"
struct JobOptions {
    GrblSettings grbl; // machine data for step grid, acceleration and S range
    QPointF offset;    // added to every coordinate
    int overscanMode = 0;
    double overscan = 2;      // 0 automatic, 1 fixed mm, 2 off
    double tolerance = 0.005; // allowed deviation of curves in mm
    double scanOffset = 0;    // shift of reverse lines in mm (compensates laser delay)
    bool snapPitch = true;    // line spacing in whole motor steps
    bool innerFirst = true;
    bool returnHome = false; // after the last pass and with the laser off: rapid to X0 Y0, Z untouched
    bool oldGrbl = false;    // GRBL 0.9: no M4
    double maxS() const {
        double s = gs(grbl, 30, 1000);
        return s > 0 ? s : 1000;
    }
};
struct Toolpath {
    QVector<QByteArray> lines; // ready to stream
    QVector<Move> moves;       // same path for preview; s in percent, <0 rapid
    QVector<int> moveLine;     // index of the G-code line of each move
    QRectF burn, travel;       // burnt area / area including run-up
    double seconds = 0;
    QString error;
    QStringList notes;
};
Toolpath generate(const Doc &d, const JobOptions &o);
double estimateSeconds(const QVector<Move> &m, const GrblSettings &g);
// Processed pixels of an image object in its scan grid (255 = nothing burnt), used by engraving and preview alike
QImage renderImage(const Obj &o, double pitch, QTransform *gridToWork, double maxPixels, double angle);
