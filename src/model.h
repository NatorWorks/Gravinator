// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Sascha Pape
#pragma once
#include "common.h"
#include <QImage>
#include <QPainterPath>
#include <QTransform>
#include <QVector>

struct Move {
    double x, y;
    float s;
    float f;
    float z = 0; // milling only
}; // s: raw S value of a file; <0 = rapid. f in mm/min

struct Params {
    enum Op { Line, Fill, FillLine };
    enum Img { Gray, Threshold, Floyd, Atkinson, Bayer };
    int op = Line, img = Floyd;
    double power = 20, minPower = 0, speed = 1000, lpmm = 8, angle = 0;
    int passes = 1;
    bool cross = false, bidir = true, dynamic = true, air = false, invert = false;
    int brightness = 0, contrast = 0, threshold = 128;
    double gamma = 1;
    bool operator==(const Params &) const = default;
};

struct MillParams {
    enum Op { Auto, Cut, Hole, Engrave, Letter, Pocket, Drill, Relief, Isolate };
    int op = Auto;
    double depth = 1;        // mm
    bool through = false;    // drill: all the way through (cutting always goes through)
    bool tabs = true;        // cut: leave holding tabs
    QString tool;            // empty = suggested
    double feed = 0, step = 0; // 0 = suggested
    int fine = 1;            // relief: 0 coarse, 1 medium, 2 fine
    int lanes = 2;           // isolation: number of tracks side by side
    bool operator==(const MillParams &) const = default;
};

struct Obj {
    enum Kind { Image, Path, Program };
    int id = 0;
    Kind kind = Path;
    QString name;
    bool on = true;
    QImage img;         // Image
    QPainterPath path;  // Path, natural coordinates in mm, y pointing up
    QVector<Move> prog; // Program (imported G-code)
    bool isText = false, bold = false, italic = false;
    QString text, family;
    int align = 0;
    QRectF nat; // natural bounds (image: 0,0,w,h in pixels)
    double cx = 0, cy = 0, w = 10, h = 10, rot = 0;
    bool fx = false, fy = false;
    Params p;
    MillParams m;
    int pcb = 0; // 1 copper, 2 outline, 3 drill holes: from circuit board files, keeps their common position

    QTransform xf() const; // natural -> workpiece mm
    QRectF bounds() const; // axis aligned box in workpiece mm
    void setPath(const QPainterPath &pp, bool resetSize = true);
    void moveTo(double left, double bottom);
};
using Doc = QVector<Obj>;

QPainterPath textPath(const Obj &o); // size: 100 units per em, y up
void rebuildText(Obj &o, double mmPerUnit);
QPainterPath ellipsePath(double w, double h);
QRectF docBounds(const Doc &d);
int newId();
bool saveDoc(const QString &file, const Doc &d, QString *err);
bool loadDoc(const QString &file, Doc *d, QString *err);
