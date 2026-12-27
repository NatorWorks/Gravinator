// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Sascha Pape
#pragma once
#include "canvas.h"
#include "machine.h"
#include "model.h"
#include "toolpath.h"
#include <QMainWindow>
#include <QProcess>
#include <QSettings>
class QLabel;
class QPushButton;
class QComboBox;
class QDoubleSpinBox;
class QSpinBox;
class QCheckBox;
class QSlider;
class QListWidget;
class QGroupBox;
class QProgressBar;
class QPlainTextEdit;
class QLineEdit;
class QToolBar;
class QDockWidget;
class QTimer;

struct Release;

class MainWindow : public QMainWindow {
    Q_OBJECT
  public:
    MainWindow();
    bool firstStart = false;
    void openFiles(const QStringList &f);
    JobOptions options() const;
    Machine mc;
    GrblSettings grbl;
    Doc doc;
    QSettings cfg;
    QString grblVersion;
    MachineStatus st;
    QString portName() const;
    int baud() const;
    void addObjects(const Doc &d, bool place = true);
    void connectLaser();
    void setLanguage(const QString &lang); // takes effect at once, the connection stays open

  protected:
    void closeEvent(QCloseEvent *) override;

  private:
    void buildUi();
    void buildMenus();
    QWidget *buildLeft();
    QWidget *buildRight();
    void buildConsole();
    void refreshPorts();
    void refreshList();
    void loadProps();
    void applyProps(QObject *src);
    void updateState();
    void touch();
    void snapshot();
    void undo();
    void redo();
    void addText(bool edit);
    void addShape(int kind);
    void removeSel();
    void duplicate();
    void arrange(int what);
    void traceSel();
    bool save(bool as);
    void openProject();
    void newProject();
    bool maySave();
    void exportGcode();
    void importDialog();
    void setPreview(bool on);
    void startJob();
    void frame();
    void sendRaw();
    void launch(const QVector<QByteArray> &l, double secs);
    void jog(int dx, int dy, bool pressed);
    bool jogHeld = false;
    void jogZ(int dir, bool pressed);
    void setFocusUi(bool on);
    void sendOverrides(bool power);
    void setupUsb();
    void keepAwake(bool on);
    void prefs();
    void about();
    void donate();
    void offerUpdate(const Release &r);
    void materials(int action);
    Obj *current();
    double focusPercent() const;
    bool ensureLaserMode();
    Canvas *cv;
    Toolpath prev;
    QVector<Doc> undoSt, redoSt;
    QString file;
    bool dirty = false, loading = false;
    // left
    QListWidget *list;
    QGroupBox *gGeo, *gLaser, *gImg;
    QDoubleSpinBox *X, *Y, *W, *H, *R;
    QCheckBox *lockAsp;
    QComboBox *op, *imgMode, *mat;
    QDoubleSpinBox *pw, *pmin, *spd, *lpmm, *ang;
    QSlider *pwS;
    QSpinBox *passes;
    QCheckBox *cross, *bidir, *dyn, *air, *inv;
    QSlider *bri, *con, *thr, *gam;
    QLabel *lPmin, *lLp, *lAng, *lThr, *lSpd, *lDyn, *lOp;
    QPushButton *bText, *bTrace;
    // right
    QComboBox *port, *baudBox, *stepBox, *stepZ, *startBox;
    QPushButton *bConn, *bFocus, *bStart, *bPause, *bStop, *bFrame, *bUnlock, *bHome;
    QLabel *lState, *lPos, *lFocusV, *lTime, *lOvP, *lOvS;
    QSlider *focusS, *ovP, *ovS;
    QDoubleSpinBox *jogF, *jogFz;
    QCheckBox *frameBeam;
    QProgressBar *bar;
    QGroupBox *gJog, *gJob, *gFocus;
    QVector<QWidget *> idleOnly;
    QPlainTextEdit *con_;
    QLineEdit *cmd;
    QDockWidget *dock;
    QSlider *simS;
    QWidget *simBar;
    QLabel *simL;
    QAction *aPrev, *aUndo, *aRedo;
    QTimer *tick;
    qint64 jobStart = 0;
    double jobSecs = 0;
    int focusLeft = 0;
    bool paused = false, wantClose = false;
    QProcess inhibit;
};
