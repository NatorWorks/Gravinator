// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Sascha Pape
#include "mainwindow.h"
#include "dialogs.h"
#include "import.h"
#include "serial.h"
#include "update.h"
#include <QtWidgets>
#ifdef Q_OS_WIN
#include <windows.h>
#endif

static QDoubleSpinBox *dsp(double lo, double hi, int dec, const QString &suf, double step = 1) {
    auto *s = new QDoubleSpinBox;
    s->setRange(lo, hi);
    s->setDecimals(dec);
    s->setSuffix(suf);
    s->setSingleStep(step);
    s->setKeyboardTracking(false);
    s->setMinimumWidth(70);
    return s;
}
static QSlider *sld(int lo, int hi, int v) {
    auto *s = new QSlider(Qt::Horizontal);
    s->setRange(lo, hi);
    s->setValue(v);
    return s;
}
static QPushButton *btn(const QString &t, const QString &tip = {}) {
    auto *b = new QPushButton(t);
    if (!tip.isEmpty())
        b->setToolTip(tip);
    return b;
}
static QString hms(double s) {
    int t = int(std::lround(s));
    return t >= 3600 ? QString("%1:%2:%3 h").arg(t / 3600).arg(t / 60 % 60, 2, 10, QChar('0')).arg(t % 60, 2, 10, QChar('0'))
                     : QString("%1:%2 min").arg(t / 60).arg(t % 60, 2, 10, QChar('0'));
}

MainWindow::MainWindow() {
    setWindowTitle("Gravinator");
    setWindowIcon(QIcon(":/icon.svg"));
    qRegisterMetaType<MachineStatus>();
    qRegisterMetaType<GrblSettings>();
    cfg.setValue("startMode", 0); // every session starts with "as drawn", so what you see is what you get
    mill = cfg.value("millMode").toBool();
    mc.setMill(mill);
    buildUi();
    const QSize scr = QGuiApplication::primaryScreen()->availableSize();
    resize(qMin(1320, scr.width()), qMin(860, scr.height() - 40)); // room for the title bar
    firstStart = !restoreGeometry(cfg.value("geo").toByteArray());
    // a moment after the start, so that it never delays the program
    QTimer::singleShot(3000, this, [this] {
        if (!cfg.value("updateCheck", true).toBool() || Updater::repo().isEmpty())
            return;
        auto *u = new Updater(this);
        connect(u, &Updater::failed, u, &QObject::deleteLater); // no message: working offline is fine
        connect(u, &Updater::found, this, [this, u](const Release &r) {
            u->deleteLater();
            if (Updater::newer(r.version, OE_VERSION) && cfg.value("updateSkip").toString() != r.version)
                offerUpdate(r);
        });
        u->check();
    });
    // If the window loses the focus while a jog button is held, the release may never arrive: stop the head
    connect(qApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState a) {
        if (a != Qt::ApplicationActive && jogHeld) {
            jogHeld = false;
            mc.cancelJog();
        }
    });
}

// never disturbs: waits until no engraving runs, the focus light is off and no other window is open
void MainWindow::offerUpdate(const Release &r) {
    if (mc.jobActive() || jogHeld || bFocus->isChecked() || QApplication::activeModalWidget() || QApplication::activePopupWidget()) {
        QTimer::singleShot(20000, this, [this, r] { offerUpdate(r); });
        return;
    }
    updateDialog(this, &r);
}

void MainWindow::setLanguage(const QString &lang) {
    if (mc.jobActive()) {
        statusBar()->showMessage(L("Die Sprache lässt sich erst nach der Gravur umschalten.",
                                   "The language can be changed after the engraving has finished."),
                                 6000);
        return;
    }
    cfg.setValue("lang", lang);
    bool before = g_english;
    applyLanguage(lang);
    if (before == g_english)
        return;
    rebuild();
    statusBar()->showMessage(L("Sprache: Deutsch", "Language: English"), 4000);
}
void MainWindow::rebuild() {
    // Build all controls anew in the other language. Drawing, undo steps and laser connection belong to the window and stay.
    if (startBox->isVisibleTo(startBox->parentWidget()))
        cfg.setValue("startMode", startBox->currentIndex());
    cfg.setValue("frameBeam", frameBeam->isChecked());
    cfg.setValue("baud", baud());
    const QSet<int> sel = cv->sel;
    const QString portWas = portName(), log = con_->toPlainText();
    const bool console = dock->isVisible();
    setUpdatesEnabled(false);
    disconnect(&mc, nullptr, this, nullptr);
    for (auto *t : findChildren<QTimer *>(QString(), Qt::FindDirectChildrenOnly))
        delete t;
    for (auto *t : findChildren<QToolBar *>(QString(), Qt::FindDirectChildrenOnly))
        delete t;
    delete dock;
    delete menuBar();
    delete takeCentralWidget();
    for (auto *a : findChildren<QAction *>(QString(), Qt::FindDirectChildrenOnly))
        delete a;
    buildUi();
    int i = port->findData(portWas);
    if (i >= 0)
        port->setCurrentIndex(i);
    else
        port->setEditText(portWas);
    con_->setPlainText(log);
    dock->setVisible(console);
    cv->sel = sel;
    refreshList();
    loadProps();
    aUndo->setEnabled(!undoSt.isEmpty());
    aRedo->setEnabled(!redoSt.isEmpty());
    if (mc.isOpen())
        bConn->setText(L("Trennen", "Disconnect"));
    else if (mc.isRunning())
        bConn->setText(L("Abbrechen", "Cancel"));
    setFocusUi(mc.focusOn());
    setUpdatesEnabled(true);
}

void MainWindow::buildUi() {
    setLocale(QLocale()); // decimal comma or point in all number fields
    cv = new Canvas;
    cv->doc = &doc;
    cv->bed = {cfg.value("bedW", 300).toDouble(), cfg.value("bedH", 300).toDouble()};
    simBar = new QWidget;
    {
        auto *box = new QVBoxLayout(simBar);
        box->setContentsMargins(10, 4, 10, 4);
        lMill = new QLabel; // bits, duration and notes of the milling job
        lMill->setWordWrap(true);
        lMill->setVisible(mill);
        box->addWidget(lMill);
        auto *h = new QHBoxLayout;
        box->addLayout(h);
        simL = new QLabel;
        simS = sld(0, 1, 1);
        if (!mill)
            h->addWidget(new QLabel(L("Ablauf", "Progress")));
        h->addWidget(simS, 1);
        if (mill) {
            auto *ways = new QCheckBox(L("Fräswege zeigen", "Show tool paths"));
            ways->setObjectName("ways");
            connect(ways, &QCheckBox::toggled, this, [this](bool on) {
                cv->showWays = on;
                simS->setVisible(on);
                cv->update();
            });
            h->addWidget(ways);
            simS->hide();
        }
        h->addWidget(simL);
    }
    simBar->hide();
    if (mill)
        cv->stock = millOptions().stock;
    auto *mid = new QWidget;
    {
        auto *v = new QVBoxLayout(mid);
        v->setContentsMargins(0, 0, 0, 0);
        v->setSpacing(0);
        v->addWidget(cv, 1);
        v->addWidget(simBar);
    }
    auto *left = buildLeft(), *right = buildRight();
    left->setFixedWidth(336);
    right->setFixedWidth(338);
    auto *c = new QWidget;
    {
        auto *h = new QHBoxLayout(c);
        h->setContentsMargins(0, 0, 0, 0);
        h->setSpacing(0);
        h->addWidget(left);
        h->addWidget(mid, 1);
        h->addWidget(right);
    }
    setCentralWidget(c);
    buildConsole();
    buildMenus();
    connect(cv, &Canvas::selected, this, [this] {
        refreshList();
        loadProps();
    });
    connect(cv, &Canvas::aboutToChange, this, [this] { snapshot(); });
    connect(cv, &Canvas::live, this, [this] { loadProps(); });
    connect(cv, &Canvas::changed, this, [this] {
        touch();
        loadProps();
    });
    connect(cv, &Canvas::editText, this, [this] { addText(true); });
    connect(cv, &Canvas::filesDropped, this, &MainWindow::openFiles);
    connect(cv, &Canvas::contextMenu, this, [this](QPoint g, QPointF mm) {
        QMenu m;
        auto *a = m.addAction(
            (mill ? L("Fräse hierher bewegen (%1 / %2)", "Move router here (%1 / %2)") : L("Laser hierher bewegen (%1 / %2)", "Move laser here (%1 / %2)")).arg(mm.x(), 0, 'f', 1).arg(mm.y(), 0, 'f', 1));
        a->setEnabled(mc.isOpen() && st.base() == "Idle" && !mc.jobActive());
        connect(a, &QAction::triggered, this, [this, mm] {
            if (mill && !millLift())
                return;
            mc.command("G90G0X" + QByteArray::number(mm.x(), 'f', 3) + "Y" + QByteArray::number(mm.y(), 'f', 3));
        });
        if (!cv->sel.isEmpty()) {
            m.addSeparator();
            m.addAction(L("Duplizieren", "Duplicate"), this, &MainWindow::duplicate);
            m.addAction(L("An den Nullpunkt", "To the origin"), this, [this] { arrange(4); });
            m.addAction(L("Früher gravieren", "Engrave earlier"), this, [this] { arrange(5); });
            m.addAction(L("Später gravieren", "Engrave later"), this, [this] { arrange(6); });
            m.addAction(L("Löschen", "Delete"), this, &MainWindow::removeSel);
        }
        m.exec(g);
    });
    connect(simS, &QSlider::valueChanged, this, [this](int v) {
        if (!cv->preview)
            return;
        cv->previewUpTo = v >= prev.moves.size() ? -1 : v;
        if (v > 0 && v <= prev.moves.size()) {
            auto &m = prev.moves[v - 1];
            simL->setText(QString("%1 / %2   X %3  Y %4  %5")
                              .arg(v)
                              .arg(prev.moves.size())
                              .arg(m.x, 0, 'f', 2)
                              .arg(m.y, 0, 'f', 2)
                              .arg(m.s < 0 ? L("Eilgang", "rapid") : QString("%1 %").arg(m.s, 0, 'f', 1)));
        }
        cv->update();
    });

    connect(&mc, &Machine::opened, this, [this](QString v) {
        grblVersion = v;
        zeroXY = zeroZ = zeroRestored = false; // connecting restarts the controller, it no longer knows where it stands
        zeroPending = true;
        bConn->setText(L("Trennen", "Disconnect"));
        statusBar()->showMessage(L("Verbunden mit GRBL %1", "Connected to GRBL %1").arg(v), 6000);
        updateState();
    });
    connect(&mc, &Machine::closed, this, [this](QString why) {
        grblVersion.clear();
        st = {};
        cv->headOn = false;
        cv->update();
        bConn->setText(L("Verbinden", "Connect"));
        updateState();
        if (!why.isEmpty() && !wantClose) {
            statusBar()->showMessage(why);
            QMessageBox::warning(this, "Gravinator", why);
        }
    });
    connect(&mc, &Machine::info, this, [this](QString t) { statusBar()->showMessage(t, 6000); });
    connect(&mc, &Machine::settingsRead, this, [this](GrblSettings s) {
        grbl = s;
        double w = gs(s, 130, 0), h = gs(s, 131, 0);
        restoreLaserMode();
        // the size in the controller counts at first and whenever it was changed there, not on every connect
        const QSizeF seen = cfg.value("bedSeen").toSizeF(), now(w, h);
        const bool fresh = seen.isValid() ? seen != now : !cfg.value("bedUser").toBool();
        cfg.setValue("bedSeen", now);
        if (fresh && w > 5 && h > 5 && QSizeF(w, h) != cv->bed) {
            cv->bed = {w, h};
            cfg.setValue("bedW", w);
            cfg.setValue("bedH", h);
            syncStock();
            cv->fit();
        }
        lFocusV->setText(QString("%1 %").arg(QLocale().toString(focusPercent(), 'f', 1)));
    });
    connect(&mc, &Machine::statusChanged, this, [this](MachineStatus s) {
        bool ch = s.state != st.state;
        st = s;
        cv->head = {s.wx, s.wy};
        cv->headOn = true;
        cv->beam = mc.focusOn() || (!mill && s.base() == "Run" && s.spindle > 0);
        cv->update();
        lPos->setText(
            QString("X %1  Y %2  Z %3")
                .arg(QLocale().toString(s.wx, 'f', 3), QLocale().toString(s.wy, 'f', 3), QLocale().toString(s.wz, 'f', 3)));
        keepPosition(s);
        if (ch)
            updateState();
    });
    connect(&mc, &Machine::rx, this, [this](QString l) {
        if (l != "ok")
            con_->appendPlainText(l);
    });
    connect(&mc, &Machine::tx, this, [this](QString l) { con_->appendPlainText("> " + l); });
    connect(&mc, &Machine::focusChanged, this, [this](bool on) { setFocusUi(on); });
    connect(&mc, &Machine::alarm, this, [this](int n) {
        static const QMap<int, const char *> de{
            {1, "Ein Endschalter wurde ausgelöst. Position ist verloren, bitte neu referenzieren."},
            {2, "Ziel liegt außerhalb des Arbeitsbereichs."},
            {3, "Reset während der Bewegung. Die Position ist möglicherweise ungenau."},
            {6, "Referenzfahrt abgebrochen."},
            {8, "Referenzfahrt: Endschalter blieb ausgelöst."},
            {9, "Referenzfahrt: kein Endschalter gefunden."}};
        static const QMap<int, const char *> en{{1, "A limit switch was triggered. Position lost, please home again."},
                                                {2, "Target is outside the work area."},
                                                {3, "Reset while moving. The position may be off."},
                                                {6, "Homing aborted."},
                                                {8, "Homing: limit switch stayed active."},
                                                {9, "Homing: no limit switch found."}};
        zeroXY = zeroZ = false;
        con_->appendPlainText(QString("ALARM %1").arg(n));
        statusBar()->showMessage(QString("Alarm %1: ").arg(n) + QString::fromUtf8((g_english ? en : de).value(n, "")), 15000);
        updateState();
    });
    connect(&mc, &Machine::progress, this, [this](int d, int t) {
        bar->setMaximum(qMax(1, t));
        bar->setValue(d);
    });
    connect(&mc, &Machine::jobDone, this, [this](bool ok, QString m) {
        keepAwake(false);
        tick->stop();
        double s = (QDateTime::currentMSecsSinceEpoch() - jobStart) / 1000.0;
        paused = false;
        ovP->setValue(100);
        ovS->setValue(100);
        updateState();
        lTime->setText(ok ? L("Fertig nach %1", "Finished after %1").arg(hms(s)) : m);
        if (!ok)
            statusBar()->showMessage(m, 20000);
        else {
            statusBar()->showMessage(L("Auftrag fertig", "Job finished"), 10000);
            QApplication::beep();
        }
        QApplication::alert(this);
        if (millRun)
            QTimer::singleShot(0, this, [this, ok] { millDone(ok); });
    });
    tick = new QTimer(this);
    tick->setInterval(500);
    connect(tick, &QTimer::timeout, this, [this] {
        double s = (QDateTime::currentMSecsSinceEpoch() - jobStart) / 1000.0;
        lTime->setText(L("Läuft seit %1 · geschätzt %2", "Running for %1 · estimated %2").arg(hms(s), hms(jobSecs)));
    });
    auto *ft = new QTimer(this);
    ft->start(1000);
    connect(ft, &QTimer::timeout, this, [this] {
        if (mc.focusOn() && focusLeft > 0) {
            --focusLeft;
            bFocus->setText(L("Fokuslicht ausschalten  (%1 s)", "Switch focus light off  (%1 s)").arg(focusLeft));
        }
        if (!mc.isRunning() && !port->view()->isVisible())
            refreshPorts();
    });
    refreshPorts();
    refreshList();
    loadProps();
    updateState();
}

