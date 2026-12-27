// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Sascha Pape
#pragma once
#include <QString>
#include <QVector>
// Access to the controller, the same for Linux and Windows. A port is a small number, -1 means none.
struct PortInfo {
    QString path, label;
    bool likely;
};
QVector<PortInfo> listPorts();
bool isNetworkPort(const QString &name); // "host:port" instead of a serial port
// Opens a serial port (raw 8N1, any baud rate) or a TCP connection. Returns -1 on failure.
int openPort(const QString &name, int baud, QString *err);
void pulseReset(int fd); // DTR/RTS pulse: restarts Arduino style boards
void closePort(int fd);
int portRead(int fd, char *buf, int size);        // bytes read, 0 = nothing there, -1 = connection lost
int portWrite(int fd, const char *buf, int size); // bytes accepted, 0 = try again later, -1 = connection lost

// Wakes portWait from another thread
class Waker {
  public:
    Waker();
    ~Waker();
    void wake();
    void clear();
    qintptr handle = -1;
};
// Waits for data (or room to write, or the waker), at most ms milliseconds. false = connection lost
bool portWait(int fd, bool forWriting, int ms, Waker *w = nullptr);
