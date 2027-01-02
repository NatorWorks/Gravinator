// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Sascha Pape
#pragma once
#include "canvas.h"
#include "machine.h"
#include "mill.h"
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
class QButtonGroup;
class QVBoxLayout;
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

    bool mill = false; // router instead of laser
    void setMill(bool on);
    MillOptions millOptions() const;

#ifdef OE_SELFTEST
    Canvas *cv_() { return cv; }
    bool zeroZ_() const { return zeroZ; }
    QVector<QByteArray> limitSpindle_(const QVector<QByteArray> &l) const { return limitSpindle(l); }
    friend void uiMill(MainWindow *);
    friend void uiShots(MainWindow *);
#endif

  protected:
    void closeEvent(QCloseEvent *) override;

  private:
    void buildUi();
    void rebuild();
    // milling, see millpanel.cpp
    void buildMillLeft(QVBoxLayout *v);
    void buildMillObj(QVBoxLayout *v);
    void buildMillRight(QVBoxLayout *v);
    void buildMillJob(QVBoxLayout *v);
    void millDefaults(Obj &o, int op) const;
    void loadMill();
    void applyMill(QObject *src);
    void millChanged();
    void updateMillState(bool idle);
    bool makeMillJob();
    bool millPreview(bool on);
    bool heightDialog(const MillStep *s, int step, int of);
    void startMill();
    void nextMill();
    void millDone(bool ok);
    void millFrame();
    void spindleTest();
    void exportMill();
    void reliefAi();
    void ownTools();
    void millPrefs();
    QByteArray millUp() const; // to the safe height
    void setBed(QSizeF s);
    void setZeroHere();
    void homeAfterConnect();
    void keepPosition(const MachineStatus &s);
    bool zeroPending = false, zeroRestored = false;
    void syncStock(); // no own size chosen: the workpiece is as large as the work area
    void millGuide();
    void openBoard(const QStringList &files);
    void restoreLaserMode();
    bool ensureMillMode();
    bool millLift();
    QVector<QByteArray> limitSpindle(QVector<QByteArray> l) const;
    MillJob millJob;
    int millIdx = 0;
    bool millRun = false, zeroXY = false, zeroZ = false, zAgain = false;
    QString zTool; // the bit the height was set for
    QGroupBox *gStock, *gMill, *gZero;
    QComboBox *millMat, *toolB, *fineB;
    QDoubleSpinBox *sW, *sH, *sT, *deep, *feedS, *stepS;
    QSpinBox *lanesB;
    QCheckBox *thru, *tabsC, *invC;
    QButtonGroup *opGroup;
    QLabel *lPick, *lDeep, *lFine, *lLanes, *lZero, *lMill, *lOvPn;
    QWidget *millForm, *millJobW;
    QPushButton *aiB, *bXY, *bHeight, *bSpin, *bZero, *bZ0;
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
