// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Sascha Pape
// Milling ("Carvinator"): turns the objects into tool paths for a small GRBL router such as the CNC 3018.
#pragma once
#include "model.h"
#include "toolpath.h"

struct Tool {
    enum Type { Flat, V, Ball, Drill };
    QString id, name;
    int type = Flat;
    double d = 3.175;    // largest cutting diameter
    double angle = 0;    // V: full angle
    double tip = 0;      // V: flat width at the tip
    double maxDepth = 0; // cutting length, 0 = unknown
    double radiusAt(double depth) const; // radius of the tool at this height above its tip
    double heightAt(double r) const;     // height of the tool surface above the tip at this distance from the axis
};
QVector<Tool> millTools(); // built-in and own ones
void saveOwnTools(const QVector<Tool> &own);
bool isOwnTool(const QString &id);

struct Material {
    QString id, name;
    double feed, step, plunge; // for a 3.175 mm end mill: mm/min, mm per pass, mm/min
    QString hint;
};
QVector<Material> millMaterials();

struct MillOptions {
    GrblSettings grbl;
    QString material = "ply";
    QSizeF stock{100, 100};
    double thick = 5;      // of the workpiece
    double tempo = 1;      // 0.6 careful, 1 normal, 1.4 fast
    double safeZ = 5;      // height for moves above the workpiece
    double through = 0.3;  // how far cuts go below the workpiece
    double spinUp = 2;     // seconds until the motor has reached its speed
    double spindle = 100;  // percent of $30
    bool spindleByHand = false;
    bool returnHome = true;
    double maxS() const {
        double s = gs(grbl, 30, 1000);
        return s > 0 ? s : 1000;
    }
};
struct MillStep { // everything done with one tool
    Tool tool;
    QStringList work; // what happens, for the user
    Toolpath path;    // moves: s = percent of the workpiece thickness, <0 above the material
    double deepest = 0;
};
struct MillJob {
    QVector<MillStep> steps;
    QStringList notes;
    QString error;
    QRectF area; // of all cutting moves including the tool radius
    double seconds = 0, deepest = 0;
};
struct Cutting { // values used for one object
    double feed, plunge, step;
};
Cutting cuttingFor(const Tool &t, const Obj &o, const MillOptions &m);
Tool toolFor(const Obj &o, const MillOptions &m); // the chosen tool or the suggested one
double depthFor(const Obj &o, const MillOptions &m);
int millOpOf(const Obj &o); // chosen or suggested kind of work
QVector<int> millOpsFor(const Obj &o); // sensible kinds of work for an object
MillJob generateMill(const Doc &d, const MillOptions &o);
// Shaded picture of the workpiece after all steps; area in mm
QImage millResult(const MillJob &j, const MillOptions &o, QRectF *area);
QVector<float> millHeights(const MillJob &j, const QRectF &area, double grid, int *w, int *h); // for picture and tests