QWidget *MainWindow::buildLeft() {
    auto *w = new QWidget;
    auto *v = new QVBoxLayout(w);
    v->setContentsMargins(10, 10, 10, 10);
    v->setSpacing(10);
    list = new QListWidget;
    list->setSelectionMode(QAbstractItemView::ExtendedSelection);
    list->setMinimumHeight(84);
    list->setMaximumHeight(130);
    buildMillLeft(v);
    gStock->setVisible(mill);
    v->addWidget(new QLabel("<b>" + (mill ? L("Objekte", "Objects") : L("Objekte – Gravur von oben nach unten", "Objects – engraved top to bottom")) +
                            "</b>"));
    if (mill)
        list->setMaximumHeight(84);
    v->addWidget(list);
    connect(list, &QListWidget::itemSelectionChanged, this, [this] {
        if (loading)
            return;
        cv->sel.clear();
        for (auto *i : list->selectedItems())
            cv->sel << i->data(Qt::UserRole).toInt();
        loadProps();
        cv->update();
    });
    connect(list, &QListWidget::itemChanged, this, [this](QListWidgetItem *i) {
        if (loading)
            return;
        for (auto &o : doc)
            if (o.id == i->data(Qt::UserRole).toInt()) {
                bool on = i->checkState() == Qt::Checked;
                if (on == o.on && o.name == i->text())
                    return;
                snapshot();
                o.on = on;
                o.name = i->text();
            }
        touch();
    });
    connect(list, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem *) {
        if (auto *o = current(); o && o->isText)
            addText(true);
    });
    gGeo = new QGroupBox(L("Lage und Größe (mm)", "Position and size (mm)"));
    {
        auto *g = new QGridLayout(gGeo);
        X = dsp(-5000, 5000, 3, "");
        Y = dsp(-5000, 5000, 3, "");
        W = dsp(0.01, 5000, 3, "");
        H = dsp(0.01, 5000, 3, "");
        R = dsp(-360, 360, 2, " °");
        lockAsp = new QCheckBox(L("Seitenverhältnis", "Keep ratio"));
        lockAsp->setChecked(true);
        int r = 0;
        auto a = [&](const char *l, QWidget *x, const char *l2, QWidget *y) {
            g->addWidget(new QLabel(l), r, 0);
            g->addWidget(x, r, 1);
            g->addWidget(new QLabel(l2), r, 2);
            g->addWidget(y, r++, 3);
        };
        a("X", X, "Y", Y);
        a("B", W, "H", H);
        g->addWidget(new QLabel("∠"), r, 0);
        g->addWidget(R, r, 1);
        g->addWidget(lockAsp, r, 2, 1, 2);
        g->setColumnStretch(1, 1);
        g->setColumnStretch(3, 1);
        if (g_english)
            static_cast<QLabel *>(g->itemAtPosition(1, 0)->widget())->setText("W");
    }
    buildMillObj(v);
    gMill->setVisible(mill);
    bText = btn(L("Text bearbeiten …", "Edit text …"));
    connect(bText, &QPushButton::clicked, this, [this] { addText(true); });
    if (mill)
        v->addWidget(bText);
    v->addWidget(gGeo);
    gLaser = new QGroupBox(L("Laser für dieses Objekt", "Laser for this object"));
    {
        auto *g = new QGridLayout(gLaser);
        g->setColumnStretch(1, 1);
        int r = 0;
        op = new QComboBox;
        op->addItems(
            {L("Linie / Schneiden", "Line / cut"), L("Fläche füllen", "Fill area"), L("Füllen + Umriss", "Fill + outline")});
        pw = dsp(0, 100, 1, " %");
        pwS = sld(0, 1000, 200);
        spd = dsp(1, 60000, 0, " mm/min", 100);
        passes = new QSpinBox;
        passes->setRange(1, 999);
        passes->setKeyboardTracking(false);
        lpmm = dsp(0.2, 50, 2, L(" Linien/mm", " lines/mm"));
        ang = dsp(-180, 180, 1, " °", 5);
        cross = new QCheckBox(L("Kreuzweise", "Crosshatch"));
        bidir = new QCheckBox(L("Hin und zurück", "Both directions"));
        dyn = new QCheckBox(L("Leistung ans Tempo anpassen (M4)", "Scale power with speed (M4)"));
        dyn->setToolTip(
            L("Verhindert dunkle Ecken beim Bremsen und Beschleunigen", "Avoids dark corners while braking and accelerating"));
        air = new QCheckBox(L("Luftdüse (M8)", "Air assist (M8)"));
        auto a = [&](QLabel *l, QWidget *x) {
            g->addWidget(l, r, 0);
            g->addWidget(x, r++, 1);
        };
        a(lOp = new QLabel(L("Art", "Mode")), op);
        auto *pl = new QLabel("<b>" + L("Laserstärke", "Laser power") + "</b>");
        a(pl, pw);
        g->addWidget(pwS, r++, 0, 1, 2);
        a(lSpd = new QLabel(L("Tempo", "Speed")), spd);
        a(new QLabel(L("Durchgänge", "Passes")), passes);
        a(lLp = new QLabel(L("Auflösung", "Resolution")), lpmm);
        a(lAng = new QLabel(L("Winkel", "Angle")), ang);
        {
            auto *h = new QHBoxLayout;
            h->addWidget(bidir);
            h->addWidget(cross);
            h->addStretch();
            g->addLayout(h, r++, 0, 1, 2);
        }
        g->addWidget(dyn, r++, 0, 1, 2);
        g->addWidget(air, r++, 0, 1, 2);
        mat = new QComboBox;
        auto *ms = btn(L("Merken", "Save")), *md = btn("✕", L("Material löschen", "Delete material"));
        md->setFixedWidth(30);
        auto *h = new QHBoxLayout;
        h->addWidget(mat, 1);
        h->addWidget(ms);
        h->addWidget(md);
        g->addLayout(h, r++, 0, 1, 2);
        connect(ms, &QPushButton::clicked, this, [this] { materials(1); });
        connect(md, &QPushButton::clicked, this, [this] { materials(2); });
        connect(mat, &QComboBox::activated, this, [this](int i) {
            if (i > 0)
                materials(3);
        });
        materials(0);
    }
    v->addWidget(gLaser);
    gLaser->setVisible(!mill);
    gImg = new QGroupBox(L("Bild", "Image"));
    {
        auto *g = new QGridLayout(gImg);
        g->setColumnStretch(1, 1);
        int r = 0;
        imgMode = new QComboBox;
        imgMode->addItems({L("Graustufen", "Grayscale"), L("Schwarz/Weiß", "Black/white"),
                           L("Punkte (Floyd-Steinberg)", "Dots (Floyd-Steinberg)"), L("Punkte (Atkinson)", "Dots (Atkinson)"),
                           L("Raster (geordnet)", "Ordered pattern")});
        bri = sld(-100, 100, 0);
        con = sld(-100, 100, 0);
        gam = sld(20, 300, 100);
        thr = sld(1, 255, 128);
        pmin = dsp(0, 100, 1, " %");
        inv = new QCheckBox(L("Umkehren (negativ)", "Invert (negative)"));
        auto a = [&](QLabel *l, QWidget *x) {
            g->addWidget(l, r, 0);
            g->addWidget(x, r++, 1);
        };
        a(new QLabel(L("Art", "Mode")), imgMode);
        a(new QLabel(L("Helligkeit", "Brightness")), bri);
        a(new QLabel(L("Kontrast", "Contrast")), con);
        a(new QLabel("Gamma"), gam);
        a(lThr = new QLabel(L("Schwelle", "Threshold")), thr);
        a(lPmin = new QLabel(L("Mindeststärke", "Min. power")), pmin);
        g->addWidget(inv, r++, 0, 1, 2);
        bTrace = btn(L("Umriss erzeugen", "Trace outline"), L("Macht aus den Kanten des Bildes Linien, die der Laser nachfährt",
                                                              "Turns the edges of the image into lines the laser follows"));
        g->addWidget(bTrace, r, 0, 1, 2);
        connect(bTrace, &QPushButton::clicked, this, &MainWindow::traceSel);
    }
    v->addWidget(gImg);
    if (!mill)
        v->addWidget(bText);
    v->addStretch();
    connect(pwS, &QSlider::valueChanged, this, [this](int x) {
        if (!loading)
            pw->setValue(x / 10.0);
    });
    for (auto *s : {X, Y, W, H, R, pw, spd, lpmm, ang, pmin})
        connect(s, &QDoubleSpinBox::valueChanged, this, [this, s] { applyProps(s); });
    connect(passes, &QSpinBox::valueChanged, this, [this] { applyProps(passes); });
    for (auto *s : {op, imgMode})
        connect(s, &QComboBox::activated, this, [this, s] { applyProps(s); });
    for (auto *s : {cross, bidir, dyn, air, inv})
        connect(s, &QCheckBox::toggled, this, [this, s] { applyProps(s); });
    for (auto *s : {bri, con, gam, thr})
        connect(s, &QSlider::valueChanged, this, [this, s] { applyProps(s); });
    for (auto *c : w->findChildren<QComboBox *>()) {
        c->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        c->setMinimumContentsLength(8);
    }
    auto *sc = new QScrollArea;
    sc->setWidget(w);
    sc->setWidgetResizable(true);
    sc->setFrameShape(QFrame::NoFrame);
    sc->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    return sc;
}

