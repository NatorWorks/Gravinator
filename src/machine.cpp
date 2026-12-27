// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Sascha Pape
#include "machine.h"
#include "serial.h"
#include <QMutexLocker>
#include <QRegularExpression>

static QString errText(int n) {
    static const QMap<int, const char *> de{{1, "Befehlsbuchstabe erwartet"},
                                            {2, "Ungültige Zahl"},
                                            {3, "Unbekannter $-Befehl"},
                                            {5, "Referenzfahrt ist nicht aktiviert ($22)"},
                                            {8, "Nur im Ruhezustand möglich"},
                                            {9, "Gesperrt: erst entsperren oder Referenzfahrt"},
                                            {10, "Soft-Limits brauchen Referenzfahrt"},
                                            {11, "Zeile zu lang"},
                                            {15, "Ziel liegt außerhalb des Arbeitsbereichs"},
                                            {16, "Ungültiger Jog-Befehl"},
                                            {17, "Lasermodus braucht PWM-Ausgang"},
                                            {20, "Nicht unterstützter G-Code"},
                                            {22, "Vorschub fehlt"},
                                            {33, "Ungültiges Bewegungsziel"}};
    static const QMap<int, const char *> en{{1, "Expected command letter"},
                                            {2, "Bad number format"},
                                            {3, "Unknown $ command"},
                                            {5, "Homing is not enabled ($22)"},
                                            {8, "Only possible when idle"},
                                            {9, "Locked: unlock or home first"},
                                            {10, "Soft limits need homing"},
                                            {11, "Line too long"},
                                            {15, "Target exceeds machine travel"},
                                            {16, "Invalid jog command"},
                                            {17, "Laser mode needs PWM output"},
                                            {20, "Unsupported G-code"},
                                            {22, "Feed rate missing"},
                                            {33, "Invalid motion target"}};
    const char *t = (g_english ? en : de).value(n, nullptr);
    return t ? QString::fromUtf8(t) : QString();
}

Machine::Machine(QObject *p) : QThread(p) {}
Machine::~Machine() { close(); }
void Machine::wake() { waker.wake(); }
void Machine::post(Req r) {
    {
        QMutexLocker l(&mx);
        reqs.enqueue(std::move(r));
    }
    wake();
}

void Machine::open(const QString &port, int baud) {
    close();
    portName = port;
    baudWanted = baud;
    quit = false;
    {
        QMutexLocker l(&mx);
        reqs.clear();
    }
    start(QThread::HighPriority);
}
void Machine::close() {
    if (!isRunning())
        return;
    quit = true;
    wake();
    wait(8000);
}
void Machine::command(const QByteArray &l) { post({Req::Cmd, l, {}}); }
void Machine::realtime(char c) { post({Req::Rt, QByteArray(1, c), {}}); }
void Machine::cancelJog() { post({Req::JogStop, {}, {}}); }
void Machine::startJob(const QVector<QByteArray> &l) {
    m_job = true;
    post({Req::Job, {}, l});
}
void Machine::pause() { post({Req::Pause, {}, {}}); }
void Machine::resume() { post({Req::Resume, {}, {}}); }
void Machine::stop() { post({Req::Stop, {}, {}}); }
void Machine::emergency() { post({Req::Emerg, {}, {}}); }
void Machine::focus(bool on, double pct, int t) {
    Req r{on ? Req::FocusOn : Req::FocusOff, {}, {}};
    r.v = pct;
    r.t = t;
    post(r);
}

void Machine::lost(const QString &why) {
    if (!dead) {
        dead = true;
        deadWhy = why;
    }
}
void Machine::write(const QByteArray &d) {
    out += d;
    while (!out.isEmpty() && fd >= 0) {
        int n = portWrite(fd, out.constData(), out.size());
        if (n > 0)
            out.remove(0, n);
        else if (n < 0) {
            lost(L("Verbindung zur Maschine verloren", "Connection to the machine lost"));
            return;
        } else
            return; // rest goes out as soon as the port is writable
    }
}
void Machine::setFocusState(bool on) {
    if (m_focus != on) {
        m_focus = on;
        emit focusChanged(on);
    }
}
void Machine::failJob(const QString &m) {
    if (!m_job)
        return;
    m_job = false;
    job.clear();
    emit jobDone(false, m);
}

