// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Sascha Pape
#pragma once
#include "common.h"
#include "serial.h"
#include <QThread>
#include <QMutex>
#include <QElapsedTimer>
#include <QQueue>
#include <QVector>
#include <atomic>

struct MachineStatus {
    QString state; // Idle, Run, Hold:0, Jog, Alarm, Home, Check, Door ...
    double mx = 0, my = 0, mz = 0, wx = 0, wy = 0, wz = 0;
    double feed = 0, spindle = 0;
    int ovFeed = 100, ovSpindle = 100;
    QString pins;
    QString base() const { return state.section(':', 0, 0); }
};
Q_DECLARE_METATYPE(MachineStatus)
Q_DECLARE_METATYPE(GrblSettings)

// Owns the connection. All I/O runs in its own thread, so a busy user interface can never starve the laser.
class Machine : public QThread {
    Q_OBJECT
  public:
    explicit Machine(QObject *p = nullptr);
    ~Machine() override;
    void open(const QString &port, int baud); // baud 0 = detect
    void close();
    bool isOpen() const { return m_ready; }
    // interactive command, ignored while a job runs
    void command(const QByteArray &line);
    void realtime(char c);
    void cancelJog(); // repeats until the head really stands still
    void startJob(const QVector<QByteArray> &lines);
    void pause();
    void resume();
    void stop();      // hold, wait for standstill, then reset: keeps the position
    void emergency(); // immediate reset
    void focus(bool on, double percent = 1.0, int timeoutSec = 120);
    void setOverrides(int feed, int power) {
        ovF = feed;
        ovS = power;
    } // percent, 10..200
    void setMill(bool on) { m_mill = on; } // a paused router keeps its spindle running
    bool focusOn() const { return m_focus; }
    bool jobActive() const { return m_job; }
    int versionTimes10() const { return m_ver; } // 11 = GRBL 1.1
  signals:
    void opened(QString version);
    void closed(QString reason);
    void info(QString text);
    void statusChanged(MachineStatus s);
    void rx(QString line);
    void tx(QString line);
    void settingsRead(GrblSettings s);
    void progress(int done, int total);
    void jobDone(bool ok, QString message);
    void alarm(int code);
    void focusChanged(bool on);

  protected:
    void run() override;

  private:
    struct Flight {
        int len;
        int job;
        bool sync;
    };
    struct Req {
        enum K { Cmd, Rt, JogStop, Job, Pause, Resume, Stop, Emerg, FocusOn, FocusOff } k;
        QByteArray data;
        QVector<QByteArray> lines;
        double v = 0;
        int t = 0;
    };
    void post(Req r);
    void wake();
    bool handshake();
    void handleReq(Req &r);
    void handleLine(const QByteArray &l);
    void parseStatus(const QByteArray &l);
    void pump();
    void write(const QByteArray &d);
    void failJob(const QString &m);
    void setFocusState(bool on);
    void lost(const QString &why);

    QMutex mx;
    QQueue<Req> reqs;
    Waker waker;
    QString portName;
    int baudWanted = 115200;
    std::atomic<bool> quit{false}, m_ready{false}, m_focus{false}, m_job{false}, m_mill{false};
    std::atomic<int> m_ver{0}, ovF{100}, ovS{100};
    int curF = 100, curS = 100;
    qint64 ovAt = 0;
    int fd = -1;
    bool dead = false;
    QString deadWhy;
    QByteArray in, out;
    QQueue<QByteArray> cmds;
    QQueue<Flight> fl;
    int flBytes = 0, rxSize = 128;
    QVector<QByteArray> job;
    int jobNext = 0, jobAcked = 0, idleSeen = 0;
    GrblSettings settings, incoming;
    MachineStatus st;
    double wco[3] = {0, 0, 0};
    double unit = 1;
    QElapsedTimer clock;
    qint64 lastPoll = 0, lastStat = 0, focusUntil = 0, stopAt = 0, lastProg = 0;
    bool jogStop = false, woken = true;
    qint64 lastAck = 0;
    qint64 jogStopAt = 0;
    bool stopping = false, holdLaserSent = false, booted = false;
    QString version;
};
