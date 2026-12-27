// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Sascha Pape
#pragma once
#include "common.h"
#include <QThread>
#include <atomic>
// Intel HEX -> 32 KB flash image (0xFF = empty). size: highest used address + 1
bool readHex(const QByteArray &hex, QByteArray *flash, int *size, QString *err);
QByteArray writeHex(const QByteArray &flash, int size);

// Programs an ATmega328P through the Arduino boot loader (STK500v1) - no external tools needed
class Flasher : public QThread {
    Q_OBJECT
  public:
    QString port;
    QByteArray image;
    int size = 0;
    QString backupFile; // empty image: backup only
    bool ok = false;
    QString message;
  signals:
    void step(QString text);
    void progress(int percent);

  protected:
    void run() override;

  private:
    bool sync(int baud);
    bool cmd(const QByteArray &c, int answer, QByteArray *data = nullptr, int ms = 600);
    bool readPage(int addr, QByteArray *d);
    bool readPageOnce(int addr, QByteArray *d);
    bool recover();
    int rate = 115200;
    int fd = -1;
};