// Waits for the GRBL greeting. Boards without auto reset are asked with a soft reset.
bool Machine::handshake() {
    QVector<int> bauds;
    bool tcp = isNetworkPort(portName);
    if (baudWanted || tcp)
        bauds << (baudWanted ? baudWanted : 115200);
    else
        bauds << 115200 << 9600 << 57600 << 250000 << 230400 << 38400 << 19200 << 921600;
    for (int b : bauds) {
        QString err;
        if (fd >= 0)
            closePort(fd);
        fd = openPort(portName, b, &err);
        if (fd < 0) {
            deadWhy = err;
            return false;
        }
        emit info(L("Suche GRBL mit %1 Baud …", "Looking for GRBL at %1 baud …").arg(b));
        if (!tcp)
            pulseReset(fd);
        in.clear();
        out.clear();
        QElapsedTimer t;
        t.start();
        bool asked = false;
        while (t.elapsed() < 5000 && !quit) {
            portWait(fd, false, 50);
            char buf[512];
            int n = portRead(fd, buf, sizeof buf);
            if (n > 0)
                in.append(buf, n);
            else if (n < 0) {
                deadWhy = L("Verbindung zur Maschine verloren", "Connection to the machine lost");
                return false;
            }
            int k = in.indexOf("Grbl ");
            if (k >= 0 && in.indexOf('\n', k) > 0) {
                in.remove(0, k);
                emit info({});
                return true;
            }
            if (!asked && t.elapsed() > 2600) {
                asked = true;
                char c = 0x18;
                portWrite(fd, &c, 1);
            }
        }
        if (quit)
            return false;
    }
    deadWhy = L("Kein GRBL gefunden. Ist die Maschine eingeschaltet und der richtige Anschluss gewählt?",
                "No GRBL found. Is the machine switched on and the right port selected?");
    return false;
}

void Machine::run() {
    dead = false;
    deadWhy.clear();
    fl.clear();
    flBytes = 0;
    cmds.clear();
    settings.clear();
    incoming.clear();
    st = {};
    wco[0] = wco[1] = wco[2] = 0;
    unit = 1;
    rxSize = 128;
    stopping = false;
    jogStop = false;
    booted = false;
    m_ver = 0;
    ovF = ovS = curF = curS = 100;
    m_job = false;
    job.clear();
    clock.start();
    lastPoll = lastStat = 0;
    if (!handshake()) {
        closePort(fd);
        fd = -1;
        emit closed(quit ? QString() : deadWhy);
        return;
    }
    while (!quit && !dead) {
        if (!portWait(fd, !out.isEmpty(), 20, &waker)) {
            lost(L("Verbindung zur Maschine verloren (USB getrennt?)", "Connection to the machine lost (USB unplugged?)"));
            break;
        }
        char buf[2048];
        int n;
        while ((n = portRead(fd, buf, sizeof buf)) > 0)
            in.append(buf, n);
        if (n < 0) {
            lost(L("Verbindung zur Maschine verloren", "Connection to the machine lost"));
            break;
        }
        int k;
        while ((k = in.indexOf('\n')) >= 0) {
            QByteArray l = in.left(k).trimmed();
            in.remove(0, k + 1);
            if (!l.isEmpty())
                handleLine(l);
        }
        for (;;) {
            Req r;
            {
                QMutexLocker l(&mx);
                if (reqs.isEmpty())
                    break;
                r = reqs.dequeue();
            }
            handleReq(r);
        }
        qint64 now = clock.elapsed();
        if (m_focus && now > focusUntil) {
            Req r{Req::FocusOff, {}, {}};
            handleReq(r);
            emit info(L("Fokuslaser automatisch ausgeschaltet", "Focus laser switched off automatically"));
        }
        if (stopping) {
            // $32=1 switches the beam off with the hold; reset only after standstill so no steps are lost
            bool still = st.state == "Hold:0" || st.base() == "Idle" || st.base() == "Alarm" ||
                         (m_ver < 11 && st.base() == "Hold" && now - stopAt > 1500);
            if ((still && now - stopAt > 150) || now - stopAt > 6000) {
                stopping = false;
                write(QByteArray(1, 0x18));
            }
        }
        if (jogStop) {
            if (idleSeen >= 2 && fl.isEmpty() && cmds.isEmpty() && woken)
                jogStop = false;
            else if (m_ver >= 11 && now - jogStopAt >= 40) {
                // GRBL 1.1h: a cancel arriving just as the move ends leaves it suspended while it reports "Idle".
                // Cycle start frees it and does nothing otherwise.
                bool idle = jogStopAt && st.base() == "Idle";
                write(QByteArray(1, idle ? '~' : char(0x85)) + '?');
                woken = idle;
                jogStopAt = now;
            }
        }
        // the same remedy if any command stays unanswered although the machine stands still
        if (m_ver >= 11 && !fl.isEmpty() && !stopping && st.base() == "Idle" && now - lastAck > 1500) {
            lastAck = now;
            write("~");
        }
        // GRBL keeps only one flag per override key, so the keys are sent one at a time
        if (booted && m_ver >= 11 && now - ovAt >= 20 && (curF != ovF || curS != ovS)) {
            ovAt = now;
            auto step = [&](int &cur, int want, int base) {
                int d = want - cur;
                if (!d)
                    return;
                int k = d >= 10 ? 1 : d <= -10 ? 2 : d > 0 ? 3 : 4;
                cur += k == 1 ? 10 : k == 2 ? -10 : k == 3 ? 1 : -1;
                write(QByteArray(1, char(base + k)));
            };
            step(curF, ovF, 0x90);
            step(curS, ovS, 0x99);
        }
        pump();
        if (booted && now - lastPoll >= (m_job ? 150 : 100)) {
            lastPoll = now;
            write("?");
        }
        if (booted && lastStat && now - lastStat > 6000)
            lost(L("Die Maschine antwortet nicht mehr", "The machine stopped responding"));
        if (m_job && jobNext == job.size() && fl.isEmpty() && idleSeen >= 2) {
            m_job = false;
            emit progress(job.size(), job.size());
            job.clear();
            emit jobDone(true, {});
        }
        if (!out.isEmpty())
            write({});
    }
    // leave the machine in a safe state
    if (!dead && fd >= 0) {
        if (m_job) {
            write("!");
            msleep(400);
        }
        if (m_job || m_focus || st.base() == "Jog" || st.base() == "Run") {
            write(QByteArray(1, 0x18));
            msleep(60);
        }
    }
    failJob(dead ? deadWhy : L("Verbindung getrennt", "Disconnected"));
    setFocusState(false);
    m_ready = false;
    closePort(fd);
    fd = -1;
    emit closed(dead ? deadWhy : QString());
}