QWidget *MainWindow::buildRight() {
    auto *w = new QWidget;
    auto *v = new QVBoxLayout(w);
    v->setContentsMargins(10, 10, 10, 10);
    v->setSpacing(10);
    {
        auto *g = new QGridLayout;
        port = new QComboBox;
        port->setEditable(true);
        port->setInsertPolicy(QComboBox::NoInsert);
        port->lineEdit()->setPlaceholderText(L("Anschluss oder IP:Port", "Port or IP:port"));
        port->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        baudBox = new QComboBox;
        baudBox->addItem(L("Automatisch", "Automatic"), 0);
        for (int b : {115200, 9600, 19200, 38400, 57600, 230400, 250000, 460800, 500000, 921600, 1000000})
            baudBox->addItem(QString::number(b), b);
        baudBox->setCurrentIndex(qMax(0, baudBox->findData(cfg.value("baud", 0))));
        bConn = btn(L("Verbinden", "Connect"));
        bConn->setObjectName("primary");
        connect(bConn, &QPushButton::clicked, this, &MainWindow::connectLaser);
        g->addWidget(port, 0, 0, 1, 2);
        g->addWidget(baudBox, 1, 0);
        g->addWidget(bConn, 1, 1);
        g->setColumnStretch(0, 1);
        g->setColumnStretch(1, 1);
        v->addLayout(g);
    }
    {
        auto *f = new QFrame;
        f->setObjectName("card");
        auto *l = new QVBoxLayout(f);
        l->setContentsMargins(12, 8, 12, 8);
        l->setSpacing(2);
        lState = new QLabel;
        lState->setObjectName("state");
        lPos = new QLabel("X –  Y –  Z –");
        lPos->setObjectName("pos");
        l->addWidget(lState);
        l->addWidget(lPos);
        v->addWidget(f);
    }
    gFocus = new QGroupBox(L("Fokus einstellen", "Focus"));
    {
        auto *l = new QVBoxLayout(gFocus);
        bFocus = btn(L("Fokuslicht einschalten", "Switch focus light on"),
                     L("Schaltet den Laser mit einem Klick ganz schwach ein, damit du den Punkt scharf stellen kannst",
                       "Switches the laser on very weakly with one click so you can focus the dot"));
        bFocus->setObjectName("focus");
        bFocus->setCheckable(true);
        bFocus->setMinimumHeight(44);
        l->addWidget(bFocus);
        auto *h = new QHBoxLayout;
        focusS = sld(2, 100, qBound(2, cfg.value("focusPct10", 10).toInt(), 100));
        lFocusV = new QLabel;
        lFocusV->setMinimumWidth(44);
        lFocusV->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        h->addWidget(new QLabel(L("Stärke", "Power")));
        h->addWidget(focusS, 1);
        h->addWidget(lFocusV);
        l->addLayout(h);
        lFocusV->setText(QString("%1 %").arg(QLocale().toString(focusS->value() / 10.0, 'f', 1)));
        connect(bFocus, &QPushButton::clicked, this, [this](bool on) {
            focusLeft = cfg.value("focusSec", 120).toInt();
            mc.focus(on, focusPercent(), focusLeft);
            if (on)
                QTimer::singleShot(600, this, [this] { setFocusUi(mc.focusOn()); });
        });
        connect(focusS, &QSlider::valueChanged, this, [this](int x) {
            cfg.setValue("focusPct10", x);
            lFocusV->setText(QString("%1 %").arg(QLocale().toString(x / 10.0, 'f', 1)));
            if (mc.focusOn()) {
                focusLeft = cfg.value("focusSec", 120).toInt();
                mc.focus(true, focusPercent(), focusLeft);
            }
        });
    }
    v->addWidget(gFocus);
    gFocus->setVisible(!mill);
    gJog = new QGroupBox(mill ? L("Fräse bewegen", "Move router") : L("Laser bewegen", "Move laser"));
    {
        auto *l = new QVBoxLayout(gJog);
        auto *g = new QGridLayout;
        g->setSpacing(4);
        const char *t[3][3] = {{"↖", "↑", "↗"}, {"←", "⌂", "→"}, {"↙", "↓", "↘"}};
        for (int r = 0; r < 3; ++r)
            for (int c = 0; c < 3; ++c) {
                auto *b = btn(t[r][c]);
                b->setObjectName("jog");
                b->setFixedSize(44, 34);
                g->addWidget(b, r, c);
                if (r == 1 && c == 1) {
                    b->setToolTip(L("Zum Nullpunkt fahren", "Go to the origin"));
                    connect(b, &QPushButton::clicked, this, [this] {
                        if (!mill || millLift())
                            mc.command("G90G0X0Y0");
                    });
                } else {
                    int dx = c - 1, dy = 1 - r;
                    connect(b, &QPushButton::pressed, this, [=, this] { jog(dx, dy, true); });
                    connect(b, &QPushButton::released, this, [=, this] { jog(dx, dy, false); });
                }
            }
        auto *side = new QVBoxLayout;
        stepBox = new QComboBox;
        for (double s : {0.05, 0.1, 0.5, 1., 5., 10., 50.})
            stepBox->addItem(QString("%1 mm").arg(s), s);
        stepBox->addItem(L("solange gedrückt", "while pressed"), 0);
        stepBox->setCurrentIndex(cfg.value("jogStep", 5).toInt());
        jogF = dsp(10, 30000, 0, " mm/min", 100);
        jogF->setValue(cfg.value("jogF", 1500).toDouble());
        auto *z =
            btn(L("Nullpunkt hier", "Set origin here"), L("Legt die linke untere Ecke des Werkstücks auf die aktuelle Position",
                                                          "Puts the lower left corner of the workpiece at the current position"));
        connect(z, &QPushButton::clicked, this, [this] {
            setZeroHere();
        });
        z->setVisible(!mill); // step 3 has it
        side->addWidget(stepBox);
        side->addWidget(jogF);
        side->addWidget(z);
        auto *h = new QHBoxLayout;
        h->addLayout(g);
        h->addLayout(side, 1);
        l->addLayout(h);
        auto *zg = new QGridLayout;
        auto *up = btn(L("▲ Z auf", "▲ Z up"), L("Z-Achse nach oben (Strg+Bild auf). Das Fokuslicht bleibt dabei an.",
                                                 "Move the Z axis up (Ctrl+PgUp). The focus light stays on."));
        auto *dn = btn(L("▼ Z ab", "▼ Z down"), L("Z-Achse nach unten (Strg+Bild ab). Das Fokuslicht bleibt dabei an.",
                                                  "Move the Z axis down (Ctrl+PgDown). The focus light stays on."));
        auto *z0 = btn(L("Z = 0 hier", "Z = 0 here"),
                       L("Setzt nur die Z-Anzeige an dieser Höhe auf null", "Sets only the Z reading to zero at this height"));
        for (auto [b, d] : {std::pair{up, 1}, std::pair{dn, -1}}) {
            connect(b, &QPushButton::pressed, this, [this, d = d] { jogZ(d, true); });
            connect(b, &QPushButton::released, this, [this, d = d] { jogZ(d, false); });
        }
        connect(z0, &QPushButton::clicked, this, [this] { mc.command("G10L20P1Z0"); });
        z0->setVisible(!mill); // step 3 does it with the paper
        stepZ = new QComboBox;
        for (double x : {0.01, 0.05, 0.1, 0.5, 1., 5., 10.})
            stepZ->addItem(QLocale().toString(x) + " mm", x);
        stepZ->addItem(L("solange gedrückt", "while pressed"), 0);
        stepZ->setCurrentIndex(cfg.value("jogStepZ", 2).toInt());
        jogFz = dsp(1, 5000, 0, " mm/min", 50);
        jogFz->setValue(cfg.value("jogFz", 200).toDouble());
        zg->addWidget(up, 0, 0, 1, 2);
        zg->addWidget(dn, 0, 2, 1, 2);
        zg->addWidget(z0, 0, 4, 1, 2);
        zg->addWidget(stepZ, 1, 0, 1, 3);
        zg->addWidget(jogFz, 1, 3, 1, 3);
        for (int i = 0; i < 6; ++i)
            zg->setColumnStretch(i, 1);
        l->addLayout(zg);
        auto *h2 = new QHBoxLayout;
        bHome = btn(L("Referenzfahrt", "Home"), L("Fährt auf die Endschalter ($H)", "Moves to the limit switches ($H)"));
        bUnlock = btn(L("Entsperren", "Unlock"));
        connect(bHome, &QPushButton::clicked, this, [this] { mc.command("$H"); });
        connect(bUnlock, &QPushButton::clicked, this, [this] { mc.command("$X"); });
        h2->addWidget(bHome);
        h2->addWidget(bUnlock);
        l->addLayout(h2);
    }
    v->addWidget(gJog);
    buildMillRight(v);
    gZero->setVisible(mill);
    QFrame *footer = nullptr;
    gJob = new QGroupBox(mill ? L("4  Fräsen", "4  Milling") : L("Auftrag", "Job"));
    {
        auto *l = new QVBoxLayout(gJob);
        startBox = new QComboBox;
        startBox->addItems({L("Position: wie gezeichnet", "Position: as drawn"),
                            L("Position: ab Laserkopf (unten links)", "Position: from the laser head (bottom left)"),
                            L("Position: ab Laserkopf (Mitte)", "Position: from the laser head (center)")});
        startBox->setCurrentIndex(mill ? 0 : cfg.value("startMode", 0).toInt());
        l->addWidget(startBox);
        startBox->setVisible(!mill);
        buildMillJob(l);
        millJobW->setVisible(mill);
        auto *hint = new QLabel(L("Graviert wird im orangen Rahmen am Laserkopf, nicht an der gezeichneten Stelle.",
                                  "The job runs in the orange frame at the laser head, not where it is drawn."));
        hint->setObjectName("hint");
        hint->setWordWrap(true);
        l->addWidget(hint);
        auto mode = [this, hint](int m) {
            hint->setVisible(m > 0);
            cv->startMode = m;
            cv->update();
        };
        connect(startBox, &QComboBox::currentIndexChanged, this, mode);
        mode(startBox->currentIndex());
        auto *h = new QHBoxLayout;
        bFrame = btn(L("Rahmen abfahren", "Trace frame"), L("Fährt den Umriss der Gravur ab, um die Lage zu prüfen",
                                                            "Follows the outline of the job to check its position"));
        frameBeam = new QCheckBox(L("mit Fokuslicht", "with focus light"));
        frameBeam->setChecked(cfg.value("frameBeam", true).toBool());
        h->addWidget(bFrame, 1);
        h->addWidget(frameBeam);
        frameBeam->setVisible(!mill);
        l->addLayout(h);
        bStart = btn(mill ? L("Fräsen starten …", "Start milling …") : L("Gravur starten", "Start engraving"));
        bStart->setObjectName("primary");
        bStart->setMinimumHeight(40);
        footer = new QFrame; // always visible, however small the window is
        footer->setObjectName("footer");
        auto *fl = new QVBoxLayout(footer);
        fl->setContentsMargins(10, 8, 10, 10);
        fl->addWidget(bStart);
        auto *h2 = new QHBoxLayout;
        bPause = btn(L("Pause", "Pause"));
        bStop = btn(L("Stopp", "Stop"), L("Hält an, ohne die Position zu verlieren. Zweiter Klick stoppt sofort. (F8)",
                                          "Stops without losing the position. A second click stops at once. (F8)"));
        bStop->setObjectName("stop");
        bStop->setShortcut(Qt::Key_F8);
        h2->addWidget(bPause, 1);
        h2->addWidget(bStop, 1);
        fl->addLayout(h2);
        bar = new QProgressBar;
        bar->setValue(0);
        l->addWidget(bar);
        lTime = new QLabel;
        lTime->setWordWrap(true);
        l->addWidget(lTime);
        auto *g = new QGridLayout;
        ovP = sld(10, 200, 100);
        ovS = sld(10, 200, 100);
        lOvP = new QLabel("100 %");
        lOvS = new QLabel("100 %");
        for (auto *x : {lOvP, lOvS}) {
            x->setMinimumWidth(42);
            x->setAlignment(Qt::AlignRight);
        }
        lOvPn = new QLabel(mill ? L("Drehzahl jetzt", "Spindle now") : L("Stärke jetzt", "Power now"));
        g->addWidget(lOvPn, 0, 0);
        g->addWidget(ovP, 0, 1);
        g->addWidget(lOvP, 0, 2);
        g->addWidget(new QLabel(L("Tempo jetzt", "Speed now")), 1, 0);
        g->addWidget(ovS, 1, 1);
        g->addWidget(lOvS, 1, 2);
        l->addLayout(g);
        auto *deb = new QTimer(this);
        deb->setSingleShot(true);
        deb->setInterval(200);
        connect(deb, &QTimer::timeout, this, [this] { sendOverrides(true); });
        connect(ovP, &QSlider::valueChanged, this, [=, this](int x) {
            lOvP->setText(QString("%1 %").arg(x));
            deb->start();
        });
        connect(ovS, &QSlider::valueChanged, this, [=, this](int x) {
            lOvS->setText(QString("%1 %").arg(x));
            deb->start();
        });
        connect(bFrame, &QPushButton::clicked, this, &MainWindow::frame);
        connect(bStart, &QPushButton::clicked, this, &MainWindow::startJob);
        connect(bPause, &QPushButton::clicked, this, [this] {
            paused = !paused;
            if (paused)
                mc.pause();
            else
                mc.resume();
            updateState();
        });
        connect(bStop, &QPushButton::clicked, this, [this] { mc.stop(); });
    }
    v->addWidget(gJob);
    v->addStretch();
    for (auto *c : w->findChildren<QComboBox *>()) {
        c->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        c->setMinimumContentsLength(8);
    }
    auto *sc = new QScrollArea;
    sc->setWidget(w);
    sc->setWidgetResizable(true);
    sc->setFrameShape(QFrame::NoFrame);
    sc->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *side = new QWidget;
    auto *sv = new QVBoxLayout(side);
    sv->setContentsMargins(0, 0, 0, 0);
    sv->setSpacing(0);
    sv->addWidget(sc, 1);
    sv->addWidget(footer);
    return side;
}

void MainWindow::buildConsole() {
    dock = new QDockWidget(L("GRBL-Konsole", "GRBL console"), this);
    dock->setObjectName("console");
    auto *w = new QWidget;
    auto *v = new QVBoxLayout(w);
    v->setContentsMargins(8, 4, 8, 8);
    con_ = new QPlainTextEdit;
    con_->setReadOnly(true);
    con_->setMaximumBlockCount(3000);
    con_->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    cmd = new QLineEdit;
    cmd->setPlaceholderText(
        L("GRBL-Befehl eingeben und Enter drücken, z. B. $$", "Type a GRBL command and press Enter, e.g. $$"));
    connect(cmd, &QLineEdit::returnPressed, this, [this] {
        QByteArray t = cmd->text().trimmed().toLatin1();
        if (t.isEmpty() || !mc.isOpen())
            return;
        if (t == "?" || t == "!" || t == "~")
            mc.realtime(t[0]);
        else
            mc.command(t);
        if (t.startsWith('$') && t.contains('='))
            mc.command("$$");
        cmd->clear();
    });
    v->addWidget(con_);
    v->addWidget(cmd);
    dock->setWidget(w);
    addDockWidget(Qt::BottomDockWidgetArea, dock);
    dock->hide();
}

static const char *donateUrl =
    "https://www.paypal.com/cgi-bin/webscr?cmd=_donations&business=sascha.pape%40gmx.net&item_name=Gravinator&currency_code=EUR";

// opens the donation page in the browser; Gravinator itself never goes online
void MainWindow::donate() {
    if (QDesktopServices::openUrl(QUrl(donateUrl, QUrl::StrictMode)))
        return;
    QMessageBox m(this);
    m.setWindowTitle(L("Kaffee spendieren", "Donate a coffee"));
    m.setText(L("Der Browser ließ sich nicht öffnen. Diese Adresse führt zur Spendenseite:",
                "The browser could not be opened. This address leads to the donation page:"));
    m.setInformativeText(donateUrl);
    m.setTextInteractionFlags(Qt::TextSelectableByMouse);
    m.exec();
}

