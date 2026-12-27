// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Sascha Pape
#include "serial.h"
#include "common.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <asm/termbits.h>
#include <sys/ioctl.h>
#include <sys/eventfd.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <netdb.h>
#include <fcntl.h>
#include <poll.h>
#include <unistd.h>
#include <errno.h>
#include <string.h>
#include <linux/serial.h>

static QString readSys(const QString &p) {
    QFile f(p);
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()).trimmed() : QString();
}

bool isNetworkPort(const QString &n) { return !n.startsWith('/') && n.contains(':'); }

QVector<PortInfo> listPorts() {
    QVector<PortInfo> out;
    const auto ents = QDir("/sys/class/tty").entryList({"ttyUSB*", "ttyACM*"}, QDir::Dirs | QDir::System, QDir::Name);
    for (const QString &e : ents) {
        QString dir = QFileInfo("/sys/class/tty/" + e + "/device").canonicalFilePath();
        QString vid, prod;
        for (int i = 0; i < 5 && vid.isEmpty() && dir.size() > 5; ++i) {
            vid = readSys(dir + "/idVendor");
            prod = readSys(dir + "/product");
            dir = QFileInfo(dir).path();
        }
        static const QMap<QString, QString> chips{{"1a86", "CH340/CH343"}, {"10c4", "CP210x"},  {"0403", "FTDI"},
                                                  {"2341", "Arduino"},     {"2a03", "Arduino"}, {"303a", "ESP32"},
                                                  {"0483", "STM32"}};
        QString chip = chips.value(vid.toLower());
        QString lab = "/dev/" + e;
        if (!chip.isEmpty())
            lab += "  ·  " + chip;
        else if (!prod.isEmpty())
            lab += "  ·  " + prod;
        out.push_back({"/dev/" + e, lab, !chip.isEmpty()});
    }
    return out;
}

static bool setBaud(int fd, int baud) {
    struct termios2 t;
    if (ioctl(fd, TCGETS2, &t) < 0)
        return false;
    t.c_iflag = 0;
    t.c_oflag = 0;
    t.c_lflag = 0;
    // HUPCL stays off so that closing the program does not restart the controller
    t.c_cflag = CS8 | CREAD | CLOCAL | BOTHER;
    t.c_ispeed = t.c_ospeed = baud;
    t.c_cc[VMIN] = 0;
    t.c_cc[VTIME] = 0;
    return ioctl(fd, TCSETS2, &t) == 0;
}

static int openTcp(const QString &name, QString *err) {
    int c = name.lastIndexOf(':');
    QByteArray host = name.left(c).toUtf8(), port = name.mid(c + 1).toUtf8();
    addrinfo hints{}, *res = nullptr;
    hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(host.constData(), port.constData(), &hints, &res) || !res) {
        *err = L("Adresse nicht gefunden", "Address not found");
        return -1;
    }
    int fd = socket(res->ai_family, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    int r = fd < 0 ? -1 : ::connect(fd, res->ai_addr, res->ai_addrlen);
    freeaddrinfo(res);
    if (r < 0 && errno == EINPROGRESS) {
        pollfd p{fd, POLLOUT, 0};
        int e = ETIMEDOUT;
        socklen_t l = sizeof e;
        if (poll(&p, 1, 4000) == 1)
            getsockopt(fd, SOL_SOCKET, SO_ERROR, &e, &l);
        errno = e;
        r = e ? -1 : 0;
    }
    if (r < 0) {
        *err = QString::fromLocal8Bit(strerror(errno));
        if (fd >= 0)
            ::close(fd);
        return -1;
    }
    int one = 1;
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
    return fd;
}

int openPort(const QString &name, int baud, QString *err) {
    if (isNetworkPort(name))
        return openTcp(name, err);
    int fd = ::open(name.toLocal8Bit().constData(), O_RDWR | O_NOCTTY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) {
        if (errno == EACCES)
            *err = L("Keine Berechtigung für den USB-Anschluss. Menü Laser → „USB-Zugriff einrichten“ behebt das.",
                     "No permission for the USB port. Menu Laser → “Set up USB access” fixes this.");
        else
            *err = QString::fromLocal8Bit(strerror(errno));
        return -1;
    }
    if (ioctl(fd, TIOCEXCL) < 0) {
    }
    if (!setBaud(fd, baud)) {
        *err = L("Anschluss lässt sich nicht einstellen", "Cannot configure port");
        ::close(fd);
        return -1;
    }
    serial_struct ss; // ask the driver not to hold back incoming bytes
    if (ioctl(fd, TIOCGSERIAL, &ss) == 0) {
        ss.flags |= ASYNC_LOW_LATENCY;
        if (ioctl(fd, TIOCSSERIAL, &ss) < 0) {
        }
    }
    return fd;
}

void pulseReset(int fd) {
    int b = TIOCM_DTR | TIOCM_RTS;
    if (ioctl(fd, TIOCMBIC, &b) < 0)
        return;
    usleep(120000);
    if (ioctl(fd, TIOCMBIS, &b) < 0)
        return;
    usleep(20000);
    ioctl(fd, TCFLSH, TCIOFLUSH);
}
void closePort(int fd) {
    if (fd >= 0)
        ::close(fd);
}

int portRead(int fd, char *buf, int size) {
    ssize_t n = ::read(fd, buf, size);
    return n >= 0 ? int(n) : errno == EAGAIN || errno == EINTR ? 0 : -1;
}
int portWrite(int fd, const char *buf, int size) {
    ssize_t n = ::write(fd, buf, size);
    return n >= 0 ? int(n) : errno == EAGAIN || errno == EINTR ? 0 : -1;
}
Waker::Waker() { handle = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC); }
Waker::~Waker() { ::close(int(handle)); }
void Waker::wake() {
    quint64 v = 1;
    if (::write(int(handle), &v, 8) < 0) {
    }
}
void Waker::clear() {
    quint64 v;
    if (::read(int(handle), &v, 8) < 0) {
    }
}
bool portWait(int fd, bool forWriting, int ms, Waker *w) {
    pollfd p[2] = {{fd, short(POLLIN | (forWriting ? POLLOUT : 0)), 0}, {w ? int(w->handle) : -1, POLLIN, 0}};
    poll(p, w ? 2 : 1, ms);
    if (w && p[1].revents)
        w->clear();
    return !(p[0].revents & (POLLERR | POLLHUP | POLLNVAL));
}