// Moving Z with the focus light on is how motorized lasers are focused: these commands leave the beam as it is
static bool keepsBeam(const QByteArray &l) {
    for (const char *p : {"$$", "$I", "$J=G91G21Z", "G91G1Z", "G90", "G10L20P1Z0"})
        if (l.startsWith(p) && (l.size() == 3 || QByteArray(p) != "G90"))
            return true;
    return false;
}

void Machine::handleReq(Req &r) {
    switch (r.k) {
    case Req::Cmd:
        if (m_job)
            break;
        jogStop = false;
        if (m_focus && !keepsBeam(r.data)) {
            cmds.enqueue("M5S0");
            cmds.enqueue("G0");
            setFocusState(false);
        }
        cmds.enqueue(r.data);
        break;
    case Req::JogStop: // a cancel that overtakes its own jog command would be ignored by GRBL, so keep at it
        for (int i = cmds.size() - 1; i >= 0; --i)
            if (cmds[i].startsWith("$J"))
                cmds.removeAt(i);
        jogStop = true;
        jogStopAt = 0;
        idleSeen = 0;
        woken = m_ver < 11;
        break;
    case Req::Rt:
        write(r.data);
        break;
    case Req::Job:
        if (m_focus) {
            cmds.enqueue("M5S0");
            cmds.enqueue("G0");
            setFocusState(false);
        }
        job = r.lines;
        jobNext = jobAcked = 0;
        idleSeen = 0;
        m_job = true;
        emit progress(0, job.size());
        break;
    case Req::Pause:
        write("!");
        holdLaserSent = false;
        break;
    case Req::Resume:
        write("~");
        break;
    case Req::Stop:
        setFocusState(false);
        cmds.clear();
        if (stopping) {
            stopping = false;
            write(QByteArray(1, 0x18));
        } else {
            stopping = true;
            stopAt = clock.elapsed();
            write("!?");
            jobNext = job.size();
        }
        failJob(L("Auftrag abgebrochen", "Job stopped"));
        break;
    case Req::Emerg:
        cmds.clear();
        stopping = false;
        setFocusState(false);
        write(QByteArray(1, 0x18));
        failJob(L("Not-Stopp ausgelöst", "Emergency stop"));
        break;
    case Req::FocusOn: {
        if (m_mill)
            break;
        if (m_job || (st.base() != "Idle" && !m_focus)) {
            emit info(L("Fokuslaser geht nur im Ruhezustand", "The focus laser only works when idle"));
            break;
        }
        double smax = gs(settings, 30, 1000), s = qMax(r.v / 100.0 * smax, smax / 255.0);
        // G1 is required: in laser mode ($32=1) GRBL blocks the beam while G0 is active
        cmds.enqueue("G1F1000");
        cmds.enqueue("M3S" + QByteArray::number(s, 'f', smax < 1000 ? 2 : 1));
        focusUntil = clock.elapsed() + r.t * 1000LL;
        setFocusState(true);
        break;
    }
    case Req::FocusOff:
        if (m_focus) {
            cmds.enqueue("M5S0");
            cmds.enqueue("G0");
            setFocusState(false);
        }
        break;
    }
}