void MainWindow::buildMenus() {
    // icon and name to the left of the menu
    auto *brand = new QWidget;
    brand->setObjectName("appname");
    auto *row = new QHBoxLayout(brand);
    row->setContentsMargins(8, 0, 8, 0);
    row->setSpacing(7);
    auto *logo = new QLabel;
    logo->setPixmap(QIcon(":/icon.svg").pixmap(QSize(20, 20), devicePixelRatioF()));
    row->addWidget(logo);
    row->addWidget(new QLabel("Gravinator"));
    menuBar()->setCornerWidget(brand, Qt::TopLeftCorner);
    // laser or router: always visible at the top right
    auto *sw = new QWidget;
    auto *sr = new QHBoxLayout(sw);
    sr->setContentsMargins(8, 1, 10, 1);
    sr->setSpacing(1);
    for (bool m : {false, true}) {
        auto *b = new QToolButton;
        b->setObjectName("mode");
        b->setProperty("mill", m);
        b->setText(m ? L("Fräse", "Router") : L("Laser", "Laser"));
        b->setToolTip(m ? L("Carvinator: Fräsen mit der CNC-Spindel", "Carvinator: milling with the CNC spindle")
                        : L("Gravieren und schneiden mit dem Laser", "Engraving and cutting with the laser"));
        b->setCheckable(true);
        b->setChecked(m == mill);
        connect(b, &QToolButton::clicked, this, [this, b, m] {
            b->setChecked(m == mill);
            QTimer::singleShot(0, qApp, [this, m] { setMill(m); }); // this button is rebuilt too
        });
        sr->addWidget(b);
    }
    menuBar()->setCornerWidget(sw, Qt::TopRightCorner);
    auto *tb = addToolBar("main");
    tb->setMovable(false);
    tb->setObjectName("tb");
    tb->setContextMenuPolicy(Qt::PreventContextMenu);
    tb->setToolButtonStyle(Qt::ToolButtonTextOnly);
    auto add = [&](QMenu *m, const QString &t, const QKeySequence &k, auto f, bool bar = false, const QString &shortT = {}) {
        auto *a = new QAction(t, this);
        a->setShortcut(k);
        connect(a, &QAction::triggered, this, f);
        m->addAction(a);
        if (bar) {
            a->setIconText(shortT.isEmpty() ? QString(t).remove(" …") : shortT);
            a->setToolTip(QString(t).remove(" …") +
                          (k.isEmpty() ? QString() : "  (" + k.toString(QKeySequence::NativeText) + ")"));
            tb->addAction(a);
        }
        return a;
    };
    auto *f = menuBar()->addMenu(L("&Datei", "&File"));
    add(f, L("Neu", "New"), QKeySequence::New, [this] { newProject(); }, true);
    add(f, L("Projekt öffnen …", "Open project …"), QKeySequence::Open, [this] { openProject(); }, true, L("Öffnen", "Open"));
    add(f, L("Projekt speichern", "Save project"), QKeySequence::Save, [this] { save(false); }, true, L("Speichern", "Save"));
    add(f, L("Speichern unter …", "Save as …"), QKeySequence("Ctrl+Shift+S"), [this] { save(true); });
    f->addSeparator();
    tb->addSeparator();
    add(f, L("Importieren …", "Import …"), QKeySequence("Ctrl+I"), [this] { importDialog(); }, true);
    add(f, L("G-Code exportieren …", "Export G-code …"), QKeySequence("Ctrl+E"), [this] { exportGcode(); });
    f->addSeparator();
    add(f, L("Beenden", "Quit"), QKeySequence("Ctrl+Q"), [this] { close(); });
    auto *in = menuBar()->addMenu(L("&Einfügen", "&Insert"));
    add(in, "Text …", QKeySequence("T"), [this] { addText(false); }, true);
    add(in, L("Rechteck", "Rectangle"), {}, [this] { addShape(0); }, true);
    add(in, L("Kreis", "Circle"), {}, [this] { addShape(1); }, true);
    add(in, L("Linie", "Line"), {}, [this] { addShape(2); }, true);
    add(in, L("Stern", "Star"), {}, [this] { addShape(3); });
    tb->addSeparator();
    auto *e = menuBar()->addMenu(L("&Bearbeiten", "&Edit"));
    aUndo = add(e, L("Rückgängig", "Undo"), QKeySequence::Undo, [this] { undo(); }, true, "↶");
    aRedo = add(e, L("Wiederholen", "Redo"), QKeySequence::Redo, [this] { redo(); }, true, "↷");
    e->addSeparator();
    add(e, L("Duplizieren", "Duplicate"), QKeySequence("Ctrl+D"), [this] { duplicate(); });
    add(e, L("Löschen", "Delete"), QKeySequence::Delete, [this] { removeSel(); });
    add(e, L("Alles auswählen", "Select all"), QKeySequence::SelectAll, [this] {
        for (auto &o : doc)
            cv->sel << o.id;
        refreshList();
        loadProps();
        cv->update();
    });
    e->addSeparator();
    add(e, L("Waagrecht spiegeln", "Mirror horizontally"), QKeySequence("Ctrl+H"), [this] { arrange(0); });
    add(e, L("Senkrecht spiegeln", "Mirror vertically"), QKeySequence("Ctrl+Shift+H"), [this] { arrange(1); });
    add(e, L("Um 90° drehen", "Rotate by 90°"), QKeySequence("Ctrl+R"), [this] { arrange(2); });
    add(e, mill ? L("In die Mitte des Werkstücks", "Center on the workpiece") : L("In die Mitte der Fläche", "Center on the bed"), QKeySequence("Ctrl+M"), [this] { arrange(3); });
    add(e, L("An den Nullpunkt", "To the origin"), QKeySequence("Ctrl+0"), [this] { arrange(4); });
    add(e, L("Früher gravieren", "Engrave earlier"), QKeySequence("Ctrl+Up"), [this] { arrange(5); });
    add(e, L("Später gravieren", "Engrave later"), QKeySequence("Ctrl+Down"), [this] { arrange(6); });
    tb->addSeparator();
    auto *vw = menuBar()->addMenu(L("&Ansicht", "&View"));
    aPrev = add(
        vw, mill ? L("Vorschau des Ergebnisses", "Preview of the result") : L("Laserweg-Vorschau", "Laser path preview"), QKeySequence("P"), [this] { setPreview(aPrev->isChecked()); }, true,
        L("Vorschau", "Preview"));
    aPrev->setCheckable(true);
    add(
        vw, L("Ganze Fläche zeigen", "Show whole bed"), QKeySequence("F"), [this] { cv->fit(); }, true,
        L("Ansicht einpassen", "Fit view"));
    add(vw, L("Auswahl zeigen", "Zoom to selection"), QKeySequence("Shift+F"), [this] {
        QRectF r = docBounds(doc);
        if (auto *o = current())
            r = o->bounds();
        if (!r.isNull())
            cv->fitSelection(r);
    });
    auto *dk = dock->toggleViewAction();
    dk->setShortcut(QKeySequence("F4"));
    vw->addAction(dk);
    dk->setIconText(L("Konsole", "Console"));
    tb->addAction(dk);
    auto *la = menuBar()->addMenu(mill ? L("F&räse", "&Router") : L("&Laser", "&Laser"));
    auto need = [this](auto fn) {
        return [this, fn] {
            if (!mc.isOpen()) {
                QMessageBox::information(this, "Gravinator",
                                         L("Bitte zuerst mit der Maschine verbinden.", "Please connect to the machine first."));
                return;
            }
            fn();
        };
    };
    add(la, L("GRBL aktualisieren …", "Update GRBL …"), {}, [this] { firmwareDialog(this); });
    add(la, L("GRBL-Einstellungen …", "GRBL settings …"), {}, need([this] { grblDialog(this); }));
    add(la, L("Maße kalibrieren …", "Calibrate dimensions …"), {}, need([this] { calibrateDialog(this); }));
    if (mill)
        add(la, L("Eigene Fräser …", "Own bits …"), {}, [this] { ownTools(); });
    else
        add(la, L("Materialtest erstellen …", "Create material test …"), {}, [this] { materialTestDialog(this); });
    la->addSeparator();
    add(la, L("G-Code unverändert senden …", "Send G-code unchanged …"), {}, need([this] { sendRaw(); }));
    la->addSeparator();
#ifndef Q_OS_WIN
    add(la, L("USB-Zugriff einrichten …", "Set up USB access …"), {}, [this] { setupUsb(); });
#endif
    add(la, L("Programm-Einstellungen …", "Preferences …"), QKeySequence("Ctrl+,"), [this] { prefs(); });
    for (int d : {1, -1}) {
        auto *a = add(la, d > 0 ? L("Z-Achse nach oben", "Z axis up") : L("Z-Achse nach unten", "Z axis down"),
                      QKeySequence(d > 0 ? "Ctrl+PgUp" : "Ctrl+PgDown"), [this, d] {
                          if (stepZ->currentData().toDouble() == 0) // a key press is always a single, limited step
                              stepZ->setCurrentIndex(2);
                          jogZ(d, true);
                      });
        a->setAutoRepeat(false);
    }
    auto *h = menuBar()->addMenu(L("&Hilfe", "&Help"));
    add(h, L("Kurzanleitung", "Quick guide"), QKeySequence::HelpContents, [this] {
        if (mill)
            return millGuide();
        QMessageBox m(this);
        m.setWindowTitle(L("Kurzanleitung", "Quick guide"));
        m.setTextFormat(Qt::RichText);
        m.setText(L("<ol><li>Schutzbrille für die Wellenlänge deines Lasers aufsetzen.</li><li>Laser per USB anschließen, "
                    "<b>Verbinden</b> klicken.</li><li>Material einlegen, <b>Fokuslicht einschalten</b> und den Punkt so klein "
                    "wie möglich stellen (bei motorisierter Höhe mit <b>Z auf</b> und <b>Z ab</b>).</li><li>Laserkopf an die "
                    "linke untere Ecke des Materials fahren, <b>Nullpunkt hier</b> "
                    "klicken.</li><li>Datei importieren, Laserstärke und Tempo einstellen.</li><li><b>Rahmen abfahren</b>, um "
                    "die Lage zu prüfen, dann <b>Gravur starten</b>.</li></ol><p>Passende Werte für ein neues Material findest "
                    "du mit <b>Laser → Materialtest erstellen</b>.</p>",
                    "<ol><li>Put on safety glasses for the wavelength of your laser.</li><li>Plug in the laser and click "
                    "<b>Connect</b>.</li><li>Insert the material, <b>switch the focus light on</b> and make the dot as small as "
                    "possible (with motorized height using <b>Z up</b> and <b>Z down</b>).</li><li>Move the laser head to the "
                    "lower left corner of the material and click <b>Set origin "
                    "here</b>.</li><li>Import a file, set laser power and speed.</li><li><b>Trace the frame</b> to check the "
                    "position, then <b>start engraving</b>.</li></ol><p>Find suitable values for a new material with <b>Laser → "
                    "Create material test</b>.</p>"));
        m.exec();
    });
    add(h, L("Gravinator deinstallieren …", "Uninstall Gravinator …"), {}, [this] {
        if (!maySave())
            return;
        cfg.sync(); // nothing may be written after the folders are gone
        if (!uninstallDialog(this))
            return;
        mc.close();
        std::_Exit(0);
    });
    add(h, L("Nach Updates suchen …", "Check for updates …"), {}, [this] { updateDialog(this); });
    add(h, L("Kaffee spendieren", "Donate a coffee"), {}, [this] { donate(); });
    add(h, L("Über Gravinator", "About Gravinator"), {}, [this] { about(); });
    auto *sp = new QWidget;
    sp->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    tb->addWidget(sp);
    auto *cf = new QToolButton;
    cf->setObjectName("coffee");
    cf->setIcon(QIcon(":/coffee.svg"));
    cf->setIconSize({24, 24});
    cf->setToolButtonStyle(Qt::ToolButtonIconOnly);
    cf->setAccessibleName(L("Kaffee spendieren", "Donate a coffee"));
    cf->setToolTip(L("Kaffee spendieren: Gravinator mit einer Spende über PayPal unterstützen (öffnet den Browser)",
                     "Donate a coffee: support Gravinator with a PayPal donation (opens the browser)"));
    cf->setCursor(Qt::PointingHandCursor);
    connect(cf, &QToolButton::clicked, this, [this] { donate(); });
    tb->addWidget(cf);
    // language switch: in the menu and always visible in the toolbar. Its names are the same in both languages.
    auto *lm = vw->addMenu(L("Sprache (Language)", "Language (Sprache)"));
    auto *grp = new QActionGroup(lm);
    for (auto [code, name, tag] : {std::tuple{"de", "Deutsch", "DE"}, std::tuple{"en", "English", "EN"}}) {
        auto *a = lm->addAction(QString::fromUtf8(name));
        a->setActionGroup(grp);
        a->setCheckable(true);
        a->setChecked((QString(code) == "en") == g_english);
        auto *b = new QToolButton;
        b->setObjectName("lang");
        b->setText(tag);
        b->setToolTip(name);
        b->setCheckable(true);
        b->setChecked(a->isChecked());
        tb->addWidget(b);
        auto go = [this, a, b, c = QString(code)] {
            bool now = (c == "en") == g_english;
            if (mc.jobActive() || now) { // nothing will change: keep the switches as they are
                b->setChecked(now);
                for (auto *x : a->actionGroup()->actions())
                    x->setChecked((x->text() == "English") == g_english);
            }
            // the clicked button is rebuilt too, so wait until its event is over
            QTimer::singleShot(0, qApp, [this, c] { setLanguage(c); });
        };
        connect(a, &QAction::triggered, this, go);
        connect(b, &QToolButton::clicked, this, go);
    }
}

