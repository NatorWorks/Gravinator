// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Sascha Pape
#pragma once
#include "model.h"
// Returns new objects. warn collects hints about unsupported content.
bool importFile(const QString &file, double smax, Doc *out, QString *err, QString *warn);
bool parseGcode(const QByteArray &data, QVector<Move> *out, QString *warn);
QPainterPath traceImage(const QImage &img, int threshold, bool invert, double simplify);
QVector<QPointF> simplify(const QVector<QPointF> &p, double tol);
// Gerber and drill files. Coordinates stay as in the file so that all layers fit together.
bool isBoardFile(const QString &file);
bool importBoard(const QString &file, Doc *out, QString *err, QString *warn, bool *bottom);