static bool isSync(const QByteArray &l) {
    // GRBL drops incoming bytes while it writes its EEPROM, so these lines travel alone
    if (l.startsWith("$J"))
        return false;
    if (l.startsWith('$'))
        return true;
    return l.contains("G10") || l.contains("G28.1") || l.contains("G30.1") || l.contains("G5");
}

void Machine::pump() {
    if (!booted || stopping)
        return;
    for (;;) {
        bool isJob = false;
        QByteArray l;
        if (!cmds.isEmpty())
            l = cmds.head();
        else if (m_job && jobNext < job.size()) {
            l = job[jobNext];
            isJob = true;
        } else
            return;
        bool sync = isSync(l);
        if (!fl.isEmpty() && (sync || fl.last().sync))
            return;
        // one byte of reserve, exactly like GRBL's own reference streamer
        if (flBytes + l.size() + 1 > rxSize - 1 && !fl.isEmpty())
            return;
        write(l + '\n');
        if (fl.isEmpty())
            lastAck = clock.elapsed();
        fl.enqueue({int(l.size()) + 1, isJob ? jobNext : -1, sync});
        flBytes += l.size() + 1;
        if (isJob)
            ++jobNext;
        else {
            cmds.dequeue();
            emit tx(QString::fromLatin1(l));
        }
        idleSeen = 0;
    }
}

void Machine::handleLine(const QByteArray &l) {
    if (l.startsWith('<')) {
        parseStatus(l);
        return;
    }
    bool ok = l == "ok", err = l.startsWith("error");
    if (ok || err) {
        if (fl.isEmpty())
            return;
        lastAck = clock.elapsed();
        Flight f = fl.dequeue();
        flBytes -= f.len;
        idleSeen = 0;
        if (f.job >= 0) {
            jobAcked = f.job + 1;
            qint64 now = clock.elapsed();
            if (m_job && now - lastProg > 100) {
                lastProg = now;
                emit progress(jobAcked, job.size());
            }
        }
        if (err) {
            int n = QString::fromLatin1(l.mid(6)).trimmed().toInt();
            QString t = errText(n);
            QString full = QString::fromLatin1(l) + (t.isEmpty() ? QString() : " – " + t);
            emit rx(full);
            if (f.job >= 0 && m_job) {
                QString src = QString::fromLatin1(job.value(f.job));
                stopping = true;
                stopAt = clock.elapsed();
                write("!?");
                jobNext = job.size();
                failJob(L("Fehler in Zeile %1 (%2): %3", "Error in line %1 (%2): %3").arg(f.job + 1).arg(src, full));
            }
        } else if (f.job < 0)
            emit rx("ok");
        if (!incoming.isEmpty()) {
            settings = incoming;
            incoming.clear();
            unit = gs(settings, 13, 0) != 0 ? 25.4 : 1;
            emit settingsRead(settings);
        }
        return;
    }
    emit rx(QString::fromLatin1(l));
    if (l.startsWith("Grbl ")) {
        static const QRegularExpression re("Grbl (\\d+)\\.(\\d+)(\\w*)");
        auto m = re.match(QString::fromLatin1(l));
        m_ver = m.captured(1).toInt() * 10 + m.captured(2).left(1).toInt();
        version = m.captured(1) + "." + m.captured(2) + m.captured(3);
        curF = curS = 100;
        fl.clear();
        flBytes = 0;
        cmds.clear();
        stopping = false;
        setFocusState(false);
        failJob(L("Die Steuerung hat neu gestartet (Stromversorgung oder USB-Kabel prüfen)",
                  "The controller restarted (check power supply and USB cable)"));
        bool first = !booted;
        booted = true;
        lastStat = clock.elapsed();
        if (first) {
            cmds.enqueue("$$");
            if (m_ver >= 11)
                cmds.enqueue("$I");
            m_ready = true;
            emit opened(version);
        }
        return;
    }
    if (l.startsWith('$') && l.contains('=')) {
        int e = l.indexOf('=');
        bool a, b;
        int n = l.mid(1, e - 1).toInt(&a);
        QByteArray v = l.mid(e + 1);
        int sp = v.indexOf(' ');
        if (sp > 0)
            v = v.left(sp);
        double d = v.toDouble(&b);
        if (a && b)
            incoming[n] = d;
        return;
    }
    if (l.startsWith("[OPT:")) {
        auto p = l.mid(5, l.size() - 6).split(',');
        if (p.size() >= 3) {
            int n = p[2].toInt();
            if (n >= 64)
                rxSize = qMin(n, 1024);
        }
        return;
    }
    if (l.startsWith("ALARM")) {
        int n = l.mid(6).trimmed().toInt();
        fl.clear();
        flBytes = 0;
        cmds.clear();
        setFocusState(false);
        stopping = false;
        failJob(L("Alarm %1 – die Steuerung hat angehalten", "Alarm %1 – the controller stopped").arg(n));
        emit alarm(n);
    }
}