QString MainWindow::portName() const {
    int i = port->findText(port->currentText());
    return i >= 0 && port->itemData(i).isValid() ? port->itemData(i).toString()
                                                 : port->currentText().section("  ", 0, 0).trimmed();
}
int MainWindow::baud() const { return baudBox->currentData().toInt(); }
void MainWindow::refreshPorts() {
    auto ps = listPorts();
    QStringList n, o;
    for (auto &p : ps)
        n << p.label;
    for (int i = 0; i < port->count(); ++i)
        o << port->itemText(i);
    if (n == o && !n.isEmpty())
        return;
    if (port->lineEdit()->hasFocus() || (n == o && port->property("init").toBool()))
        return;
    port->setProperty("init", true);
    QString cur = port->currentText(), last = cfg.value("port").toString();
    port->clear();
    int pick = -1;
    for (auto &p : ps) {
        port->addItem(p.label, p.path);
        if (pick < 0 && p.likely)
            pick = port->count() - 1;
        if (p.path == last)
            pick = port->count() - 1;
    }
    if (ps.isEmpty())
        port->setEditText(last.contains(':') || last.startsWith("/tmp") ? last : QString());
    else if (cur.contains(':'))
        port->setEditText(cur);
    else
        port->setCurrentIndex(qMax(0, pick));
}
void MainWindow::connectLaser() {
    if (mc.isRunning()) {
        if (mc.jobActive() &&
            QMessageBox::question(this, "Gravinator",
                                  L("Die Maschine arbeitet noch. Auftrag abbrechen und trennen?",
                                    "The machine is still working. Stop the job and disconnect?")) != QMessageBox::Yes)
            return;
        mc.close();
        return;
    }
    if (portName().isEmpty()) {
        QMessageBox::information(
            this, "Gravinator",

#ifdef Q_OS_WIN
            L("Kein Laser gefunden. Bitte USB-Kabel anschließen und den Laser einschalten.\n\nErscheint er im Geräte-Manager "
              "unter „Andere Geräte“, fehlt der USB-Treiber (meist CH340). Windows Update findet ihn unter „Optionale Updates“.",
              "No laser found. Please plug in the USB cable and switch the laser on.\n\nIf it shows up under “Other devices” in "
              "the Device Manager, the USB driver is missing (mostly CH340). Windows Update offers it under “Optional updates”.")
#else
            L("Kein Laser gefunden. Bitte USB-Kabel anschließen und den Laser einschalten.\n\nWird ein CH340-Gerät trotz Kabel "
              "nicht angezeigt, blockiert oft das Paket „brltty“ (Braillezeilen-Dienst) den Anschluss.",
              "No laser found. Please plug in the USB cable and switch the laser on.\n\nIf a CH340 device does not show up "
              "although it is plugged in, the package “brltty” (braille display service) often blocks the port.")
#endif
        );
        return;
    }
    cfg.setValue("port", portName());
    cfg.setValue("baud", baud());
    con_->clear();
    mc.open(portName(), baud());
    bConn->setText(L("Abbrechen", "Cancel"));
    lState->setText(L("Verbinde …", "Connecting …"));
}

Obj *MainWindow::current() {
    for (auto &o : doc)
        if (cv->sel.contains(o.id))
            return &o;
    return nullptr;
}
void MainWindow::refreshList() {
    loading = true;
    list->clear();
    for (auto &o : doc) {
        auto *i = new QListWidgetItem(o.name);
        i->setData(Qt::UserRole, o.id);
        i->setFlags(i->flags() | Qt::ItemIsUserCheckable);
        i->setCheckState(o.on ? Qt::Checked : Qt::Unchecked);
        list->addItem(i);
        i->setSelected(cv->sel.contains(o.id));
    }
    loading = false;
}
void MainWindow::loadProps() {
    Obj *o = current();
    loading = true;
    bool has = o;
    for (QWidget *g : {gGeo, gLaser})
        g->setEnabled(has);
    gImg->setVisible(has && o->kind == Obj::Image && !mill);
    bText->setVisible(has && o->isText);
    if (o) {
        QRectF b = o->bounds();
        const Params &p = o->p;
        bool img = o->kind == Obj::Image, prg = o->kind == Obj::Program, line = o->kind == Obj::Path && p.op == Params::Line;
        X->setValue(b.left());
        Y->setValue(b.top());
        W->setValue(o->w);
        H->setValue(o->h);
        R->setValue(o->rot);
        op->setCurrentIndex(p.op);
        pw->setValue(p.power);
        pwS->setValue(int(std::lround(p.power * 10)));
        pmin->setValue(p.minPower);
        spd->setRange(1, prg ? 1000 : 60000);
        spd->setSuffix(prg ? L(" % der Datei", " % of file") : " mm/min");
        spd->setValue(p.speed);
        lpmm->setValue(p.lpmm);
        ang->setValue(p.angle);
        passes->setValue(p.passes);
        cross->setChecked(p.cross);
        bidir->setChecked(p.bidir);
        dyn->setChecked(p.dynamic);
        air->setChecked(p.air);
        inv->setChecked(p.invert);
        imgMode->setCurrentIndex(p.img);
        bri->setValue(p.brightness);
        con->setValue(p.contrast);
        gam->setValue(int(p.gamma * 100));
        thr->setValue(p.threshold);
        for (QWidget *q : std::initializer_list<QWidget *>{op, lOp})
            q->setVisible(!img && !prg);
        for (QWidget *q : std::initializer_list<QWidget *>{lpmm, lLp, ang, lAng, bidir})
            q->setVisible(!line && !prg);
        cross->setVisible(!line && !img && !prg);
        bool gr = p.img == Params::Gray, th = p.img == Params::Threshold;
        pmin->setVisible(gr);
        lPmin->setVisible(gr);
        thr->setVisible(th);
        lThr->setVisible(th);
    }
    loadMill();
    loading = false;
}
void MainWindow::applyProps(QObject *s) {
    if (loading)
        return;
    Obj *c = current();
    if (!c)
        return;
    static QElapsedTimer t;
    static QObject *lastS = nullptr;
    if (s != lastS || !t.isValid() || t.elapsed() > 1500)
        snapshot();
    lastS = s;
    t.restart();
    QRectF cb = c->bounds();
    double dx = X->value() - cb.left(), dy = Y->value() - cb.top(), kw = W->value() / c->w, kh = H->value() / c->h,
           dr = R->value() - c->rot;
    for (auto &o : doc) {
        if (!cv->sel.contains(o.id))
            continue;
        Params &p = o.p;
        if (s == X)
            o.cx += dx;
        else if (s == Y)
            o.cy += dy;
        else if (s == W || s == H) {
            QRectF b = o.bounds();
            double a = s == W ? kw : kh;
            if (lockAsp->isChecked()) {
                o.w *= a;
                o.h *= a;
            } else if (s == W)
                o.w *= a;
            else
                o.h *= a;
            o.moveTo(b.left(), b.top());
        } else if (s == R)
            o.rot = std::remainder(o.rot + dr, 360);
        else if (s == op)
            p.op = op->currentIndex();
        else if (s == pw)
            p.power = pw->value();
        else if (s == pmin)
            p.minPower = pmin->value();
        else if (s == spd) {
            if ((o.kind == Obj::Program) == (c->kind == Obj::Program))
                p.speed = spd->value();
        } else if (s == lpmm)
            p.lpmm = lpmm->value();
        else if (s == ang)
            p.angle = ang->value();
        else if (s == passes)
            p.passes = passes->value();
        else if (s == cross)
            p.cross = cross->isChecked();
        else if (s == bidir)
            p.bidir = bidir->isChecked();
        else if (s == dyn)
            p.dynamic = dyn->isChecked();
        else if (s == air)
            p.air = air->isChecked();
        else if (s == inv)
            p.invert = inv->isChecked();
        else if (s == imgMode)
            p.img = imgMode->currentIndex();
        else if (s == bri)
            p.brightness = bri->value();
        else if (s == con)
            p.contrast = con->value();
        else if (s == gam)
            p.gamma = gam->value() / 100.0;
        else if (s == thr)
            p.threshold = thr->value();
    }
    touch();
    loadProps();
    cv->update();
}
void MainWindow::touch() {
    dirty = true;

    if (cv->preview || !cv->result.isNull()) {
        aPrev->setChecked(false);
        setPreview(false);
    }
    cv->update();
    aUndo->setEnabled(!undoSt.isEmpty());
    aRedo->setEnabled(!redoSt.isEmpty());
}
void MainWindow::snapshot() {
    undoSt << doc;
    if (undoSt.size() > 100)
        undoSt.removeFirst();
    redoSt.clear();
}
void MainWindow::undo() {
    if (undoSt.isEmpty())
        return;
    redoSt << doc;
    doc = undoSt.takeLast();
    refreshList();
    loadProps();
    touch();
}
void MainWindow::redo() {
    if (redoSt.isEmpty())
        return;
    undoSt << doc;
    doc = redoSt.takeLast();
    refreshList();
    loadProps();
    touch();
}

