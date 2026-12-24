#pragma once
#include "model.h"
// Returns new objects. warn collects hints about unsupported content.
bool importFile(const QString &file, double smax, Doc *out, QString *err, QString *warn);
bool parseGcode(const QByteArray &data, QVector<Move> *out, QString *warn);
QPainterPath traceImage(const QImage &img, int threshold, bool invert, double simplify);
QVector<QPointF> simplify(const QVector<QPointF> &p, double tol);
