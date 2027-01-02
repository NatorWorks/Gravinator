// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Sascha Pape
// "Carvinator": everything of the main window that belongs to milling
#include "depth.h"
#include "import.h"
#include "mainwindow.h"
#include <QtWidgets>
#include <memory>
#include <thread>

static QDoubleSpinBox *num(double lo, double hi, int dec, const QString &suf, double step) {
    auto *s = new QDoubleSpinBox;
    s->setRange(lo, hi);
    s->setDecimals(dec);
    s->setSuffix(suf);
    s->setSingleStep(step);
    s->setKeyboardTracking(false);
    s->setMinimumWidth(70);
    return s;
}
static QLabel *hintLabel() {
    auto *l = new QLabel;
    l->setObjectName("hint");
    l->setWordWrap(true);
    return l;
}
static QString mins(double s) {
    int t = int(std::lround(s / 60));
    return t < 2    ? L("höchstens 2 Minuten", "2 minutes at most")
           : t < 90 ? L("etwa %1 Minuten", "about %1 minutes").arg(t)
                    : L("etwa %1 Stunden", "about %1 hours").arg(QLocale().toString(s / 3600, 'f', 1));
}

// ---- kinds of work ----------------------------------------------------------
struct OpInfo {
    int op;
    QString name, tip;
};
static QVector<OpInfo> opInfos() {
    using M = MillParams;
    return {{M::Cut, L("Ausschneiden", "Cut out"), L("Schneidet das Teil aus. Der Fräser läuft außen herum, Öffnungen im Teil innen.",
                                                    "Cuts the part out. The bit runs around the outside, and inside of openings.")},
            {M::Hole, L("Öffnung", "Opening"), L("Schneidet eine Öffnung in genau dieser Größe in das Werkstück.",
                                                 "Cuts an opening of exactly this size into the workpiece.")},
            {M::Engrave, L("Linie gravieren", "Engrave line"), L("Die Spitze folgt genau der gezeichneten Linie.",
                                                                 "The tip follows exactly the drawn line.")},
            {M::Letter, L("Schrift, V-Nut", "Lettering"), L("Schrift und Motive mit einem V-Stichel: breite Stellen werden tiefer, feine flacher.",
                                                            "Letters and motifs with a V-bit: wide places get deeper, fine ones shallower.")},
            {M::Pocket, L("Tasche", "Pocket"), L("Räumt die ganze Fläche bis zur gewählten Tiefe aus.", "Clears the whole area to the chosen depth.")},
            {M::Drill, L("Bohren", "Drill"), L("Bohrt in die Mitte jeder Form. Größere Löcher fräst der Fräser rund aus.",
                                               "Drills in the centre of every shape. Larger holes are milled round.")},
            {M::Relief, L("3D-Relief", "3D relief"), L("Helle Stellen des Bildes bleiben hoch, dunkle werden tief.",
                                                       "Bright parts of the image stay high, dark ones get deep.")},
            {M::Isolate, L("Leiterbahnen", "Tracks"), L("Fräst um die Leiterbahnen herum und lässt das Kupfer stehen.",
                                                        "Mills around the tracks and leaves the copper.")}};
}
static QIcon opIcon(int op) {
    using M = MillParams;
    QPixmap pm(56, 56);
    pm.setDevicePixelRatio(2);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    const QColor wood("#D8B384"), way("#6FA3FF"), deep("#7A5532");
    p.setPen(Qt::NoPen);
    p.setBrush(wood);
    auto dash = QPen(way, 2, Qt::DashLine);
    dash.setDashPattern({2, 1.4});
    if (op == M::Cut) {
        p.drawRoundedRect(QRectF(6, 6, 16, 16), 3, 3);
        p.setBrush(Qt::NoBrush);
        p.setPen(dash);
        p.drawRoundedRect(QRectF(2, 2, 24, 24), 6, 6);
    } else if (op == M::Hole) {
        QPainterPath q;
        q.addRect(1, 1, 26, 26);
        q.addEllipse(QPointF(14, 14), 9, 9);
        p.drawPath(q);
        p.setBrush(Qt::NoBrush);
        p.setPen(dash);
        p.drawEllipse(QPointF(14, 14), 6, 6);
    } else if (op == M::Engrave) {
        p.drawRoundedRect(QRectF(1, 1, 26, 26), 3, 3);
        QPainterPath q(QPointF(5, 19));
        q.cubicTo(10, 2, 17, 28, 23, 9);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(deep, 2.2));
        p.drawPath(q);
    } else if (op == M::Letter) {
        p.drawRoundedRect(QRectF(1, 1, 26, 26), 3, 3);
        QFont f = QApplication::font();
        f.setBold(true);
        f.setPixelSize(22);
        p.setFont(f);
        p.setPen(deep);
        p.drawText(QRectF(0, 0, 28, 27), Qt::AlignCenter, "A");
    } else if (op == M::Pocket || op == M::Relief) { // seen from the side
        QPainterPath q(QPointF(1, 26));
        q.lineTo(1, 9);
        if (op == M::Pocket) {
            q.lineTo(7, 9);
            q.lineTo(7, 18);
            q.lineTo(21, 18);
            q.lineTo(21, 9);
        } else {
            q.lineTo(3, 19);
            q.cubicTo(8, 19, 8, 6, 13, 6);
            q.cubicTo(17, 6, 17, 15, 20, 13);
            q.cubicTo(22, 11, 24, 18, 25, 19);
        }
        q.lineTo(27, 9);
        q.lineTo(27, 26);
        q.closeSubpath();
        p.drawPath(q);
    } else if (op == M::Drill) {
        p.drawRoundedRect(QRectF(1, 1, 26, 26), 3, 3);
        p.setBrush(QColor("#20252B"));
        for (QPointF c : {QPointF(8, 8), QPointF(20, 8), QPointF(8, 20), QPointF(20, 20)})
            p.drawEllipse(c, 3, 3);
    } else {
        p.setBrush(QColor("#2F7A53"));
        p.drawRoundedRect(QRectF(1, 1, 26, 26), 3, 3);
        p.setPen(QPen(QColor("#E0A36A"), 3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPolyline(QPolygonF({{7, 8}, {7, 15}, {20, 21}}));
        p.setPen(Qt::NoPen);
        p.setBrush(QColor("#E0A36A"));
        p.drawEllipse(QPointF(7, 8), 4, 4);
        p.drawEllipse(QPointF(20, 21), 4, 4);
    }
    return QIcon(pm);
}
void MainWindow::millDefaults(Obj &o, int op) const {
    using M = MillParams;
    if (o.kind == Obj::Program)
        return;
    o.m = {};
    o.m.op = op;
    o.m.depth = op == M::Engrave ? 0.4 : op == M::Letter || op == M::Pocket ? 2 : op == M::Relief ? 3 : op == M::Isolate ? 0.1 : op == M::Drill ? 3 : 1;
    if (op != M::Isolate && op != M::Drill)
        o.m.depth = qMin(o.m.depth, millOptions().thick * 0.7);
    o.m.through = op == M::Drill;
}

// ---- switch between laser and router ----------------------------------------
void MainWindow::setMill(bool on) {
    if (on == mill)
        return;
    if (mc.jobActive() || millRun) {
        statusBar()->showMessage(L("Umschalten geht erst, wenn der Auftrag fertig ist.", "Switching is possible after the job has finished."), 6000);
        for (auto *b : findChildren<QToolButton *>("mode"))
            b->setChecked(b->property("mill").toBool() == mill);
        return;
    }
    if (mc.focusOn())
        mc.focus(false);
    if (cv->preview || !cv->result.isNull())
        setPreview(false);
    mill = on;
    cfg.setValue("millMode", on);
    mc.setMill(on);
    if (on)
        for (auto &o : doc)
            if (o.m.op == MillParams::Auto)
                if (int op = millOpOf(o); op != MillParams::Auto)
                    millDefaults(o, op);
    rebuild();
    restoreLaserMode();
    statusBar()->showMessage(on ? L("Carvinator: Fräsen mit der CNC", "Carvinator: milling with the CNC") : L("Laser", "Laser"), 4000);
    if (on && !cfg.value("millHello").toBool()) {
        cfg.setValue("millHello", true);
        millGuide();
    }
}
// The laser needs $32=1. If milling switched it off, going back to the laser switches it on again.
void MainWindow::restoreLaserMode() {
    if (mill || !mc.isOpen() || mc.jobActive() || !cfg.value("mill32").toBool() || grbl.isEmpty())
        return;
    cfg.setValue("mill32", false);
    if (gs(grbl, 32, 1) == 0) {
        mc.command("$32=1");
        mc.command("$$");
        grbl[32] = 1;
    }
}
// In laser mode GRBL switches the spindle off during fast moves and pauses, so it must be off for milling.
bool MainWindow::ensureMillMode() {
    if (mc.versionTimes10() < 11 || gs(grbl, 32, 0) == 0)
        return true;
    cfg.setValue("mill32", true);
    QEventLoop l;
    bool got = false;
    auto c = connect(&mc, &Machine::settingsRead, &l, [&](GrblSettings s) {
        got = gs(s, 32, 1) == 0;
        l.quit();
    });
    QTimer::singleShot(4000, &l, &QEventLoop::quit);
    mc.command("$32=0");
    mc.command("$$");
    l.exec(QEventLoop::ExcludeUserInputEvents);
    disconnect(c);
    if (!got)
        QMessageBox::warning(this, "Gravinator",
                             L("Die Steuerung ließ sich nicht auf Fräsen umstellen ($32=0). Es wurde nichts gestartet.",
                               "The controller could not be switched to milling ($32=0). Nothing was started."));
    return got;
}
MillOptions MainWindow::millOptions() const {
    MillOptions o;
    o.grbl = grbl;
    o.material = cfg.value("millMat", "ply").toString();
    o.stock = {cfg.value("millW", cfg.value("bedW", 300)).toDouble(), cfg.value("millH", cfg.value("bedH", 300)).toDouble()};
    o.thick = cfg.value("millT", 5).toDouble();
    o.tempo = QVector<double>{0.6, 1, 1.4}.value(cfg.value("millTempo", 1).toInt(), 1);
    o.spindleByHand = cfg.value("millHand", false).toBool();
    o.spindle = qBound(20, cfg.value("millSpeed", 100).toInt(), 100);
    o.safeZ = qBound(1.0, cfg.value("millSafeZ", 5).toDouble(), 60.0);
    o.through = qBound(0.0, cfg.value("millThrough", 0.3).toDouble(), 3.0);
    o.spinUp = qBound(1.0, cfg.value("millSpinUp", 2).toDouble(), 20.0);
    o.returnHome = cfg.value("millHome", true).toBool();
    return o;
}

// ---- controls ---------------------------------------------------------------
void MainWindow::buildMillLeft(QVBoxLayout *v) {
    gStock = new QGroupBox(L("1  Werkstück (mm)", "1  Workpiece (mm)"));
    {
        auto *g = new QGridLayout(gStock);
        millMat = new QComboBox;
        for (auto &m : millMaterials())
            millMat->addItem(m.name, m.id);
        const MillOptions o = millOptions();
        millMat->setCurrentIndex(qMax(0, millMat->findData(o.material)));
        sW = num(1, 5000, 1, "", 1);
        sH = num(1, 5000, 1, "", 1);
        sT = num(0.1, 200, 2, "", 0.5);
        sW->setValue(o.stock.width());
        sH->setValue(o.stock.height());
        sT->setValue(o.thick);
        auto *fit = new QPushButton(L("An Zeichnung anpassen", "Fit to drawing"));
        fit->setToolTip(L("Macht das Werkstück so groß wie die Zeichnung plus 8 mm Rand", "Makes the workpiece as large as the drawing plus 8 mm margin"));
        g->addWidget(millMat, 0, 0, 1, 4);
        g->addWidget(new QLabel(L("Breite", "Width")), 1, 0);
        g->addWidget(sW, 1, 1);
        g->addWidget(new QLabel(L("Tiefe", "Depth")), 1, 2);
        g->addWidget(sH, 1, 3);
        g->addWidget(new QLabel("<b>" + L("Dicke", "Thick") + "</b>"), 2, 0);
        g->addWidget(sT, 2, 1);
        g->addWidget(fit, 2, 2, 1, 2);
        g->setColumnStretch(1, 1);
        g->setColumnStretch(3, 1);
        auto *h = hintLabel();
        auto *full = new QPushButton(L("Ganze Arbeitsfläche", "Whole work area"));
        full->setToolTip(L("Macht das Werkstück so groß wie die Arbeitsfläche der Maschine", "Makes the workpiece as large as the work area of the machine"));
        connect(full, &QPushButton::clicked, this, [this] {
            cfg.remove("millW");
            cfg.remove("millH");
            syncStock();
            millChanged();
        });
        g->addWidget(full, 3, 0, 1, 4);
        g->addWidget(h, 4, 0, 1, 4);
        auto hint = [this, h] {
            QString t = millMaterials().value(millMat->currentIndex()).hint;
            h->setText(t);
            h->setVisible(!t.isEmpty());
        };
        hint();
        connect(millMat, &QComboBox::activated, this, [this, hint] {
            QString was = cfg.value("millMat", "ply").toString(), now = millMat->currentData().toString();
            cfg.setValue("millMat", now);
            if (now == "pcb" && was != "pcb")
                sT->setValue(1.6);
            hint();
            millChanged();
        });
        for (auto [s, k] : {std::pair{sW, "millW"}, std::pair{sH, "millH"}, std::pair{sT, "millT"}})
            connect(s, &QDoubleSpinBox::valueChanged, this, [this, k = QString(k)](double x) {
                cfg.setValue(k, x);
                millChanged();
            });
        connect(fit, &QPushButton::clicked, this, [this] {
            QRectF b = docBounds(doc);
            if (doc.isEmpty() || b.isNull())
                return;
            snapshot();
            const double m = 8;
            for (auto &o : doc) {
                o.cx += m - b.left();
                o.cy += m - b.top();
            }
            sW->setValue(std::ceil(b.width() + 2 * m));
            sH->setValue(std::ceil(b.height() + 2 * m));
            touch();
            loadProps();
            cv->fit();
        });
    }
    v->addWidget(gStock);
}
void MainWindow::buildMillObj(QVBoxLayout *v) {
    gMill = new QGroupBox(L("2  Was soll gefräst werden?", "2  What should be milled?"));
    auto *l = new QVBoxLayout(gMill);
    lPick = new QLabel(L("Füge oben etwas ein oder importiere eine Datei und klicke es an.", "Insert something above or import a file, then click it."));
    lPick->setWordWrap(true);
    l->addWidget(lPick);
    auto *g = new QGridLayout;
    g->setSpacing(5);
    opGroup = new QButtonGroup(gMill);
    int i = 0;
    for (auto &x : opInfos()) {
        auto *b = new QToolButton;
        b->setObjectName("op");
        b->setText(x.name);
        b->setToolTip(x.tip);
        b->setIcon(opIcon(x.op));
        b->setIconSize({28, 28});
        b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        b->setCheckable(true);
        b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        opGroup->addButton(b, x.op);
        b->setMinimumWidth(100);
        g->addWidget(b, i / 2, i % 2);
        ++i;
    }
    l->addLayout(g);
    millForm = new QWidget;
    auto *f = new QGridLayout(millForm);
    f->setContentsMargins(0, 4, 0, 0);
    f->setColumnStretch(1, 1);
    int r = 0;
    lDeep = new QLabel("<b>" + L("Tiefe", "Depth") + "</b>");
    deep = num(0.02, 200, 2, " mm", 0.1);
    f->addWidget(lDeep, r, 0);
    f->addWidget(deep, r++, 1);
    thru = new QCheckBox(L("Ganz durch das Werkstück", "All the way through"));
    f->addWidget(thru, r++, 0, 1, 2);
    tabsC = new QCheckBox(L("Haltestege stehen lassen (empfohlen)", "Leave holding tabs (recommended)"));
    tabsC->setToolTip(L("Kleine Stege halten das Teil fest, damit es am Ende nicht vom Fräser weggeschleudert wird. Danach mit dem Messer trennen.",
                        "Small bridges hold the part so that the bit does not throw it away at the end. Cut them with a knife afterwards."));
    f->addWidget(tabsC, r++, 0, 1, 2);
    aiB = new QPushButton(L("Foto in Relief umwandeln (KI) …", "Turn photo into relief (AI) …"));
    aiB->setObjectName("primary");
    aiB->setToolTip(L("Die KI schätzt, was auf dem Foto vorn und hinten ist. Läuft ganz auf deinem Computer, ohne Internet.",
                      "The AI estimates what is near and far in the photo. Runs entirely on your computer, without internet."));
    f->addWidget(aiB, r++, 0, 1, 2);
    invC = new QCheckBox(L("Hell und dunkel vertauschen", "Swap bright and dark"));
    f->addWidget(invC, r++, 0, 1, 2);
    lFine = new QLabel(L("Feinheit", "Detail"));
    fineB = new QComboBox;
    fineB->addItems({L("Grob, schnell", "Coarse, fast"), L("Mittel", "Medium"), L("Fein, langsam", "Fine, slow")});
    f->addWidget(lFine, r, 0);
    f->addWidget(fineB, r++, 1);
    lLanes = new QLabel(L("Breite", "Width"));
    lanesB = new QSpinBox;
    lanesB->setRange(1, 8);
    lanesB->setSuffix(L(" Bahnen", " tracks"));
    lanesB->setToolTip(L("Mehr Bahnen nebeneinander machen den Abstand zum übrigen Kupfer größer. Das Löten wird leichter.",
                         "More passes side by side widen the gap to the remaining copper and make soldering easier."));
    f->addWidget(lLanes, r, 0);
    f->addWidget(lanesB, r++, 1);
    f->addWidget(new QLabel(L("Fräser", "Bit")), r, 0);
    toolB = new QComboBox;
    f->addWidget(toolB, r++, 1);
    auto *more = new QToolButton;
    more->setObjectName("more");
    more->setCheckable(true);
    more->setText(L("Mehr Einstellungen", "More settings"));
    more->setArrowType(Qt::RightArrow);
    more->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    f->addWidget(more, r++, 0, 1, 2);
    auto *w = new QWidget;
    auto *m = new QGridLayout(w);
    m->setContentsMargins(0, 0, 0, 0);
    m->setColumnStretch(1, 1);
    feedS = num(0, 5000, 0, " mm/min", 50);
    stepS = num(0, 20, 2, " mm", 0.1);
    m->addWidget(new QLabel(L("Vorschub", "Feed")), 0, 0);
    m->addWidget(feedS, 0, 1);
    m->addWidget(new QLabel(L("Zustellung", "Depth per pass")), 1, 0);
    m->addWidget(stepS, 1, 1);
    auto *own = new QPushButton(L("Eigene Fräser verwalten …", "Manage own bits …"));
    m->addWidget(own, 2, 0, 1, 2);
    f->addWidget(w, r++, 0, 1, 2);
    w->hide();
    connect(more, &QToolButton::toggled, this, [=](bool on) {
        w->setVisible(on);
        more->setArrowType(on ? Qt::DownArrow : Qt::RightArrow);
    });
    l->addWidget(millForm);
    v->addWidget(gMill);
    connect(own, &QPushButton::clicked, this, &MainWindow::ownTools);
    connect(aiB, &QPushButton::clicked, this, &MainWindow::reliefAi);
    connect(opGroup, &QButtonGroup::idClicked, this, [this](int op) {
        if (loading)
            return;
        snapshot();
        for (auto &o : doc)
            if (cv->sel.contains(o.id) && millOpsFor(o).contains(op) && millOpOf(o) != op)
                millDefaults(o, op);
        touch();
        loadProps();
    });
    for (auto *s : {deep, feedS, stepS})
        connect(s, &QDoubleSpinBox::valueChanged, this, [this, s] { applyMill(s); });
    for (auto *s : {thru, tabsC, invC})
        connect(s, &QCheckBox::toggled, this, [this, s] { applyMill(s); });
    for (auto *s : {fineB, toolB})
        connect(s, &QComboBox::activated, this, [this, s] { applyMill(s); });
    connect(lanesB, &QSpinBox::valueChanged, this, [this] { applyMill(lanesB); });
}
void MainWindow::loadMill() { // called with loading = true
    using M = MillParams;
    if (!mill)
        return;
    Obj *o = current();
    const auto ops = o ? millOpsFor(*o) : QVector<int>{};
    const int op = o ? millOpOf(*o) : int(M::Auto);
    lPick->setText(o && ops.isEmpty() ? L("Fertiger G-Code: bitte über das Menü „Fräse → G-Code unverändert senden“ fräsen.",
                                          "Ready-made G-code: please mill it with the menu “Router → Send G-code unchanged”.")
                                      : L("Füge oben etwas ein oder importiere eine Datei und klicke es an.",
                                          "Insert something above or import a file, then click it."));
    lPick->setVisible(ops.isEmpty());
    opGroup->setExclusive(false);
    for (auto *b : opGroup->buttons()) {
        b->setVisible(ops.contains(opGroup->id(b)));
        b->setChecked(opGroup->id(b) == op);
    }
    opGroup->setExclusive(true);
    millForm->setVisible(op != M::Auto);
    if (op == M::Auto)
        return;
    const MillOptions mo = millOptions();
    const bool cut = op == M::Cut || op == M::Hole, rel = op == M::Relief;
    thru->setVisible(op == M::Drill);
    thru->setChecked(o->m.through);
    deep->setEnabled(!cut && !(op == M::Drill && o->m.through));
    deep->setMaximum(qMax(0.1, mo.thick));
    deep->setValue(cut || (op == M::Drill && o->m.through) ? mo.thick : o->m.depth);
    deep->setSuffix(cut ? L(" mm (ganz durch)", " mm (through)") : " mm");
    deep->setSingleStep(op == M::Isolate ? 0.02 : 0.1);
    tabsC->setVisible(cut);
    tabsC->setChecked(o->m.tabs);
    aiB->setVisible(rel);
    invC->setVisible(rel);
    invC->setChecked(o->p.invert);
    fineB->setVisible(rel);
    lFine->setVisible(rel);
    fineB->setCurrentIndex(o->m.fine);
    lanesB->setVisible(op == M::Isolate);
    lLanes->setVisible(op == M::Isolate);
    lanesB->setValue(o->m.lanes);
    Obj a = *o;
    a.m.tool.clear();
    toolB->clear();
    toolB->addItem(L("Vorschlag: ", "Suggested: ") + toolFor(a, mo).name, "");
    for (auto &t : millTools())
        toolB->addItem(t.name, t.id);
    toolB->setCurrentIndex(qMax(0, toolB->findData(o->m.tool)));
    a = *o;
    a.m.feed = a.m.step = 0;
    const Cutting c = cuttingFor(toolFor(*o, mo), a, mo);
    feedS->setSpecialValueText(L("automatisch (%1 mm/min)", "automatic (%1 mm/min)").arg(QLocale().toString(c.feed, 'f', 0)));
    stepS->setSpecialValueText(L("automatisch (%1 mm)", "automatic (%1 mm)").arg(QLocale().toString(c.step, 'f', 2)));
    feedS->setValue(o->m.feed);
    stepS->setValue(o->m.step);
}
void MainWindow::applyMill(QObject *s) {
    if (loading || !current())
        return;
    static QElapsedTimer t;
    static QObject *lastS = nullptr;
    if (s != lastS || !t.isValid() || t.elapsed() > 1500)
        snapshot();
    lastS = s;
    t.restart();
    const int op = millOpOf(*current());
    for (auto &o : doc) {
        if (!cv->sel.contains(o.id) || millOpOf(o) != op)
            continue;
        if (s == deep)
            o.m.depth = deep->value();
        else if (s == thru)
            o.m.through = thru->isChecked();
        else if (s == tabsC)
            o.m.tabs = tabsC->isChecked();
        else if (s == invC)
            o.p.invert = invC->isChecked();
        else if (s == fineB)
            o.m.fine = fineB->currentIndex();
        else if (s == lanesB)
            o.m.lanes = lanesB->value();
        else if (s == toolB)
            o.m.tool = toolB->currentData().toString();
        else if (s == feedS)
            o.m.feed = feedS->value();
        else if (s == stepS)
            o.m.step = stepS->value();
    }
    touch();
    loadProps();
}
void MainWindow::syncStock() {
    if (!mill)
        return;
    const QSizeF s = millOptions().stock;
    QSignalBlocker a(sW), b(sH);
    sW->setValue(s.width());
    sH->setValue(s.height());
    cv->stock = s;
    cv->update();
}
void MainWindow::millChanged() { // workpiece or machine values
    const MillOptions o = millOptions();
    cv->stock = mill ? o.stock : QSizeF();
    if (cv->preview || !cv->result.isNull())
        setPreview(false);
    cv->fit();
    if (!loading)
        loadProps();
}
void MainWindow::buildMillRight(QVBoxLayout *v) {
    gZero = new QGroupBox(L("3  Nullpunkt", "3  Zero point"));
    {
        auto *l = new QVBoxLayout(gZero);
        auto *t = new QLabel(L("Fräser mit den Pfeilen über die vordere linke Ecke des Werkstücks fahren.",
                               "Move the bit above the front left corner of the workpiece with the arrows."));
        t->setWordWrap(true);
        l->addWidget(t);
        bXY = new QPushButton(L("Diese Ecke ist der Nullpunkt", "This corner is the zero point"));
        bHeight = new QPushButton(L("Höhe mit Papier einstellen …", "Set height with paper …"));
        l->addWidget(bXY);
        l->addWidget(bHeight);
        lZero = new QLabel;
        lZero->setWordWrap(true);
        l->addWidget(lZero);
        connect(bXY, &QPushButton::clicked, this, [this] {
            setZeroHere();
        });
        connect(bHeight, &QPushButton::clicked, this, [this] { heightDialog(nullptr, 0, 0); });
    }
    v->addWidget(gZero);
}
void MainWindow::buildMillJob(QVBoxLayout *l) {
    millJobW = new QWidget;
    auto *g = new QGridLayout(millJobW);
    g->setContentsMargins(0, 0, 0, 0);
    g->setColumnStretch(1, 1);
    auto *sp = new QComboBox;
    sp->addItems({L("Über die Steuerung", "By the controller"), L("Ich schalte sie selbst", "I switch it myself")});
    sp->setCurrentIndex(cfg.value("millHand", false).toBool());
    auto *sl = new QSlider(Qt::Horizontal);
    auto *lv = new QLabel, *ls = new QLabel(L("Drehzahl", "Spindle speed"));
    lv->setMinimumWidth(42);
    lv->setAlignment(Qt::AlignRight);
    auto *h = hintLabel();
    auto *te = new QComboBox;
    te->addItems({L("Vorsichtig", "Careful"), L("Normal", "Normal"), L("Flott", "Fast")});
    te->setCurrentIndex(qBound(0, cfg.value("millTempo", 1).toInt(), 2));
    bSpin = new QPushButton(L("Spindel kurz testen", "Test the spindle briefly"));
    auto *pv = new QPushButton(L("Vorschau zeigen", "Show preview"));
    g->addWidget(new QLabel(L("Spindel", "Spindle")), 0, 0);
    g->addWidget(sp, 0, 1, 1, 2);
    g->addWidget(ls, 1, 0);
    g->addWidget(sl, 1, 1);
    g->addWidget(lv, 1, 2);
    g->addWidget(h, 2, 0, 1, 3);
    g->addWidget(new QLabel(L("Tempo", "Speed")), 3, 0);
    g->addWidget(te, 3, 1, 1, 2);
    g->addWidget(bSpin, 4, 0, 1, 3);
    g->addWidget(pv, 5, 0, 1, 3);
    auto mode = [=, this] {
        const bool hand = sp->currentIndex() == 1;
        QSignalBlocker b(sl);
        sl->setRange(20, 100);
        sl->setValue(int(millOptions().spindle));
        lv->setText(QString("%1 %").arg(sl->value()));
        for (QWidget *w : std::initializer_list<QWidget *>{sl, lv, ls})
            w->setVisible(!hand);
        bSpin->setVisible(!hand);
        h->setVisible(hand);
        h->setText(L("Gravinator sagt dir, wann du die Spindel ein- und ausschalten musst.",
                     "Gravinator tells you when to switch the spindle on and off."));
    };
    mode();
    connect(sp, &QComboBox::activated, this, [=, this](int i) {
        cfg.setValue("millHand", i == 1);
        mode();
        updateState();
        if (cv->preview || !cv->result.isNull())
            setPreview(false);
    });
    connect(sl, &QSlider::valueChanged, this, [=, this](int x) {
        cfg.setValue("millSpeed", x);
        lv->setText(QString("%1 %").arg(x));
    });
    connect(te, &QComboBox::activated, this, [this](int i) {
        cfg.setValue("millTempo", i);
        millChanged();
    });
    connect(bSpin, &QPushButton::clicked, this, &MainWindow::spindleTest);
    connect(pv, &QPushButton::clicked, this, [this] {
        aPrev->setChecked(!aPrev->isChecked());
        setPreview(aPrev->isChecked());
    });
    l->addWidget(millJobW);
}
void MainWindow::updateMillState(bool idle) {
    for (auto *b : findChildren<QToolButton *>("mode"))
        b->setEnabled(!mc.jobActive() && !millRun);
    if (!mill)
        return;
    for (QWidget *x : std::initializer_list<QWidget *>{lOvPn, ovP, lOvP})
        x->setVisible(!millOptions().spindleByHand);
    bXY->setEnabled(idle);
    bHeight->setEnabled(idle);
    bSpin->setEnabled(idle);
    auto mark = [](bool ok, const QString &t) {
        return QString("<span style='color:%1'>%2 %3</span>").arg(ok ? "#57C98B" : "#FFC76B", ok ? "✓" : "○", t);
    };
    lZero->setText(mark(zeroXY, zeroRestored ? L("Ecke vom letzten Mal", "Corner from last time") : zeroXY ? L("Ecke gesetzt", "Corner set") : L("Ecke noch nicht gesetzt", "Corner not set yet")) + "<br>" +
                   mark(zeroZ, zeroZ ? L("Höhe eingestellt", "Height set") : L("Höhe noch nicht eingestellt", "Height not set yet")));
}

// ---- preview ----------------------------------------------------------------
bool MainWindow::makeMillJob() {
    QApplication::setOverrideCursor(Qt::WaitCursor);
    millJob = generateMill(doc, millOptions());
    QApplication::restoreOverrideCursor();
    if (millJob.error.isEmpty())
        return true;
    QMessageBox::information(this, "Gravinator", millJob.error);
    return false;
}
static QString jobText(const MillJob &j) {
    QString s = "<b>" + L("Dauer %1", "Duration %1").arg(mins(j.seconds)) + "</b>";
    int n = 0;
    for (auto &x : j.steps)
        s += QString("<br>%1. %2: %3").arg(++n).arg("<b>" + x.tool.name.toHtmlEscaped() + "</b>", x.work.join(", ").toHtmlEscaped());
    for (auto &x : j.notes)
        s += "<br><span style='color:#FFC76B'>• " + x.toHtmlEscaped() + "</span>";
    return s;
}
bool MainWindow::millPreview(bool on) {
    prev = {};
    cv->result = {};
    if (on && !makeMillJob())
        on = false;
    if (!on)
        return false;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    cv->result = QPixmap::fromImage(millResult(millJob, millOptions(), &cv->resultArea));
    for (auto &s : millJob.steps) {
        prev.moves << s.path.moves;
        prev.lines << s.path.lines;
    }
    prev.seconds = millJob.seconds;
    QApplication::restoreOverrideCursor();
    lMill->setText(jobText(millJob));
    return true;
}

// ---- height, tool change ----------------------------------------------------
// step 0: only set the height. Otherwise: insert the bit for this step of the job.
bool MainWindow::heightDialog(const MillStep *s, int step, int of) {
    QDialog d(this);
    d.setObjectName("height");
    d.setWindowTitle(s ? L("Schritt %1 von %2", "Step %1 of %2").arg(step).arg(of) : L("Höhe einstellen", "Set height"));
    auto *v = new QVBoxLayout(&d);
    v->setSpacing(10);
    if (s) {
        auto *t = new QLabel(QString("<h3>%1</h3>%2 · %3")
                                 .arg(L("Einspannen: ", "Insert: ") + s->tool.name.toHtmlEscaped(), s->work.join(", ").toHtmlEscaped(), mins(s->path.seconds)));
        t->setWordWrap(true);
        v->addWidget(t);
    }
    auto *t = new QLabel(
        L("<ol style='margin-left:-20px'><li>Spindel muss <b>stillstehen</b>. Bei Bedarf mit „Hoch“ Platz schaffen und den Fräser fest einspannen.</li><li>Ein Blatt Papier auf eine <b>heile Stelle der "
          "Werkstück-Oberfläche</b> legen und den Fräser darüber fahren.</li><li>Fräser langsam absenken, am Ende in 0,05-mm-Schritten, bis sich das Papier "
          "<b>gerade noch</b> mit leichtem Widerstand ziehen lässt.</li><li>„Höhe übernehmen“ klicken.</li></ol>",
          "<ol style='margin-left:-20px'><li>The spindle must <b>stand still</b>. If needed make room with “Up”, then clamp the bit firmly.</li><li>Put a sheet of paper on an <b>intact spot of the "
          "workpiece surface</b> and move the bit above it.</li><li>Lower the bit slowly, at the end in 0.05 mm steps, until the paper can <b>just</b> be moved "
          "with a slight drag.</li><li>Click “Use this height”.</li></ol>"));
    t->setWordWrap(true);
    t->setMinimumWidth(460);
    v->addWidget(t);
    auto *g = new QGridLayout;
    auto *st1 = new QComboBox, *stz = new QComboBox;
    for (double x : {0.5, 1., 5., 10., 50.})
        st1->addItem(QLocale().toString(x) + " mm", x);
    st1->setCurrentIndex(2);
    for (double x : {0.05, 0.1, 0.5, 1., 5.})
        stz->addItem(QLocale().toString(x) + " mm", x);
    stz->setCurrentIndex(3);
    stz->setObjectName("stepz");
    QVector<QPushButton *> moves;
    auto mk = [&](const QString &x, int r, int c, int dx, int dy, int dz) {
        auto *b = new QPushButton(x);
        b->setObjectName(dz ? (dz > 0 ? "zup" : "zdown") : "jog");
        b->setAutoDefault(false);
        b->setFixedSize(dz ? 110 : 48, 36);
        g->addWidget(b, r, c);
        moves << b;
        connect(b, &QPushButton::clicked, &d, [=, this] {
            if (!mc.isOpen() || mc.jobActive())
                return;
            const double q = (dz ? stz : st1)->currentData().toDouble();
            QByteArray m = dz ? "Z" + QByteArray::number(dz * q, 'f', 3)
                              : (dx ? "X" + QByteArray::number(dx * q, 'f', 3) : "Y" + QByteArray::number(dy * q, 'f', 3));
            QByteArray f = "F" + QByteArray::number(dz ? 200 : jogF->value(), 'f', 0);
            if (mc.versionTimes10() < 11) {
                mc.command("G91G1" + m + f);
                mc.command("G90");
            } else
                mc.command("$J=G91G21" + m + f);
        });
    };
    mk("↑", 0, 1, 0, 1, 0);
    mk("←", 1, 0, -1, 0, 0);
    mk("→", 1, 2, 1, 0, 0);
    mk("↓", 2, 1, 0, -1, 0);
    g->addWidget(st1, 1, 1);
    st1->setFixedWidth(84);
    mk(L("▲ Hoch", "▲ Up"), 0, 4, 0, 0, 1);
    g->addWidget(stz, 1, 4);
    mk(L("▼ Runter", "▼ Down"), 2, 4, 0, 0, -1);
    g->setColumnMinimumWidth(3, 30);
    g->setColumnStretch(5, 1);
    v->addLayout(g);
    auto *take = new QPushButton(L("Papier klemmt leicht: Höhe übernehmen", "Paper drags slightly: use this height"));
    take->setObjectName("take");
    take->setAutoDefault(false);
    take->setMinimumHeight(38);
    v->addWidget(take);
    auto *msg = new QLabel;
    msg->setWordWrap(true);
    v->addWidget(msg);
    auto *row = new QHBoxLayout;
    auto *no = new QPushButton(s ? L("Abbrechen", "Cancel") : L("Schließen", "Close"));
    auto *go = new QPushButton(s ? L("Fräsen starten", "Start milling") : L("Fertig", "Done"));
    no->setAutoDefault(false);
    go->setObjectName("primary");
    go->setProperty("go", true);
    row->addStretch();
    row->addWidget(no);
    row->addWidget(go);
    v->addLayout(row);
    // valid from before only if this very bit was measured last
    bool ok = s && zeroZ && zTool == s->tool.id;
    auto show = [&] {
        msg->setText(ok ? "<span style='color:#57C98B'>✓ " +
                              (s && zTool == s->tool.id && zAgain
                                   ? L("Für diesen Fräser ist die Höhe schon eingestellt. Wurde er seitdem bewegt oder gewechselt, bitte neu einstellen.",
                                       "The height for this bit is already set. If it was moved or changed since, please set it again.")
                                   : L("Höhe übernommen. Der Fräser ist wieder hochgefahren. Papier wegnehmen.",
                                       "Height set. The bit has moved up again. Take the paper away.")) +
                              "</span>"
                        : QString());
        go->setEnabled(ok);
        go->setVisible(s || ok);
    };
    zAgain = ok;
    show();
    auto *pos = new QLabel;
    g->addWidget(pos, 1, 5, Qt::AlignLeft | Qt::AlignVCenter);
    auto idle = [&] {
        pos->setText("  Z " + QLocale().toString(st.wz, 'f', 2) + " mm");
        bool i = mc.isOpen() && st.base() == "Idle" && !mc.jobActive();
        take->setEnabled(i);
        go->setEnabled(i && ok);
        if (!mc.isOpen())
            d.reject();
    };
    idle();
    connect(&mc, &Machine::statusChanged, &d, [&](MachineStatus) { idle(); }, Qt::QueuedConnection);
    connect(&mc, &Machine::closed, &d, &QDialog::reject);
    connect(&mc, &Machine::alarm, &d, &QDialog::reject);
    connect(take, &QPushButton::clicked, &d, [&] {
        if (st.base() != "Idle")
            return;
        mc.command("G10L20P1Z" + QByteArray::number(cfg.value("millPaper", 0.1).toDouble(), 'f', 3)); // thickness of the paper
        mc.command(millUp());
        ok = zeroZ = true;
        zAgain = false;
        zTool = s ? s->tool.id : QString("?");
        show();
        updateState();
    });
    connect(no, &QPushButton::clicked, &d, &QDialog::reject);
    connect(go, &QPushButton::clicked, &d, &QDialog::accept);
    return d.exec() == QDialog::Accepted && ok && mc.isOpen();
}

// ---- start ------------------------------------------------------------------
void MainWindow::startMill() {
    if (!makeMillJob())
        return;
    if (!zeroXY) {
        QMessageBox m(this);
        m.setWindowTitle(L("Nullpunkt fehlt", "Zero point missing"));
        m.setIcon(QMessageBox::Information);
        m.setText(L("Steht der Fräser jetzt genau über der <b>vorderen linken Ecke</b> des Werkstücks?",
                    "Is the bit exactly above the <b>front left corner</b> of the workpiece now?"));
        m.setInformativeText(L("Die Ecke muss neu gesetzt werden, wenn die letzte Lage nicht sicher bekannt ist.",
                               "The corner has to be set again when the last position is not known for certain."));
        auto *y = m.addButton(L("Ja, hier setzen", "Yes, set it here"), QMessageBox::AcceptRole);
        m.addButton(QMessageBox::Cancel);
        m.exec();
        if (m.clickedButton() != y || !mc.isOpen())
            return;
        setZeroHere();
    }
    QStringList n = millJob.notes;
    if (zeroRestored)
        n << L("Die Ecke ist vom letzten Mal übernommen. Liegt das Werkstück anders oder wurde der Kopf von Hand verschoben, bitte neu setzen.",
               "The corner is taken over from last time. If the workpiece lies differently or the head was moved by hand, please set it again.");
    if (millJob.area.right() > cv->bed.width() || millJob.area.bottom() > cv->bed.height())
        n << L("Der Auftrag ist größer als die Arbeitsfläche (%1 × %2 mm).", "The job is larger than the work area (%1 × %2 mm).")
                 .arg(cv->bed.width())
                 .arg(cv->bed.height());
    QDialog d(this);
    d.setObjectName("check");
    d.setWindowTitle(L("Vor dem Fräsen", "Before milling"));
    auto *v = new QVBoxLayout(&d);
    MillJob show = millJob;
    show.notes = n;
    auto *t = new QLabel(jobText(show));
    t->setWordWrap(true);
    t->setMinimumWidth(460);
    v->addWidget(t);
    QVector<QCheckBox *> c;
    for (auto &x : {L("Der Stecker des Lasers ist abgezogen (sonst leuchtet er mit voller Stärke)", "The laser is unplugged (otherwise it lights up at high power)"),
                    L("Das Werkstück ist fest, die Klemmen sind aus dem Weg", "The workpiece is fixed, clamps are out of the way"),
                    L("Schutzbrille auf, Staub wird abgesaugt oder Maske auf", "Safety glasses on, dust extraction or mask in use")}) {
        c << new QCheckBox(x);
        v->addWidget(c.last());
    }
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Cancel);
    auto *go = bb->addButton(L("Weiter", "Continue"), QDialogButtonBox::AcceptRole);
    go->setObjectName("primary");
    go->setEnabled(false);
    v->addWidget(bb);
    for (auto *x : c)
        connect(x, &QCheckBox::toggled, &d, [=] { go->setEnabled(std::all_of(c.begin(), c.end(), [](QCheckBox *q) { return q->isChecked(); })); });
    connect(bb, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    if (!d.exec() || !mc.isOpen() || st.base() != "Idle" || !ensureMillMode())
        return;
    millIdx = 0;
    nextMill();
}
void MainWindow::nextMill() {
    if (millIdx >= millJob.steps.size() || !mc.isOpen())
        return;
    const bool hand = millOptions().spindleByHand;
    const MillStep s = millJob.steps[millIdx];
    if (!heightDialog(&s, millIdx + 1, millJob.steps.size())) {
        millRun = false;
        lTime->setText(L("Abgebrochen", "Cancelled"));
        updateState();
        return;
    }
    if (hand && QMessageBox::question(this, "Gravinator", L("Bitte jetzt die Spindel einschalten.\n\nLäuft sie mit voller Drehzahl?", "Please switch the spindle on now.\n\nIs it running at full speed?")) !=
                    QMessageBox::Yes) {
        millRun = false;
        updateState();
        return;
    }
    if (!mc.isOpen() || st.base() != "Idle")
        return;
    millRun = true;
    launch(s.path.lines, s.path.seconds);
}
void MainWindow::millDone(bool ok) {
    const bool hand = millOptions().spindleByHand;
    if (!ok) {
        millRun = false;
        updateState();
        if (!mc.isOpen())
            return;
        // wait for the restart of the controller after a stop
        QTimer::singleShot(1500, this, [this, hand] {
            if (!mc.isOpen() || mc.jobActive() || st.base() != "Idle" || !zeroZ || st.wz >= millOptions().safeZ - 0.1)
                return;
            QMessageBox m(this);
            m.setWindowTitle(L("Fräsen angehalten", "Milling stopped"));
            m.setIcon(QMessageBox::Warning);
            m.setText((hand ? L("Bitte die Spindel ausschalten. ", "Please switch the spindle off. ") : QString()) +
                      L("Der Fräser steckt noch im Werkstück. Senkrecht hochfahren?", "The bit is still inside the workpiece. Move it straight up?"));
            auto *y = m.addButton(L("Hochfahren", "Move up"), QMessageBox::AcceptRole);
            m.addButton(L("So lassen", "Leave it"), QMessageBox::RejectRole);
            m.exec();
            if (m.clickedButton() == y && mc.isOpen() && st.base() == "Idle" && st.wz < millOptions().safeZ - 0.1)
                mc.command(millUp());
        });
        return;
    }
    ++millIdx;
    const bool last = millIdx >= millJob.steps.size();
    if (hand)
        QMessageBox::information(this, "Gravinator", L("Bitte jetzt die Spindel ausschalten.", "Please switch the spindle off now."));
    if (last) {
        millRun = false;
        updateState();
        QMessageBox::information(this, "Gravinator",
                                 L("Fertig gefräst! Vor dem Herausnehmen warten, bis die Spindel steht.", "Milling finished! Wait until the spindle stands still before you take the part out."));
    } else
        nextMill();
}
void MainWindow::millFrame() {
    if (!mc.isOpen() || mc.jobActive() || st.base() != "Idle" || !makeMillJob())
        return;
    if (!zeroXY) {
        QMessageBox::information(this, "Gravinator", L("Bitte zuerst die Ecke des Werkstücks als Nullpunkt setzen (Schritt 3).", "Please set the corner of the workpiece as zero point first (step 3)."));
        return;
    }
    if (!zeroZ && QMessageBox::question(this, "Gravinator",
                                        L("Die Höhe ist noch nicht eingestellt. Der Rahmen wird in der jetzigen Höhe abgefahren.\n\nIst der Fräser frei über Werkstück und Klemmen?",
                                          "The height is not set yet. The frame is traced at the present height.\n\nIs the bit clear of workpiece and clamps?")) != QMessageBox::Yes)
        return;
    const QRectF b = millJob.area;
    auto P = [](double x, double y) { return "X" + QByteArray::number(x, 'f', 3) + "Y" + QByteArray::number(y, 'f', 3); };
    QVector<QByteArray> l{"G21", "G90"};
    if (zeroZ && st.wz < millOptions().safeZ)
        l << millUp();
    l << "G0" + P(b.left(), b.top()) << "G1F" + QByteArray::number(qMin(jogF->value(), 1500.0), 'f', 0) + P(b.right(), b.top()) << "G1" + P(b.right(), b.bottom())
      << "G1" + P(b.left(), b.bottom()) << "G1" + P(b.left(), b.top()) << "G0X0Y0";
    launch(l, 2 * (b.width() + b.height()) / qMin(jogF->value(), 1500.0) * 60);
}
void MainWindow::spindleTest() {
    const MillOptions o = millOptions();
    if (!mc.isOpen() || mc.jobActive() || st.base() != "Idle" || o.spindleByHand)
        return;
    if (QMessageBox::question(this, L("Spindel testen", "Test spindle"),
                              L("Die Spindel läuft 3 Sekunden mit %1 %.\n\nStecker des Lasers abgezogen, Fräser frei und Hände weg?", "The spindle runs for 3 seconds at %1 %.\n\nLaser unplugged, bit clear and hands away?")
                                  .arg(o.spindle)) != QMessageBox::Yes ||
        !ensureMillMode() || st.base() != "Idle")
        return;
    launch({"M3S" + QByteArray::number(o.maxS() * o.spindle / 100, 'f', 2), "G4P3", "M5"}, 3);
}
// Foreign G-code: the spindle limit of this machine applies there too
QVector<QByteArray> MainWindow::limitSpindle(QVector<QByteArray> l) const {
    const MillOptions o = millOptions();
    const double lim = o.spindleByHand ? 0 : o.maxS() * o.spindle / 100;
    static const QRegularExpression re("S(\\d*\\.?\\d+)", QRegularExpression::CaseInsensitiveOption);
    for (auto &x : l) {
        QString t = QString::fromLatin1(x);
        auto m = re.match(t);
        if (m.hasMatch() && m.captured(1).toDouble() > lim)
            x = t.replace(m.capturedStart(), m.capturedLength(), "S" + QString::number(lim, 'f', 2).remove(QRegularExpression("\\.?0+$"))).toLatin1();
    }
    return l;
}
void MainWindow::exportMill() {
    if (!makeMillJob())
        return;
    QString f = QFileDialog::getSaveFileName(this, L("G-Code exportieren", "Export G-code"), cfg.value("dir").toString() + L("/fraesen.nc", "/milling.nc"), "G-Code (*.nc *.gcode)");
    if (f.isEmpty())
        return;
    QFileInfo i(f);
    QStringList done;
    int k = 0;
    for (auto &s : millJob.steps) { // one file for each bit
        ++k;
        QString n = i.path() + "/" + i.completeBaseName() + (millJob.steps.size() > 1 ? QString("-%1-%2").arg(k).arg(s.tool.id) : QString()) + "." +
                    (i.suffix().isEmpty() ? "nc" : i.suffix());
        if (millJob.steps.size() > 1 && QFile::exists(n) &&
            QMessageBox::question(this, "Gravinator", L("„%1“ gibt es schon. Überschreiben?", "“%1” already exists. Overwrite?").arg(QFileInfo(n).fileName())) != QMessageBox::Yes)
            return;
        QSaveFile q(n);
        bool ok = q.open(QIODevice::WriteOnly);
        for (auto &l : s.path.lines)
            ok = ok && q.write(l + '\n') > 0;
        if (!ok || !q.commit()) {
            QMessageBox::warning(this, "Gravinator", q.errorString());
            return;
        }
        done << QFileInfo(n).fileName();
    }
    statusBar()->showMessage(L("Gespeichert: ", "Saved: ") + done.join(", "), 8000);
}

// ---- photo to relief --------------------------------------------------------
void MainWindow::reliefAi() {
    Obj *o = current();
    if (!o || o->kind != Obj::Image)
        return;
    if (depthModelFile().isEmpty()) {
        QMessageBox::warning(this, "Gravinator", L("Die KI-Datei fehlt. Bitte Gravinator neu installieren.", "The AI file is missing. Please reinstall Gravinator."));
        return;
    }
    const int id = o->id;
    const QImage src = o->img;
    QDialog d(this);
    d.setObjectName("ai");
    d.setWindowTitle(L("Foto in Relief umwandeln", "Turn photo into relief"));
    auto *v = new QVBoxLayout(&d);
    auto *h = new QHBoxLayout;
    auto *a = new QLabel, *b = new QLabel;
    for (auto *x : {a, b}) {
        x->setFixedSize(330, 300);
        x->setAlignment(Qt::AlignCenter);
        h->addWidget(x);
    }
    a->setPixmap(QPixmap::fromImage(src.scaled(330, 300, Qt::KeepAspectRatio, Qt::SmoothTransformation)));
    v->addLayout(h);
    auto *t = new QLabel(L("Links das Foto, rechts die Höhe: Weiß bleibt oben, Schwarz wird tief gefräst.", "Left the photo, right the height: white stays up, black is milled deep."));
    v->addWidget(t);
    auto *row = new QHBoxLayout;
    auto *sl = new QSlider(Qt::Horizontal);
    sl->setRange(0, 100);
    sl->setValue(50);
    row->addWidget(new QLabel(L("Feine Einzelheiten", "Fine detail")));
    row->addWidget(sl, 1);
    v->addLayout(row);
    auto *bar = new QProgressBar;
    v->addWidget(bar);
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Cancel);
    auto *ok = bb->addButton(L("Übernehmen", "Use it"), QDialogButtonBox::AcceptRole);
    ok->setObjectName("primary");
    v->addWidget(bb);
    connect(bb, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    QImage res;
    QString err;
    std::atomic<bool> cancel{false};
    std::thread th;
    bool busy = false, again = false;
    std::function<void()> run = [&] {
        if (busy) {
            again = true;
            return;
        }
        busy = true;
        ok->setEnabled(false);
        if (th.joinable())
            th.join();
        th = std::thread([&, k = sl->value() / 100.0] {
            QString e;
            QImage r = reliefFromPhoto(
                src, k, &e, [&](int p) { QMetaObject::invokeMethod(bar, [&, p] { bar->setValue(p); }, Qt::QueuedConnection); }, &cancel);
            QMetaObject::invokeMethod(
                &d,
                [&, r, e] {
                    busy = false;
                    res = r;
                    err = e;
                    if (!res.isNull())
                        b->setPixmap(QPixmap::fromImage(res.scaled(330, 300, Qt::KeepAspectRatio, Qt::SmoothTransformation)));
                    else
                        t->setText(err);
                    bar->setValue(100);
                    ok->setEnabled(!res.isNull());
                    if (again) {
                        again = false;
                        run();
                    }
                },
                Qt::QueuedConnection);
        });
    };
    connect(sl, &QSlider::valueChanged, &d, [&] { run(); });
    run();
    const bool yes = d.exec() == QDialog::Accepted;
    cancel = true;
    if (th.joinable())
        th.join();
    QCoreApplication::removePostedEvents(&d);
    if (!yes || res.isNull())
        return;
    snapshot();
    for (auto &q : doc)
        if (q.id == id) {
            q.img = res.convertToFormat(QImage::Format_ARGB32);
            q.nat = QRectF(0, 0, res.width(), res.height());
            q.p.invert = false;
            q.p.brightness = q.p.contrast = 0;
            q.p.gamma = 1;
        }
    touch();
    loadProps();
}

// ---- settings ----------------------------------------------------------------
QByteArray MainWindow::millUp() const { return "G21G90G0Z" + QByteArray::number(millOptions().safeZ, 'f', 2); }
void MainWindow::millPrefs() {
    QDialog d(this);
    d.setObjectName("millprefs");
    d.setWindowTitle(L("Carvinator – Einstellungen", "Carvinator – preferences"));
    auto *v = new QVBoxLayout(&d);
    auto group = [&](const QString &t) {
        auto *g = new QGroupBox(t);
        v->addWidget(g);
        return new QFormLayout(g);
    };
    auto *f = group(L("Maschine", "Machine"));
    auto *bw = num(10, 5000, 1, " mm", 10), *bh = num(10, 5000, 1, " mm", 10);
    bw->setObjectName("bedW");
    f->addRow(L("Arbeitsfläche Breite", "Work area width"), bw);
    f->addRow(L("Arbeitsfläche Tiefe", "Work area depth"), bh);
    f->addRow(new QLabel(L("Die Arbeitsfläche gilt für Laser und Fräse gemeinsam.", "The work area is shared by laser and router.")));
    auto *m = group(L("Fräsen", "Milling"));
    auto *sz = num(1, 60, 1, " mm", 1), *th = num(0, 3, 2, " mm", 0.1), *pa = num(0, 1, 2, " mm", 0.01), *su = num(1, 20, 0, " s", 1);
    sz->setObjectName("safeZ");
    sz->setToolTip(L("So hoch fährt der Fräser über dem Werkstück, wenn er nicht fräst. Er muss über alle Klemmen kommen.",
                     "Height above the workpiece while the bit is not cutting. It must clear all clamps."));
    th->setToolTip(L("So tief schneidet der Fräser beim Ausschneiden in die Opferplatte", "How far the bit cuts into the waste board when cutting out"));
    pa->setToolTip(L("Normales Druckerpapier ist etwa 0,1 mm dick", "Ordinary printer paper is about 0.1 mm thick"));
    su->setToolTip(L("Wartezeit nach dem Einschalten, bis die Spindel ihre Drehzahl hat", "Waiting time after switching on until the spindle is up to speed"));
    m->addRow(L("Sichere Höhe", "Safe height"), sz);
    m->addRow(L("Unter das Werkstück", "Below the workpiece"), th);
    m->addRow(L("Dicke des Papiers", "Paper thickness"), pa);
    m->addRow(L("Anlaufzeit der Spindel", "Spindle start-up time"), su);
    auto *rh = new QCheckBox(L("Nach dem Fräsen zum Nullpunkt zurückfahren", "Return to the origin after milling"));
    m->addRow(rh);
    auto *own = new QPushButton(L("Eigene Fräser verwalten …", "Manage own bits …"));
    m->addRow(own);
    connect(own, &QPushButton::clicked, this, &MainWindow::ownTools);
    auto *p = group(L("Programm", "Program"));
    auto *la = new QComboBox, *pf = new QComboBox;
    la->addItem(L("Wie das System", "System default"), "");
    la->addItem("Deutsch", "de");
    la->addItem("English", "en");
    la->setCurrentIndex(qMax(0, la->findData(cfg.value("lang", "").toString())));
    p->addRow(L("Sprache", "Language"), la);
    pf->addItem(L("Automatisch", "Automatic"), "");
    pf->addItem("Wayland", "wayland");
    pf->addItem("X11", "xcb");
    pf->setCurrentIndex(qMax(0, pf->findData(cfg.value("platform", "").toString())));
#ifdef Q_OS_WIN
    pf->setParent(&d);
    pf->hide();
#else
    p->addRow(L("Anzeige (nach Neustart)", "Display (after restart)"), pf);
#endif
    const MillOptions o = millOptions();
    bw->setValue(cv->bed.width());
    bh->setValue(cv->bed.height());
    sz->setValue(o.safeZ);
    th->setValue(o.through);
    pa->setValue(cfg.value("millPaper", 0.1).toDouble());
    su->setValue(o.spinUp);
    rh->setChecked(o.returnHome);
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    auto *def = bb->addButton(L("Standardwerte", "Defaults"), QDialogButtonBox::ResetRole);
    def->setToolTip(L("Setzt die Werte unter „Fräsen“ zurück", "Resets the values under “Milling”"));
    v->addWidget(bb);
    connect(def, &QPushButton::clicked, &d, [=] {
        const MillOptions x;
        sz->setValue(x.safeZ);
        th->setValue(x.through);
        pa->setValue(0.1);
        su->setValue(x.spinUp);
        rh->setChecked(true);
    });
    connect(bb, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    if (!d.exec())
        return;
    setBed({bw->value(), bh->value()});
    cfg.setValue("millSafeZ", sz->value());
    cfg.setValue("millThrough", th->value());
    cfg.setValue("millPaper", pa->value());
    cfg.setValue("millSpinUp", su->value());
    cfg.setValue("millHome", rh->isChecked());
    cfg.setValue("platform", pf->currentData());
    if (la->currentData().toString() != cfg.value("lang", "").toString())
        QTimer::singleShot(0, qApp, [this, c = la->currentData().toString()] { setLanguage(c); });
    millChanged();
}

// ---- own bits ---------------------------------------------------------------
void MainWindow::ownTools() {
    QDialog d(this);
    d.setObjectName("tools");
    d.setWindowTitle(L("Eigene Fräser", "Own bits"));
    auto *v = new QVBoxLayout(&d);
    auto *li = new QListWidget;
    li->setMinimumSize(380, 130);
    v->addWidget(li);
    QVector<Tool> own;
    for (auto &t : millTools())
        if (isOwnTool(t.id))
            own << t;
    auto fill = [&] {
        li->clear();
        for (auto &t : own)
            li->addItem(t.name);
    };
    fill();
    auto *del = new QPushButton(L("Ausgewählten löschen", "Delete selected"));
    v->addWidget(del);
    auto *g = new QGroupBox(L("Neuer Fräser", "New bit"));
    auto *f = new QFormLayout(g);
    auto *ty = new QComboBox;
    ty->addItems({L("Fräser (gerade)", "End mill (flat)"), L("V-Stichel", "V-bit"), L("Kugelfräser", "Ball nose"), L("Bohrer", "Drill")});
    auto *dm = num(0.1, 25, 3, " mm", 0.1), *an = num(5, 160, 1, " °", 5), *ti = num(0, 5, 2, " mm", 0.05);
    dm->setValue(3);
    an->setValue(60);
    ti->setValue(0.1);
    f->addRow(L("Art", "Type"), ty);
    f->addRow(L("Durchmesser", "Diameter"), dm);
    f->addRow(L("Winkel der Spitze", "Tip angle"), an);
    f->addRow(L("Breite der Spitze", "Tip width"), ti);
    auto *add = new QPushButton(L("Hinzufügen", "Add"));
    f->addRow(add);
    v->addWidget(g);
    auto vis = [=](int i) {
        for (QWidget *w : {static_cast<QWidget *>(an), static_cast<QWidget *>(ti)}) {
            w->setVisible(i == 1);
            f->labelForField(w)->setVisible(i == 1);
        }
    };
    vis(0);
    connect(ty, &QComboBox::currentIndexChanged, &d, vis);
    connect(add, &QPushButton::clicked, &d, [&] {
        Tool t;
        t.type = ty->currentIndex();
        t.d = dm->value();
        t.angle = t.type == Tool::V ? an->value() : 0;
        t.tip = t.type == Tool::V ? qMin(ti->value(), t.d) : 0;
        const QLocale q;
        t.name = QStringList{L("Fräser %1 mm", "End mill %1 mm"), L("V-Stichel %2°, Ø %1 mm, Spitze %3 mm", "V-bit %2°, Ø %1 mm, tip %3 mm"), L("Kugelfräser %1 mm", "Ball nose %1 mm"), L("Bohrer %1 mm", "Drill %1 mm")}[t.type]
                     .replace("%1", q.toString(t.d, 'g', 5)).replace("%2", q.toString(t.angle, 'g', 4)).replace("%3", q.toString(t.tip, 'g', 3)) + L(" (eigener)", " (own)");
        t.id = "own" + QString::number(QDateTime::currentMSecsSinceEpoch(), 36);
        own << t;
        fill();
    });
    connect(del, &QPushButton::clicked, &d, [&] {
        if (int i = li->currentRow(); i >= 0) {
            own.removeAt(i);
            fill();
        }
    });
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    v->addWidget(bb);
    connect(bb, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    if (!d.exec())
        return;
    saveOwnTools(own);
    loadProps();
}

// ---- circuit boards ---------------------------------------------------------
// All layers of one board are read together and keep their common position
void MainWindow::openBoard(const QStringList &files) {
    Doc top, bot, rest;
    QString warn;
    bool two = false;
    for (auto &f : files) {
        Doc d;
        QString err;
        bool b = false;
        if (!importBoard(f, &d, &err, &warn, &b)) {
            QMessageBox::warning(this, "Gravinator", QFileInfo(f).fileName() + ":\n" + err);
            continue;
        }
        for (auto &o : d)
            (o.pcb != 1 ? rest : b ? bot : top) << o;
    }
    two = !top.isEmpty() && !bot.isEmpty();
    const bool mirror = top.isEmpty() && !bot.isEmpty();
    Doc all = (mirror ? bot : top) + rest;
    if (all.isEmpty())
        return;
    if (mirror)
        for (auto &o : all) { // seen from below
            o.cx = -o.cx;
            o.fx = !o.fx;
        }
    QRectF b = docBounds(all);
    for (auto &o : all) {
        o.cx += 5 - b.left();
        o.cy += 5 - b.top();
    }
    if (mill) {
        millMat->setCurrentIndex(millMat->findData("pcb"));
        cfg.setValue("millMat", "pcb");
        sT->setValue(1.6);
        if (doc.isEmpty()) {
            sW->setValue(std::ceil(b.width() + 10));
            sH->setValue(std::ceil(b.height() + 10));
        }
    }
    addObjects(all, false);
    if (two)
        warn += L("Beide Kupferseiten gefunden: Geladen ist die Oberseite. Für die Unterseite ein neues Projekt anlegen und nur diese Seite mit Umriss und Bohrdatei importieren.\n",
                  "Both copper sides found: the top side is loaded. For the bottom side start a new project and import only that side with outline and drill file.\n");
    if (mirror)
        warn += L("Die Unterseite wurde gespiegelt, damit sie beim Fräsen von unten richtig herum ist.\n", "The bottom side was mirrored so that it is right when milled from below.\n");
    if (!warn.isEmpty())
        QMessageBox::information(this, "Gravinator", warn.trimmed());
}

void MainWindow::millGuide() {
    QMessageBox m(this);
    m.setObjectName("guide");
    m.setWindowTitle(L("Carvinator – Kurzanleitung", "Carvinator – quick guide"));
    m.setTextFormat(Qt::RichText);
    m.setText(L("<h3>Carvinator</h3><p><b>Zuerst den Stecker des Lasers abziehen</b> und die Spindel anschließen. Beide hängen am selben Ausgang.</p>"
                "<ol><li><b>Werkstück:</b> Material, Größe und Dicke eintragen.</li>"
                "<li><b>Was soll gefräst werden?</b> Text, Form oder Datei einfügen, anklicken und die Art wählen. Fräser und Tempo schlägt das Programm vor.</li>"
                "<li><b>Nullpunkt:</b> Fräser über die vordere linke Ecke fahren und setzen.</li>"
                "<li><b>Fräsen starten:</b> Das Programm sagt, welcher Fräser hineinkommt, und hilft beim Einstellen der Höhe mit einem Blatt Papier.</li></ol>"
                "<p>Beim ersten Mal am besten mit Schaumstoff oder weichem Holz üben und die Hand am <b>Stopp</b> (F8) lassen. Schutzbrille tragen, nie "
                "in die laufende Spindel fassen und die Maschine nicht allein lassen.</p>",
                "<h3>Carvinator</h3><p><b>First unplug the laser</b> and connect the spindle. Both use the same output.</p>"
                "<ol><li><b>Workpiece:</b> enter material, size and thickness.</li>"
                "<li><b>What should be milled?</b> Insert text, a shape or a file, click it and choose the kind of work. The program suggests bit and speed.</li>"
                "<li><b>Zero point:</b> move the bit above the front left corner and set it.</li>"
                "<li><b>Start milling:</b> the program tells you which bit to insert and helps you set the height with a sheet of paper.</li></ol>"
                "<p>For the first time practise with foam or soft wood and keep a hand on <b>Stop</b> (F8). Wear safety glasses, never reach into the "
                "running spindle and do not leave the machine alone.</p>"));
    m.exec();
}