void MainWindow::addObjects(const Doc &d, bool place) {
    if (d.isEmpty())
        return;
    snapshot();
    Doc n = d;
    if (mill)
        for (auto &o : n) {
            if (o.kind == Obj::Image && qMax(o.w, o.h) > 0) { // a relief of a whole photo would take days
                double k = qMin(1.0, qMin(cv->stock.width() * 0.9 / o.w, cv->stock.height() * 0.9 / o.h));
                o.w *= k;
                o.h *= k;
            }
            if (o.m.op == MillParams::Auto)
                if (int op = millOpOf(o); op != MillParams::Auto)
                    millDefaults(o, op);
        }
    QRectF b = docBounds(n);
    const QSizeF bed = mill ? cv->stock : cv->bed;
    cv->sel.clear();
    if (place) {
        double x = bed.width() / 2 - b.center().x(), y = bed.height() / 2 - b.center().y();
        if (b.width() > bed.width() || b.height() > bed.height()) {
            x = -b.left();
            y = -b.top();
        }
        for (auto &o : n) {
            o.cx += x;
            o.cy += y;
        }
    }
    for (auto &o : n) {
        cv->sel << o.id;
        doc << o;
    }
    touch();
    refreshList();
    loadProps();
}
void MainWindow::openFiles(const QStringList &all) {
    QStringList fs, board;
    for (auto &f : all)
        (isBoardFile(f) ? board : fs) << f;
    if (!board.isEmpty())
        openBoard(board);
    for (auto &f : fs) {
        QString err, warn;
        if ((f.endsWith(".gravi", Qt::CaseInsensitive) || f.endsWith(".oeng", Qt::CaseInsensitive))) {
            if (!maySave())
                return;
            Doc d;
            if (!loadDoc(f, &d, &err)) {
                QMessageBox::warning(this, "Gravinator", err);
                continue;
            }
            doc = d;
            file = f;
            cv->sel.clear();
            undoSt.clear();
            redoSt.clear();
            touch();
            dirty = false;
            setWindowTitle(QFileInfo(f).fileName() + " – Gravinator");
            refreshList();
            loadProps();
            continue;
        }
        QApplication::setOverrideCursor(Qt::WaitCursor);
        Doc d;
        bool ok = importFile(f, options().maxS(), &d, &err, &warn);
        QApplication::restoreOverrideCursor();
        if (!ok) {
            QMessageBox::warning(this, "Gravinator", QFileInfo(f).fileName() + ":\n" + err);
            continue;
        }
        bool keep = d[0].kind == Obj::Program;
        addObjects(d, !keep);
        if (!warn.isEmpty())
            QMessageBox::information(this, "Gravinator", warn);
    }
}
void MainWindow::importDialog() {
    auto f = QFileDialog::getOpenFileNames(
        this, L("Importieren", "Import"), cfg.value("dir").toString(),
        L("Alle unterstützten Dateien", "All supported files") +
            " (*.png *.jpg *.jpeg *.bmp *.gif *.webp *.svg *.svgz *.dxf *.nc *.gcode *.gc *.ngc *.tap *.cnc *.gbr *.ger *.gtl *.gbl *.gko *.gm1 *.drl *.xln);;" +
            L("Platine: Gerber und Bohrdateien", "Circuit board: Gerber and drill files") + " (*.gbr *.ger *.gtl *.gbl *.gko *.gm1 *.gml *.drl *.xln *.exc *.txt);;" +
            L("Alle Dateien", "All files") + " (*)");
    if (f.isEmpty())
        return;
    cfg.setValue("dir", QFileInfo(f[0]).path());
    openFiles(f);
}
void MainWindow::addText(bool edit) {
    Obj o;
    double h = 10;
    Obj *c = edit ? current() : nullptr;
    if (edit && (!c || !c->isText))
        return;
    if (c) {
        o = *c;
        h = o.h / qMax(1e-6, o.nat.height()) * 100;
    } else {
        o.id = newId();
        o.isText = true;
        o.family = cfg.value("font", QFont().family()).toString();
        o.p.op = Params::Fill;
    }
    double ratio = c && c->nat.height() > 0 ? (c->w / c->nat.width()) / (c->h / c->nat.height()) : 1;
    if (!textDialog(this, &o, &h) || o.text.trimmed().isEmpty())
        return;
    cfg.setValue("font", o.family);
    rebuildText(o, h / 100);
    o.w *= ratio;
    o.name = o.text.simplified().left(24);
    if (o.nat.isEmpty()) {
        QMessageBox::information(this, "Gravinator",
                                 L("Diese Schrift enthält die Zeichen nicht.", "This font does not contain these characters."));
        return;
    }
    if (c) {
        snapshot();
        *c = o;
        touch();
        refreshList();
        loadProps();
    } else
        addObjects({o});
}
void MainWindow::addShape(int kind) {
    Obj o;
    o.id = newId();
    QPainterPath p;
    if (kind == 0) {
        p.addRect(0, 0, 40, 30);
        o.name = L("Rechteck", "Rectangle");
    } else if (kind == 1) {
        p = ellipsePath(40, 40);
        o.name = L("Kreis", "Circle");
    } else if (kind == 2) {
        p.moveTo(0, 0);
        p.lineTo(40, 0);
        o.name = L("Linie", "Line");
    } else {
        for (int i = 0; i < 10; ++i) {
            double a = M_PI / 2 + i * M_PI / 5, r = i % 2 ? 7.64 : 20;
            QPointF q(r * std::cos(a), r * std::sin(a));
            if (i)
                p.lineTo(q);
            else
                p.moveTo(q);
        }
        p.closeSubpath();
        o.name = L("Stern", "Star");
    }
    o.setPath(p);
    addObjects({o});
}
void MainWindow::removeSel() {
    if (cv->sel.isEmpty())
        return;
    snapshot();
    doc.erase(std::remove_if(doc.begin(), doc.end(), [&](const Obj &o) { return cv->sel.contains(o.id); }), doc.end());
    cv->sel.clear();
    touch();
    refreshList();
    loadProps();
}
void MainWindow::duplicate() {
    Doc d;
    for (auto &o : doc)
        if (cv->sel.contains(o.id)) {
            Obj n = o;
            n.id = newId();
            n.cx += 5;
            n.cy -= 5;
            d << n;
        }
    addObjects(d, false);
}
void MainWindow::arrange(int w) {
    if (cv->sel.isEmpty())
        return;
    snapshot();
    Doc s;
    for (auto &o : doc)
        if (cv->sel.contains(o.id)) {
            s << o;
            s.last().on = true;
        }
    QRectF b = docBounds(s);
    QPointF c = b.center();
    if (w == 5) {
        for (int i = 1; i < doc.size(); ++i)
            if (cv->sel.contains(doc[i].id) && !cv->sel.contains(doc[i - 1].id))
                doc.swapItemsAt(i, i - 1);
    } else if (w == 6) {
        for (int i = doc.size() - 2; i >= 0; --i)
            if (cv->sel.contains(doc[i].id) && !cv->sel.contains(doc[i + 1].id))
                doc.swapItemsAt(i, i + 1);
    } else
        for (auto &o : doc) {
            if (!cv->sel.contains(o.id))
                continue;
            double x = o.cx - c.x(), y = o.cy - c.y();
            if (w == 0) {
                o.cx = c.x() - x;
                o.fx = !o.fx;
                o.rot = -o.rot;
            } else if (w == 1) {
                o.cy = c.y() - y;
                o.fy = !o.fy;
                o.rot = -o.rot;
            } else if (w == 2) {
                o.cx = c.x() - y;
                o.cy = c.y() + x;
                o.rot = std::remainder(o.rot + 90, 360);
            } else if (w == 3) {
                o.cx += (mill ? cv->stock : cv->bed).width() / 2 - c.x();
                o.cy += (mill ? cv->stock : cv->bed).height() / 2 - c.y();
            } else if (w == 4) {
                o.cx -= b.left();
                o.cy -= b.top();
            }
        }
    touch();
    refreshList();
    loadProps();
}
void MainWindow::traceSel() {
    Obj *o = current();
    if (!o || o->kind != Obj::Image)
        return;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    QImage im = o->img;
    if (qMax(im.width(), im.height()) > 3000)
        im = im.scaled(3000, 3000, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    QPainterPath p = traceImage(im, o->p.threshold, o->p.invert, 0.35);
    QApplication::restoreOverrideCursor();
    if (p.isEmpty()) {
        QMessageBox::information(this, "Gravinator",
                                 L("Keine Kanten gefunden. Verändere die Schwelle (Art: Schwarz/Weiß).",
                                   "No edges found. Change the threshold (mode: black/white)."));
        return;
    }
    // place the outline exactly over the picture
    Obj n;
    n.id = newId();
    n.name = o->name + L(" (Umriss)", " (outline)");
    Obj src = *o;
    src.nat = QRectF(0, 0, im.width(), im.height());
    n.setPath(src.xf().map(p));
    n.p.speed = o->p.speed;
    n.p.power = o->p.power;
    snapshot();
    o->on = false;
    doc << n;
    cv->sel = {n.id};
    touch();
    refreshList();
    loadProps();
}

bool MainWindow::maySave() {
    if (!dirty || doc.isEmpty())
        return true;
    auto r = QMessageBox::question(this, "Gravinator", L("Änderungen am Projekt speichern?", "Save changes to the project?"),
                                   QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel);
    return r == QMessageBox::Discard || (r == QMessageBox::Save && save(false));
}
bool MainWindow::save(bool as) {
    QString f = file;
    if (as || f.isEmpty()) {
        f = QFileDialog::getSaveFileName(this, L("Projekt speichern", "Save project"),
                                         file.isEmpty() ? cfg.value("dir").toString() + "/" + L("Projekt", "project") + ".gravi"
                                                        : file,
                                         "Gravinator (*.gravi)");
        if (f.isEmpty())
            return false;
        if (!f.endsWith(".gravi"))
            f += ".gravi";
    }
    QString err;
    if (!saveDoc(f, doc, &err)) {
        QMessageBox::warning(this, "Gravinator", err);
        return false;
    }
    file = f;
    dirty = false;
    setWindowTitle(QFileInfo(f).fileName() + " – Gravinator");
    return true;
}
void MainWindow::openProject() {
    QString f = QFileDialog::getOpenFileName(this, L("Projekt öffnen", "Open project"), cfg.value("dir").toString(),
                                             "Gravinator (*.gravi *.oeng)");
    if (!f.isEmpty())
        openFiles({f});
}
void MainWindow::newProject() {
    if (!maySave())
        return;
    doc.clear();
    cv->sel.clear();
    undoSt.clear();
    redoSt.clear();
    file.clear();
    touch();
    dirty = false;
    setWindowTitle("Gravinator");
    refreshList();
    loadProps();
}

JobOptions MainWindow::options() const {
    JobOptions o;
    o.grbl = grbl;
    o.overscanMode = cfg.value("osMode", 0).toInt();
    o.overscan = cfg.value("osMm", 2.0).toDouble();
    o.tolerance = cfg.value("tol", 0.005).toDouble();
    o.scanOffset = cfg.value("scanOff", 0.0).toDouble();
    o.snapPitch = cfg.value("snap", true).toBool();
    o.innerFirst = cfg.value("inner", true).toBool();
    o.returnHome = cfg.value("returnHome", true).toBool();
    o.oldGrbl = mc.isOpen() && mc.versionTimes10() < 11;
    return o;
}
void MainWindow::exportGcode() {
    if (mill)
        return exportMill();
    QApplication::setOverrideCursor(Qt::WaitCursor);
    Toolpath t = generate(doc, options());
    QApplication::restoreOverrideCursor();
    if (!t.error.isEmpty()) {
        QMessageBox::information(this, "Gravinator", t.error);
        return;
    }
    QString f = QFileDialog::getSaveFileName(this, L("G-Code exportieren", "Export G-code"),
                                             cfg.value("dir").toString() + "/gravur.nc", "G-Code (*.nc *.gcode)");
    if (f.isEmpty())
        return;
    if (QFileInfo(f).suffix().isEmpty())
        f += ".nc";
    QSaveFile s(f);
    if (s.open(QIODevice::WriteOnly)) {
        for (auto &l : t.lines)
            s.write(l + '\n');
        if (s.commit())
            return;
    }
    QMessageBox::warning(this, "Gravinator", s.errorString());
}
void MainWindow::setPreview(bool on) {
    if (mill) {
        on = millPreview(on);
        aPrev->setChecked(on);
        cv->showWays = false;
        if (auto *w = simBar->findChild<QCheckBox *>("ways"))
            w->setChecked(false);
    } else if (on) {
        QApplication::setOverrideCursor(Qt::WaitCursor);
        prev = generate(doc, options());
        QApplication::restoreOverrideCursor();
        if (!prev.error.isEmpty()) {
            statusBar()->showMessage(prev.error, 6000);
            aPrev->setChecked(false);
            on = false;
        }
    }
    cv->preview = on ? &prev : nullptr;
    cv->previewUpTo = -1;
    simBar->setVisible(on);
    if (on) {
        simS->setRange(0, prev.moves.size());
        simS->setValue(prev.moves.size());
        simS->setPageStep(qMax(1, int(prev.moves.size() / 50)));
        simL->setText(
            L("Dauer etwa %1 · %2 Zeilen G-Code", "About %1 · %2 lines of G-code").arg(hms(prev.seconds)).arg(prev.lines.size()));
        if (mill)
            simL->setText(L("%1 Zeilen G-Code", "%1 lines of G-code").arg(prev.lines.size()));
    }
    cv->invalidatePreview();
}

bool MainWindow::ensureLaserMode() {
    if (mc.versionTimes10() < 11) {
        return QMessageBox::warning(
                   this, "Gravinator",
                   L("Dein Laser läuft mit GRBL %1. Lasermodus und dynamische Leistung gibt es erst ab 1.1 – feine Gravuren "
                     "werden damit deutlich sauberer (Laser → GRBL aktualisieren).\n\nTrotzdem starten?",
                     "Your laser runs GRBL %1. Laser mode and dynamic power exist only from 1.1 on – fine engravings become much "
                     "cleaner (Laser → Update GRBL).\n\nStart anyway?")
                       .arg(grblVersion),
                   QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes;
    }
    if (gs(grbl, 32, 1) != 0)
        return true;
    auto r = QMessageBox::question(this, "Gravinator",
                                   L("Der Lasermodus ($32) ist in der Steuerung ausgeschaltet. Ohne ihn hält GRBL bei jeder "
                                     "Leistungsänderung kurz an und brennt Punkte ein.\n\nJetzt dauerhaft einschalten?",
                                     "Laser mode ($32) is switched off in the controller. Without it GRBL pauses at every power "
                                     "change and burns dots.\n\nSwitch it on permanently now?"),
                                   QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel);
    if (r == QMessageBox::Yes) {
        mc.command("$32=1");
        mc.command("$$");
        grbl[32] = 1;
    }
    return r != QMessageBox::Cancel;
}
static QPointF startOffset(int mode, const QRectF &burn, const MachineStatus &s) {
    if (mode == 1)
        return QPointF(s.wx, s.wy) - burn.topLeft();
    if (mode == 2)
        return QPointF(s.wx, s.wy) - burn.center();
    return {};
}
void MainWindow::launch(const QVector<QByteArray> &l, double secs) {
    jobSecs = secs;
    jobStart = QDateTime::currentMSecsSinceEpoch();
    paused = false;
    tick->start();
    keepAwake(true);
    mc.startJob(l);
    updateState();
}
// The computer must not fall asleep while it feeds the laser
void MainWindow::keepAwake(bool on) {
#ifdef Q_OS_WIN
    SetThreadExecutionState(ES_CONTINUOUS | (on ? ES_SYSTEM_REQUIRED : 0));
#else
    if (on)
        inhibit.start("systemd-inhibit", {"--what=idle:sleep", "--who=Gravinator", "--why=Laser", "sleep", "infinity"});
    else {
        inhibit.kill();
        inhibit.waitForFinished(500);
    }
#endif
}
void MainWindow::startJob() {
    if (!mc.isOpen() || mc.jobActive())
        return;
    if (st.base() != "Idle") {
        QMessageBox::information(this, "Gravinator",
                                 L("Die Maschine ist nicht bereit (%1). Bitte zuerst entsperren oder eine Referenzfahrt machen.",
                                   "The machine is not ready (%1). Please unlock or home first.")
                                     .arg(st.state));
        return;
    }
    if (mill)
        return startMill();
    if (mc.focusOn())
        mc.focus(false);
    if (!ensureLaserMode())
        return;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    JobOptions o = options();
    Toolpath t = generate(doc, o);
    if (t.error.isEmpty() && startBox->currentIndex()) {
        o.offset = startOffset(startBox->currentIndex(), t.burn, st);
        t = generate(doc, o);
    }
    QApplication::restoreOverrideCursor();
    if (!t.error.isEmpty()) {
        QMessageBox::information(this, "Gravinator", t.error);
        return;
    }
    QStringList n = t.notes;
    if (t.travel.width() > cv->bed.width() || t.travel.height() > cv->bed.height())
        n << L("Der Weg ist größer als die Arbeitsfläche (%1 × %2 mm).", "The path is larger than the work area (%1 × %2 mm).")
                 .arg(cv->bed.width())
                 .arg(cv->bed.height());
    if (startBox->currentIndex() == 0 && (t.travel.left() < -0.01 || t.travel.top() < -0.01))
        n << L("Der Kopf fährt bis X %1 / Y %2, also vor den Nullpunkt (Anlaufweg). Dort muss Platz sein.",
               "The head moves to X %1 / Y %2, that is beyond the origin (run-up). There must be room.")
                 .arg(t.travel.left(), 0, 'f', 1)
                 .arg(t.travel.top(), 0, 'f', 1);
    if (t.travel.right() > cv->bed.width() + 0.01 || t.travel.bottom() > cv->bed.height() + 0.01)
        n << L("Der Kopf fährt bis X %1 / Y %2 und damit über die Arbeitsfläche hinaus.",
               "The head moves to X %1 / Y %2, that is beyond the work area.")
                 .arg(t.travel.right(), 0, 'f', 1)
                 .arg(t.travel.bottom(), 0, 'f', 1);
    if (zeroRestored && startBox->currentIndex() == 0)
        n << L("Nullpunkt vom letzten Mal übernommen. Wurde der Kopf von Hand verschoben, bitte neu setzen.",
               "Zero point taken over from last time. If the head was moved by hand, please set it again.");
    QMessageBox m(this);
    m.setIcon(n.isEmpty() ? QMessageBox::Question : QMessageBox::Warning);
    m.setWindowTitle(L("Gravur starten", "Start engraving"));
    m.setText(L("<b>Schutzbrille auf? Material fokussiert?</b>", "<b>Safety glasses on? Material in focus?</b>"));
    m.setInformativeText(
        L("Größe %L1 × %L2 mm, Dauer etwa %3.\nPosition: X %L4 bis %L5, Y %L6 bis %L7 mm%8.\nLaser nie unbeaufsichtigt laufen "
          "lassen.",
          "Size %1 × %2 mm, about %3.\nPosition: X %4 to %5, Y %6 to %7 mm%8.\nNever leave the laser unattended.")
            .arg(t.burn.width(), 0, 'f', 1)
            .arg(t.burn.height(), 0, 'f', 1)
            .arg(hms(t.seconds))
            .arg(t.burn.left(), 0, 'f', 1)
            .arg(t.burn.right(), 0, 'f', 1)
            .arg(t.burn.top(), 0, 'f', 1)
            .arg(t.burn.bottom(), 0, 'f', 1)
            .arg(startBox->currentIndex() ? L(" (ab Laserkopf)", " (from the laser head)")
                                          : L(" (wie gezeichnet)", " (as drawn)")) +
        (n.isEmpty() ? QString() : "\n\n• " + n.join("\n• ")));
    auto *y = m.addButton(L("Starten", "Start"), QMessageBox::AcceptRole);
    m.addButton(QMessageBox::Cancel);
    m.exec();
    if (m.clickedButton() == y && mc.isOpen())
        launch(t.lines, t.seconds);
}
// before moving sideways: up to the safe height. Without a known height the user has to look.
bool MainWindow::millLift() {
    if (zeroZ) {
        if (st.wz < millOptions().safeZ)
            mc.command(millUp());
        return true;
    }
    return QMessageBox::question(this, "Gravinator",
                                 L("Die Höhe ist noch nicht eingestellt.\n\nIst der Fräser frei über Werkstück und Klemmen?",
                                   "The height is not set yet.\n\nIs the bit clear of workpiece and clamps?")) == QMessageBox::Yes &&
           mc.isOpen();
}
void MainWindow::frame() {
    if (mill)
        return millFrame();
    if (!mc.isOpen() || mc.jobActive() || st.base() != "Idle")
        return;
    QRectF b = docBounds(doc);
    if (b.isNull() || doc.isEmpty())
        return;
    QPointF d = startOffset(startBox->currentIndex(), b, st);
    b.translate(d);
    if (mc.focusOn())
        mc.focus(false);
    // works with and without laser mode: the light is set before the first side and switched off at the end
    const bool lit = frameBeam->isChecked();
    auto P = [](double x, double y) { return "X" + QByteArray::number(x, 'f', 3) + "Y" + QByteArray::number(y, 'f', 3); };
    double sm = options().maxS();
    QByteArray f = "F" + QByteArray::number(jogF->value(), 'f', 0),
               s = "S" + QByteArray::number(lit ? qMax(focusPercent() / 100 * sm, sm / 255) : 0, 'f', 2);
    QVector<QByteArray> l{"G21",
                          "G90",
                          "M3S0",
                          "G0" + P(b.left(), b.top()) + "S0",
                          "G1" + f + P(b.right(), b.top()) + s,
                          "G1" + P(b.right(), b.bottom()),
                          "G1" + P(b.left(), b.bottom()),
                          "G1" + P(b.left(), b.top()),
                          "M5S0",
                          "G0"};
    if (startBox->currentIndex())
        l << "G0X" + QByteArray::number(st.wx, 'f', 3) + "Y" + QByteArray::number(st.wy, 'f', 3);
    else if (options().returnHome)
        l << "G0X0Y0";
    launch(l, 2 * (b.width() + b.height()) / jogF->value() * 60);
}
void MainWindow::sendRaw() {
    if (st.base() != "Idle")
        return;
    QString f = QFileDialog::getOpenFileName(this, L("G-Code unverändert senden", "Send G-code unchanged"),
                                             cfg.value("dir").toString(), "G-Code (*.nc *.gcode *.gc *.ngc *.tap *.cnc *.txt)");
    if (f.isEmpty())
        return;
    QFile q(f);
    if (!q.open(QIODevice::ReadOnly))
        return;
    QVector<QByteArray> l;
    QByteArray all = q.readAll();
    int lim = 0;
    for (QByteArray x : all.split('\n')) {
        int c = x.indexOf(';');
        if (c >= 0)
            x.truncate(c);
        while ((c = x.indexOf('(')) >= 0) {
            int e = x.indexOf(')', c);
            x.remove(c, e < 0 ? x.size() : e - c + 1);
        }
        x = x.simplified().replace(" ", "");
        if (x.isEmpty() || x == "%")
            continue;
        if (x.startsWith('$')) {
            QMessageBox::warning(this, "Gravinator",
                                 L("Die Datei enthält GRBL-Einstellbefehle (%1) und wird nicht gesendet.",
                                   "The file contains GRBL settings commands (%1) and will not be sent.")
                                     .arg(QString::fromLatin1(x)));
            return;
        }
        lim = qMax(lim, int(x.size()));
        l << x;
    }
    if (lim > 79) {
        QMessageBox::warning(
            this, "Gravinator",
            L("Die Datei enthält Zeilen, die für GRBL zu lang sind.", "The file contains lines that are too long for GRBL."));
        return;
    }
    if (l.isEmpty() || !(mill ? ensureMillMode() : ensureLaserMode()))
        return;
    if (mill)
        l = limitSpindle(l);
    QVector<Move> mv;
    QString w;
    parseGcode(all, &mv, &w);
    double s = estimateSeconds(mv, grbl);
    if (QMessageBox::question(this, mill ? L("Fräsen starten", "Start milling") : L("Gravur starten", "Start engraving"),
                              (mill ? L("%1 Zeilen aus „%2“ senden (etwa %3)? Die Drehzahl bleibt auf deinen eingestellten Wert begrenzt.\n\nLaser abgezogen? "
                                        "Nullpunkt und Höhe eingestellt? Schutzbrille auf?",
                                        "Send %1 lines from “%2” (about %3)? The spindle speed stays limited to your setting.\n\nLaser unplugged? Zero point "
                                        "and height set? Safety glasses on?")
                                    : L("%1 Zeilen aus „%2“ unverändert senden (etwa %3)?\n\nSchutzbrille auf? Material fokussiert?",
                                        "Send %1 lines from “%2” unchanged (about %3)?\n\nSafety glasses on? Material in focus?"))
                                  .arg(l.size())
                                  .arg(QFileInfo(f).fileName(), hms(s))) == QMessageBox::Yes) {
        l << (mill ? "M5" : "M5S0");
        if (options().returnHome && !mill) // foreign files end where they want
            l << "G90" << "G0X0Y0";
        launch(l, s);
    }
}

double MainWindow::focusPercent() const { return focusS->value() / 10.0; }
void MainWindow::setFocusUi(bool on) {
    bFocus->setChecked(on);
    bFocus->setText(on ? L("Fokuslicht ausschalten  (%1 s)", "Switch focus light off  (%1 s)").arg(focusLeft)
                       : L("Fokuslicht einschalten", "Switch focus light on"));
    cv->beam = on;
    cv->update();
}
void MainWindow::jog(int dx, int dy, bool down) {
    jogHeld = down;
    if (!mc.isOpen() || mc.jobActive())
        return;
    double s = stepBox->currentData().toDouble();
    cfg.setValue("jogStep", stepBox->currentIndex());
    cfg.setValue("jogF", jogF->value());
    bool cont = s == 0;
    if (!down) {
        if (cont)
            mc.cancelJog();
        return;
    }
    bool old = mc.versionTimes10() < 11;
    if (cont)
        s = old ? 10 : 2000;
    if (cont && !old && gs(grbl, 20, 0) != 0)
        s = 0.0; // soft limits: compute the free way below
    double x = dx * s, y = dy * s;
    if (cont && s == 0) {
        double lx = gs(grbl, 130, 200), ly = gs(grbl, 131, 200);
        auto room = [](int d, double p, double l) { return d == 0 ? 1e9 : d > 0 ? -p - 1 : p + l - 1; };
        double r = qMin(room(dx, st.mx, lx), room(dy, st.my, ly));
        if (r <= 0)
            return;
        x = dx * r;
        y = dy * r;
    }
    QByteArray m;
    if (dx)
        m += "X" + QByteArray::number(x, 'f', 3);
    if (dy)
        m += "Y" + QByteArray::number(y, 'f', 3);
    QByteArray f = "F" + QByteArray::number(jogF->value(), 'f', 0);
    if (old) {
        mc.command("G91G1" + m + f + "S0");
        mc.command("G90");
    } else
        mc.command("$J=G91G21" + m + f);
}
void MainWindow::jogZ(int dir, bool down) {
    jogHeld = down;
    if (!mc.isOpen() || mc.jobActive())
        return;
    double s = stepZ->currentData().toDouble();
    cfg.setValue("jogStepZ", stepZ->currentIndex());
    cfg.setValue("jogFz", jogFz->value());
    bool cont = s == 0, old = mc.versionTimes10() < 11;
    if (!down) {
        if (cont && !old)
            mc.cancelJog();
        return;
    }
    if (cont) {
        double range = gs(grbl, 132, 50);
        s = old ? 1 : qBound(1.0, range, 200.0); // never further than the axis is long, even if the USB cable is pulled
        if (!old && gs(grbl, 20, 0) != 0)
            s = qMin(s, dir > 0 ? -st.mz - 0.1 : st.mz + range - 0.1);
        if (s <= 0)
            return;
    }
    QByteArray m = "Z" + QByteArray::number(dir * s, 'f', 3) + "F" + QByteArray::number(jogFz->value(), 'f', 0);
    if (old) {
        mc.command("G91G1" + m + (mc.focusOn() ? "" : "S0"));
        mc.command("G90");
    } else
        mc.command("$J=G91G21" + m);
}
void MainWindow::sendOverrides(bool) { mc.setOverrides(ovS->value(), ovP->value()); }
void MainWindow::updateState() {
    bool c = mc.isOpen(), job = mc.jobActive(), idle = c && st.base() == "Idle" && !job, al = c && st.base() == "Alarm";
    static const QMap<QString, QPair<const char *, const char *>> t{
        {"Idle", {"Bereit", "Ready"}},        {"Run", {"Arbeitet", "Working"}},       {"Hold", {"Pause", "Paused"}},
        {"Jog", {"Bewegt sich", "Moving"}},   {"Alarm", {"Gesperrt", "Locked"}},      {"Home", {"Referenzfahrt", "Homing"}},
        {"Door", {"Tür offen", "Door open"}}, {"Check", {"Prüfmodus", "Check mode"}}, {"Sleep", {"Schläft", "Asleep"}}};
    auto x = t.value(st.base(), {"", ""});
    lState->setText(!c                   ? L("Nicht verbunden", "Not connected")
                    : st.state.isEmpty() ? L("Verbunden", "Connected")
                                         : L(x.first, x.second) + (grblVersion.isEmpty() ? "" : "  ·  GRBL " + grblVersion));
    lState->setProperty("kind", !c ? "off" : al ? "bad" : idle ? "ok" : "busy");
    lState->style()->polish(lState);
    if (!c)
        lPos->setText("X –  Y –  Z –");
    gFocus->setEnabled(idle || mc.focusOn());
    gJog->setEnabled(c && !job);
    bUnlock->setEnabled(al);
    bHome->setEnabled(c && !job && gs(grbl, 22, 0) != 0);
    bFrame->setEnabled(idle);
    bStart->setEnabled(idle);
    bPause->setEnabled(job);
    bPause->setText(paused ? L("Weiter", "Resume") : L("Pause", "Pause"));
    bStop->setEnabled(c);
    for (QWidget *w : std::initializer_list<QWidget *>{ovP, ovS})
        w->setEnabled(job && mc.versionTimes10() >= 11);
    port->setEnabled(!mc.isRunning());
    baudBox->setEnabled(!mc.isRunning());
    updateMillState(idle);
}

void MainWindow::materials(int a) {
    QJsonObject j = QJsonDocument::fromJson(cfg.value("materials").toByteArray()).object();
    Obj *o = a ? current() : nullptr;
    if (a == 1 && o) {
        bool ok;
        QString n = QInputDialog::getText(this, L("Material merken", "Save material"),
                                          L("Name, z. B. „Pappel 3 mm schneiden“", "Name, e.g. “Poplar 3 mm cut”"),
                                          QLineEdit::Normal, mat->currentIndex() > 0 ? mat->currentText() : QString(), &ok)
                        .trimmed();
        if (!ok || n.isEmpty())
            return;
        j[n] = QJsonObject{{"power", o->p.power}, {"minPower", o->p.minPower}, {"speed", o->p.speed},    {"passes", o->p.passes},
                           {"lpmm", o->p.lpmm},   {"air", o->p.air},           {"dynamic", o->p.dynamic}};
    } else if (a == 2) {
        if (mat->currentIndex() < 1)
            return;
        j.remove(mat->currentText());
    } else if (a == 3) {
        auto m = j[mat->currentText()].toObject();
        if (m.isEmpty() || !o)
            return;
        snapshot();
        for (auto &q : doc)
            if (cv->sel.contains(q.id) && q.kind != Obj::Program) {
                q.p.power = m["power"].toDouble();
                q.p.minPower = m["minPower"].toDouble();
                q.p.speed = m["speed"].toDouble();
                q.p.passes = m["passes"].toInt(1);
                q.p.lpmm = m["lpmm"].toDouble(8);
                q.p.air = m["air"].toBool();
                q.p.dynamic = m["dynamic"].toBool(true);
            }
        touch();
        loadProps();
        return;
    }
    cfg.setValue("materials", QJsonDocument(j).toJson(QJsonDocument::Compact));
    QString cur = mat->currentText();
    mat->clear();
    mat->addItem(L("Material wählen …", "Choose material …"));
    mat->addItems(j.keys());
    if (a == 1)
        mat->setCurrentIndex(qMax(0, mat->findText(cur)));
}
void MainWindow::setupUsb() {
#ifndef Q_OS_WIN
    if (QMessageBox::question(
            this, L("USB-Zugriff", "USB access"),
            L("Es wird eine Regel eingerichtet, mit der angemeldete Benutzer auf Laser mit CH340-, CP210x-, FTDI-, Arduino- und "
              "ESP32-Anschluss zugreifen dürfen. Dafür ist dein Passwort nötig.\n\nFortfahren?",
              "A rule will be installed that lets logged-in users access lasers with CH340, CP210x, FTDI, Arduino and ESP32 "
              "ports. Your password is required.\n\nContinue?")) != QMessageBox::Yes)
        return;
    QTemporaryFile t;
    if (!t.open())
        return;
    QFile r(":/70-gravinator.rules");
    if (!r.open(QIODevice::ReadOnly))
        return;
    t.write(r.readAll());
    t.flush();
    QProcess p;
    p.start("pkexec", {"sh", "-c",
                       "install -m 644 \"$1\" /etc/udev/rules.d/70-gravinator.rules && rm -f "
                       "/etc/udev/rules.d/70-open-engraver.rules && udevadm control --reload && udevadm "
                       "trigger --subsystem-match=tty",
                       "sh", t.fileName()});
    bool ok = p.waitForStarted() && p.waitForFinished(120000) && p.exitCode() == 0;
    QMessageBox::information(
        this, L("USB-Zugriff", "USB access"),
        ok ? L("Fertig. Bitte das USB-Kabel einmal aus- und wieder einstecken.",
               "Done. Please unplug the USB cable and plug it in again.")
           : L("Das hat nicht geklappt. Alternative im Terminal:\n\nsudo usermod -aG dialout $USER\n\nDanach ab- und wieder "
               "anmelden.",
               "That did not work. Alternative in a terminal:\n\nsudo usermod -aG dialout $USER\n\nThen log out and in again."));
#endif
}
// Without homing GRBL calls the place where it is switched on machine position 0, but keeps the distance to the zero point from
// before. So the zero point jumps whenever the head was not where it had been at the last start. The program therefore remembers
// where the head stood and tells the controller after connecting.
void MainWindow::keepPosition(const MachineStatus &s) {
    if (s.base() == "Home")
        zeroPending = false; // homing finds the real position, the stored zero point is right again
    if (zeroPending) {
        if (s.base() != "Idle" || grbl.isEmpty() || mc.jobActive())
            return;
        zeroPending = false;
        const bool restarted = std::fabs(s.mx) < 1e-4 && std::fabs(s.my) < 1e-4 && std::fabs(s.mz) < 1e-4;
        const bool known = cfg.contains("posX");
        if (restarted && known && cfg.value("posValid").toBool()) {
            QByteArray l = "G10L20P1";
            for (auto [a, k] : {std::pair{"X", "posX"}, std::pair{"Y", "posY"}, std::pair{"Z", "posZ"}})
                l += a + QByteArray::number(cfg.value(k).toDouble(), 'f', 3);
            mc.command(l);
            zeroXY = zeroRestored = cfg.value("posZero").toBool();
            statusBar()->showMessage(L("Nullpunkt vom letzten Mal übernommen. Wurde der Kopf von Hand verschoben, bitte neu setzen.",
                                       "Zero point taken over from last time. If the head was moved by hand, please set it again."),
                                     15000);
            updateState();
            if (zeroRestored && !mill && std::hypot(cfg.value("posX").toDouble(), cfg.value("posY").toDouble()) > 0.05)
                QTimer::singleShot(400, this, [this] { homeAfterConnect(); });
            return; // the next report already counts from there
        }
        if (restarted && known)
            statusBar()->showMessage(L("Die Verbindung brach zuletzt während einer Fahrt ab. Bitte den Nullpunkt neu setzen.",
                                       "The connection was lost during a movement last time. Please set the zero point again."),
                                     20000);
    }
    const bool still = s.base() == "Idle";
    if (still) {
        for (auto [v, k] : {std::pair{s.wx, "posX"}, std::pair{s.wy, "posY"}, std::pair{s.wz, "posZ"}})
            if (!cfg.contains(k) || std::fabs(cfg.value(k).toDouble() - v) > 4e-4)
                cfg.setValue(k, v);
        if (cfg.value("posZero").toBool() != zeroXY)
            cfg.setValue("posZero", zeroXY);
    }
    // while it moves the stored place is not true
    if ((still || s.base() == "Run" || s.base() == "Jog") && cfg.value("posValid").toBool() != still) {
        cfg.setValue("posValid", still);
        cfg.sync();
    }
}
// The machine only starts to move by itself if the user has agreed to that
void MainWindow::homeAfterConnect() {
    const int how = cfg.value("homeOnConnect", 0).toInt(); // 0 ask, 1 always, 2 never
    auto ready = [this] { return mc.isOpen() && !mill && zeroRestored && !mc.jobActive() && !mc.focusOn() && st.base() == "Idle"; };
    if (how == 2 || !ready())
        return;
    if (how == 0) {
        QMessageBox m(this);
        m.setIcon(QMessageBox::Question);
        m.setWindowTitle(L("Zum Nullpunkt fahren", "Go to the zero point"));
        m.setText(L("Der Nullpunkt vom letzten Mal ist wiederhergestellt. Soll der Laserkopf jetzt dorthin fahren?",
                    "The zero point from last time is restored. Should the laser head move there now?"));
        m.setInformativeText(L("Der Weg muss frei sein. Der Laser bleibt dabei aus.", "The way must be clear. The laser stays off."));
        auto *yes = m.addButton(L("Hinfahren", "Move there"), QMessageBox::AcceptRole);
        m.addButton(L("Nein", "No"), QMessageBox::RejectRole);
        auto *ask = new QCheckBox(L("Beim Verbinden immer automatisch hinfahren", "Always move there automatically after connecting"));
        m.setCheckBox(ask);
        m.exec();
        if (m.clickedButton() != yes)
            return;
        if (ask->isChecked())
            cfg.setValue("homeOnConnect", 1);
        if (!ready())
            return;
    }
    mc.command("M5S0");
    mc.command("G21G90G0X0Y0");
}
void MainWindow::setZeroHere() {
    mc.command("G10L20P1X0Y0");
    zeroXY = true;
    zeroRestored = false;
    updateState();
}
// one work area for laser and router
void MainWindow::setBed(QSizeF s) {
    if (s != cv->bed)
        cfg.setValue("bedUser", true); // chosen by the user: the controller's value no longer replaces it
    cv->bed = s;
    cfg.setValue("bedW", s.width());
    cfg.setValue("bedH", s.height());
    syncStock();
}
void MainWindow::prefs() {
    if (mill)
        return millPrefs();
    QDialog d(this);
    d.setWindowTitle(L("Gravinator – Einstellungen für den Laser", "Gravinator – preferences for the laser"));
    auto *f = new QFormLayout(&d);
    auto *bw = dsp(10, 5000, 1, " mm"), *bh = dsp(10, 5000, 1, " mm"), *os = dsp(0, 50, 2, " mm", 0.5),
         *so = dsp(-2, 2, 3, " mm", 0.01), *tl = dsp(0.001, 0.2, 3, " mm", 0.001);
    auto *om = new QComboBox;
    om->addItems({L("Automatisch (aus Tempo und Beschleunigung)", "Automatic (from speed and acceleration)"),
                  L("Fester Wert", "Fixed value"), L("Aus", "Off")});
    auto *sn = new QCheckBox(L("Zeilenabstand auf ganze Motorschritte runden", "Round line spacing to whole motor steps")),
         *in = new QCheckBox(L("Innere Formen zuerst schneiden", "Cut inner shapes first"));
    auto *fs = new QSpinBox;
    fs->setRange(10, 900);
    fs->setSuffix(" s");
    auto *la = new QComboBox;
    la->addItem(L("Wie das System", "System default"), "");
    la->addItem("Deutsch", "de");
    la->addItem("English", "en");
    auto *pf = new QComboBox;
    pf->addItem(L("Automatisch", "Automatic"), "");
    pf->addItem("Wayland", "wayland");
    pf->addItem("X11", "xcb");
    pf->setCurrentIndex(qMax(0, pf->findData(cfg.value("platform", "").toString())));
    pf->setToolTip(L("Nur umstellen, wenn es mit der automatischen Wahl Anzeigeprobleme gibt",
                     "Change this only if the automatic choice causes display problems"));
    bw->setValue(cv->bed.width());
    bh->setValue(cv->bed.height());
    JobOptions o = options();
    om->setCurrentIndex(o.overscanMode);
    os->setValue(o.overscan);
    so->setValue(o.scanOffset);
    tl->setValue(o.tolerance);
    sn->setChecked(o.snapPitch);
    in->setChecked(o.innerFirst);
    auto *rh = new QCheckBox(L("Nach Gravur und Rahmen zum Nullpunkt zurückfahren", "Return to the origin after engraving and tracing the frame"));
    rh->setObjectName("returnHome");
    auto *hc = new QComboBox;
    hc->setObjectName("homeOnConnect");
    hc->addItems({L("Nachfragen", "Ask"), L("Immer", "Always"), L("Nie", "Never")});
    hc->setCurrentIndex(qBound(0, cfg.value("homeOnConnect", 0).toInt(), 2));
    rh->setToolTip(
        L("Schaltet nach dem letzten Durchgang den Laser aus und fährt im Eilgang zum Nullpunkt unten links. Z bleibt stehen.",
          "Switches the laser off after the last pass and moves rapidly to the origin at the bottom left. Z stays put."));
    rh->setChecked(o.returnHome);
    fs->setValue(cfg.value("focusSec", 120).toInt());
    la->setCurrentIndex(qMax(0, la->findData(cfg.value("lang", "").toString())));
    so->setToolTip(L("Wenn Linien auf dem Hin- und Rückweg nicht übereinander liegen, hier den Versatz ausgleichen",
                     "If lines of both directions do not match up, compensate the shift here"));
    f->addRow(L("Arbeitsfläche Breite", "Work area width"), bw);
    f->addRow(L("Arbeitsfläche Tiefe", "Work area depth"), bh);
    f->addRow(new QLabel(L("Die Arbeitsfläche gilt für Laser und Fräse gemeinsam.", "The work area is shared by laser and router.")));
    f->addRow(L("Anlaufweg beim Füllen", "Run-up when filling"), om);
    f->addRow(L("Fester Anlaufweg", "Fixed run-up"), os);
    f->addRow(L("Versatz der Rückzeilen", "Shift of reverse lines"), so);
    f->addRow(L("Kurvengenauigkeit", "Curve accuracy"), tl);
    f->addRow(sn);
    f->addRow(in);
    f->addRow(rh);
    f->addRow(L("Beim Verbinden zum Nullpunkt fahren", "Go to the origin after connecting"), hc);
    f->addRow(L("Fokuslicht aus nach", "Focus light off after"), fs);
    f->addRow(L("Sprache", "Language"), la);
#ifdef Q_OS_WIN
    pf->setParent(&d);
    pf->hide(); // only Linux has a choice here
#else
    f->addRow(L("Anzeige (nach Neustart)", "Display (after restart)"), pf);
#endif
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    f->addRow(bb);
    connect(bb, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    if (!d.exec())
        return;
    setBed({bw->value(), bh->value()});
    cfg.setValue("osMode", om->currentIndex());
    cfg.setValue("osMm", os->value());
    cfg.setValue("scanOff", so->value());
    cfg.setValue("tol", tl->value());
    cfg.setValue("snap", sn->isChecked());
    cfg.setValue("inner", in->isChecked());
    cfg.setValue("returnHome", rh->isChecked());
    cfg.setValue("homeOnConnect", hc->currentIndex());
    cfg.setValue("focusSec", fs->value());
    cfg.setValue("platform", pf->currentData());
    if (la->currentData().toString() != cfg.value("lang", "").toString())
        QTimer::singleShot(0, qApp, [this, c = la->currentData().toString()] { setLanguage(c); });
    if (cv->preview)
        setPreview(true);
    cv->update();
}
void MainWindow::about() {
    QMessageBox m(this);
    m.setWindowTitle("Gravinator");
    m.setIconPixmap(windowIcon().pixmap(64, 64));
    m.setTextFormat(Qt::RichText);
    m.setText(
        QString::fromUtf8("<h3>Gravinator %1</h3><p>© 2026 Sascha Pape</p><p>%2</p><p>%3</p><p>%4</p>")
            .arg(QApplication::applicationVersion(),
                 L("Freie Software zum Gravieren und Schneiden mit GRBL-Lasern, mit Carvinator zum Fräsen auf der CNC. Lizenz: GPL 3 oder neuer.",
                   "Free software for engraving and cutting with GRBL lasers, with Carvinator for milling on the CNC. License: GPL 3 or later."),
                 L("Enthält GRBL 1.1h von Sungeun K. Jeon und Simen Svale Skogsrud (GPL 3). Oberfläche mit Qt (LGPL 3). "
                     "Fräsbahnen mit Clipper2 von Angus Johnson (Boost), Tiefen-KI Depth Anything V2 Small (Apache 2.0).",
                   "Includes GRBL 1.1h by Sungeun K. Jeon and Simen Svale Skogsrud (GPL 3). Interface made with Qt (LGPL 3). "
                     "Tool paths with Clipper2 by Angus Johnson (Boost), depth AI Depth Anything V2 Small (Apache 2.0)."),
                 L("Anzeige: ", "Display: ") + (QGuiApplication::platformName() == "windows"            ? "Windows"
                                                : QGuiApplication::platformName().startsWith("wayland") ? "Wayland"
                                                                                                        : "X11")));
    auto *cf = m.addButton(L("Kaffee spendieren", "Donate a coffee"), QMessageBox::ActionRole);
    m.setDefaultButton(m.addButton(QMessageBox::Ok));
    m.exec();
    if (m.clickedButton() == cf)
        donate();
}
void MainWindow::closeEvent(QCloseEvent *e) {
    if (mc.jobActive() && QMessageBox::question(this, "Gravinator",
                                                L("Die Maschine arbeitet noch. Auftrag abbrechen und beenden?",
                                                  "The machine is still working. Stop the job and quit?")) != QMessageBox::Yes) {
        e->ignore();
        return;
    }
    if (!maySave()) {
        e->ignore();
        return;
    }
    wantClose = true;
    mc.close();
    keepAwake(false);
    cfg.setValue("geo", saveGeometry());
    cfg.setValue("startMode", startBox->currentIndex());
    cfg.setValue("frameBeam", frameBeam->isChecked());
    e->accept();
}