void Machine::parseStatus(const QByteArray &raw) {
    lastStat = clock.elapsed();
    QString s = QString::fromLatin1(raw.mid(1, raw.lastIndexOf('>') - 1));
    double m[3] = {st.mx, st.my, st.mz}, w[3];
    bool gotM = false, gotW = false;
    auto nums = [&](const QString &t, double *o) {
        auto p = t.split(',');
        for (int i = 0; i < 3 && i < p.size(); ++i)
            o[i] = p[i].toDouble() * unit;
    };
    if (s.contains('|')) {
        st.pins.clear();
        const auto f = s.split('|');
        st.state = f[0];
        for (int i = 1; i < f.size(); ++i) {
            QString k = f[i].section(':', 0, 0), v = f[i].section(':', 1);
            if (k == "MPos") {
                nums(v, m);
                gotM = true;
            } else if (k == "WPos") {
                nums(v, w);
                gotW = true;
            } else if (k == "WCO")
                nums(v, wco);
            else if (k == "FS") {
                st.feed = v.section(',', 0, 0).toDouble() * unit;
                st.spindle = v.section(',', 1, 1).toDouble();
            } else if (k == "F")
                st.feed = v.toDouble() * unit;
            else if (k == "Ov") {
                st.ovFeed = v.section(',', 0, 0).toInt();
                st.ovSpindle = v.section(',', 2, 2).toInt();
                if (clock.elapsed() - ovAt > 600) { // settled: trust the controller
                    curF = st.ovFeed;
                    curS = st.ovSpindle;
                }
            } else if (k == "Pn")
                st.pins = v;
        }
        if (gotM)
            for (int i = 0; i < 3; ++i)
                w[i] = m[i] - wco[i];
        else if (gotW)
            for (int i = 0; i < 3; ++i)
                m[i] = w[i] + wco[i];
    } else { // GRBL 0.9: <Idle,MPos:0.000,0.000,0.000,WPos:0.000,0.000,0.000>
        st.state = s.section(',', 0, 0);
        int a = s.indexOf("MPos:"), b = s.indexOf("WPos:");
        if (a > 0) {
            nums(s.mid(a + 5), m);
            gotM = true;
        }
        if (b > 0) {
            nums(s.mid(b + 5), w);
            gotW = true;
        }
        if (gotM && !gotW)
            for (int i = 0; i < 3; ++i)
                w[i] = m[i];
    }
    if (gotM || gotW) {
        st.mx = m[0];
        st.my = m[1];
        st.mz = m[2];
        st.wx = w[0];
        st.wy = w[1];
        st.wz = w[2];
    }
    if (st.base() == "Idle" && fl.isEmpty())
        ++idleSeen;
    else
        idleSeen = 0;
    // without laser mode GRBL would keep burning in one spot while paused
    if (st.state == "Hold:0" && gs(settings, 32, 0) == 0 && m_ver >= 11 && !m_mill && !holdLaserSent && !stopping) {
        holdLaserSent = true;
        write(QByteArray(1, char(0x9E)));
    }
    if (st.base() != "Hold")
        holdLaserSent = false;
    emit statusChanged(st);
}
