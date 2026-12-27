// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Sascha Pape
#include "serial.h"
#include "common.h"
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <setupapi.h>
#include <initguid.h>
#include <devguid.h>
#include <timeapi.h>
#include <QMap>
#include <QMutex>
#include <QThread>

namespace {
struct Port {
    HANDLE h = INVALID_HANDLE_VALUE; // serial
    SOCKET s = INVALID_SOCKET;       // or network
    HANDLE er = nullptr, ew = nullptr;
};
QMutex mx;
QMap<int, Port> ports;
int nextId = 1;
Port get(int fd) {
    QMutexLocker l(&mx);
    return ports.value(fd);
}
int put(const Port &p) {
    timeBeginPeriod(1); // the default clock of about 15 ms would be too coarse for smooth streaming
    QMutexLocker l(&mx);
    ports[nextId] = p;
    return nextId++;
}
QString winError(DWORD e) {
    wchar_t *t = nullptr;
    FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, e, 0,
                   reinterpret_cast<wchar_t *>(&t), 0, nullptr);
    QString s = t ? QString::fromWCharArray(t).trimmed() : QString("Error %1").arg(e);
    LocalFree(t);
    return s;
}
} // namespace

bool isNetworkPort(const QString &n) { return n.contains(':'); }

QVector<PortInfo> listPorts() {
    static const QMap<QString, QString> chips{{"1A86", "CH340/CH343"}, {"10C4", "CP210x"}, {"0403", "FTDI"}, {"2341", "Arduino"},
                                              {"2A03", "Arduino"},     {"303A", "ESP32"},  {"0483", "STM32"}};
    QMap<int, PortInfo> found;
    HDEVINFO set = SetupDiGetClassDevsW(&GUID_DEVCLASS_PORTS, nullptr, nullptr, DIGCF_PRESENT);
    if (set == INVALID_HANDLE_VALUE)
        return {};
    SP_DEVINFO_DATA d{};
    d.cbSize = sizeof d;
    for (DWORD i = 0; SetupDiEnumDeviceInfo(set, i, &d); ++i) {
        wchar_t buf[512] = {};
        DWORD size = sizeof buf - 2;
        HKEY k = SetupDiOpenDevRegKey(set, &d, DICS_FLAG_GLOBAL, 0, DIREG_DEV, KEY_READ);
        if (k == INVALID_HANDLE_VALUE)
            continue;
        LSTATUS ok = RegQueryValueExW(k, L"PortName", nullptr, nullptr, reinterpret_cast<BYTE *>(buf), &size);
        RegCloseKey(k);
        const QString name = QString::fromWCharArray(buf);
        if (ok != ERROR_SUCCESS || !name.startsWith("COM"))
            continue;
        wchar_t id[1024] = {}, nice[512] = {};
        SetupDiGetDeviceRegistryPropertyW(set, &d, SPDRP_HARDWAREID, nullptr, reinterpret_cast<BYTE *>(id), sizeof id - 4,
                                          nullptr);
        SetupDiGetDeviceRegistryPropertyW(set, &d, SPDRP_DEVICEDESC, nullptr, reinterpret_cast<BYTE *>(nice), sizeof nice - 4,
                                          nullptr);
        const QString hw = QString::fromWCharArray(id).toUpper();
        const int v = hw.indexOf("VID_");
        const QString chip = v >= 0 ? chips.value(hw.mid(v + 4, 4)) : QString();
        const QString extra = chip.isEmpty() ? QString::fromWCharArray(nice) : chip;
        found[name.mid(3).toInt()] = {name, extra.isEmpty() ? name : name + QString::fromUtf8("  ·  ") + extra, !chip.isEmpty()};
    }
    SetupDiDestroyDeviceInfoList(set);
    return found.values().toVector();
}

static int openTcp(const QString &name, QString *err) {
    static const bool up = [] {
        WSADATA w;
        return WSAStartup(MAKEWORD(2, 2), &w) == 0;
    }();
    const int c = name.lastIndexOf(':');
    const QByteArray host = name.left(c).toUtf8(), port = name.mid(c + 1).toUtf8();
    addrinfo hints{}, *res = nullptr;
    hints.ai_socktype = SOCK_STREAM;
    if (!up || getaddrinfo(host.constData(), port.constData(), &hints, &res) || !res) {
        *err = L("Adresse nicht gefunden", "Address not found");
        return -1;
    }
    Port p;
    p.s = socket(res->ai_family, SOCK_STREAM, 0);
    u_long nb = 1;
    ioctlsocket(p.s, FIONBIO, &nb);
    ::connect(p.s, res->ai_addr, int(res->ai_addrlen));
    freeaddrinfo(res);
    fd_set w, e;
    FD_ZERO(&w);
    FD_ZERO(&e);
    FD_SET(p.s, &w);
    FD_SET(p.s, &e);
    timeval t{4, 0};
    if (select(0, nullptr, &w, &e, &t) <= 0 || !FD_ISSET(p.s, &w)) {
        *err = L("Keine Verbindung zu dieser Adresse", "Cannot connect to this address");
        closesocket(p.s);
        return -1;
    }
    int one = 1;
    setsockopt(p.s, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char *>(&one), sizeof one);
    return put(p);
}

int openPort(const QString &name, int baud, QString *err) {
    if (isNetworkPort(name))
        return openTcp(name, err);
    Port p;
    const QString path = name.startsWith('\\') ? name : "\\\\.\\" + name; // needed for COM10 and above
    p.h = CreateFileW(reinterpret_cast<const wchar_t *>(path.utf16()), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                      FILE_FLAG_OVERLAPPED, nullptr);
    if (p.h == INVALID_HANDLE_VALUE) {
        const DWORD e = GetLastError();
        if (e == ERROR_ACCESS_DENIED)
            *err = L("%1 wird gerade von einem anderen Programm benutzt. Bitte dieses zuerst schließen.",
                     "%1 is in use by another program. Please close that program first.")
                       .arg(name);
        else if (e == ERROR_FILE_NOT_FOUND)
            *err = L("%1 gibt es nicht. Ist das USB-Kabel eingesteckt?", "%1 does not exist. Is the USB cable plugged in?")
                       .arg(name);
        else
            *err = winError(e);
        return -1;
    }
    SetupComm(p.h, 16384, 4096);
    DCB d{};
    d.DCBlength = sizeof d;
    GetCommState(p.h, &d);
    d.BaudRate = baud;
    d.ByteSize = 8;
    d.Parity = NOPARITY;
    d.StopBits = ONESTOPBIT;
    d.fBinary = TRUE;
    d.fParity = d.fOutxCtsFlow = d.fOutxDsrFlow = d.fDsrSensitivity = d.fOutX = d.fInX = d.fNull = d.fErrorChar =
        d.fAbortOnError = FALSE;
    d.fDtrControl = DTR_CONTROL_ENABLE;
    d.fRtsControl = RTS_CONTROL_ENABLE;
    if (!SetCommState(p.h, &d)) {
        *err = L("Anschluss lässt sich nicht einstellen: %1", "Cannot configure port: %1").arg(winError(GetLastError()));
        CloseHandle(p.h);
        return -1;
    }
    COMMTIMEOUTS t{};
    t.ReadIntervalTimeout = MAXDWORD; // reads return at once with whatever is there
    t.WriteTotalTimeoutConstant = 1000;
    SetCommTimeouts(p.h, &t);
    p.er = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    p.ew = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    return put(p);
}

void pulseReset(int fd) {
    const Port p = get(fd);
    if (p.h == INVALID_HANDLE_VALUE)
        return;
    EscapeCommFunction(p.h, CLRDTR);
    EscapeCommFunction(p.h, CLRRTS);
    QThread::msleep(120);
    EscapeCommFunction(p.h, SETDTR);
    EscapeCommFunction(p.h, SETRTS);
    QThread::msleep(20);
    PurgeComm(p.h, PURGE_RXCLEAR | PURGE_TXCLEAR);
}

void closePort(int fd) {
    if (fd < 0)
        return;
    const Port p = get(fd);
    {
        QMutexLocker l(&mx);
        if (!ports.remove(fd))
            return;
    }
    if (p.h != INVALID_HANDLE_VALUE) {
        CloseHandle(p.h);
        CloseHandle(p.er);
        CloseHandle(p.ew);
    }
    if (p.s != INVALID_SOCKET)
        closesocket(p.s);
    timeEndPeriod(1);
}

int portRead(int fd, char *buf, int size) {
    const Port p = get(fd);
    if (p.s != INVALID_SOCKET) {
        int n = recv(p.s, buf, size, 0);
        return n > 0 ? n : n < 0 && WSAGetLastError() == WSAEWOULDBLOCK ? 0 : -1;
    }
    DWORD errs, n = 0;
    COMSTAT st{};
    if (!ClearCommError(p.h, &errs, &st))
        return -1;
    if (!st.cbInQue)
        return 0;
    OVERLAPPED o{};
    o.hEvent = p.er;
    ResetEvent(p.er);
    if (!ReadFile(p.h, buf, qMin<DWORD>(size, st.cbInQue), nullptr, &o) && GetLastError() != ERROR_IO_PENDING)
        return -1;
    return GetOverlappedResult(p.h, &o, &n, TRUE) ? int(n) : -1;
}

int portWrite(int fd, const char *buf, int size) {
    const Port p = get(fd);
    if (p.s != INVALID_SOCKET) {
        int n = send(p.s, buf, size, 0);
        return n >= 0 ? n : WSAGetLastError() == WSAEWOULDBLOCK ? 0 : -1;
    }
    OVERLAPPED o{};
    o.hEvent = p.ew;
    ResetEvent(p.ew);
    DWORD n = 0;
    if (!WriteFile(p.h, buf, size, nullptr, &o) && GetLastError() != ERROR_IO_PENDING)
        return -1;
    return GetOverlappedResult(p.h, &o, &n, TRUE) ? int(n) : -1;
}

Waker::Waker() { handle = reinterpret_cast<qintptr>(CreateEventW(nullptr, FALSE, FALSE, nullptr)); }
Waker::~Waker() { CloseHandle(reinterpret_cast<HANDLE>(handle)); }
void Waker::wake() { SetEvent(reinterpret_cast<HANDLE>(handle)); }
void Waker::clear() { ResetEvent(reinterpret_cast<HANDLE>(handle)); }

bool portWait(int fd, bool forWriting, int ms, Waker *w) {
    const Port p = get(fd);
    const ULONGLONG end = GetTickCount64() + ms;
    for (;;) {
        if (p.s != INVALID_SOCKET) {
            fd_set r, wr;
            FD_ZERO(&r);
            FD_ZERO(&wr);
            FD_SET(p.s, &r);
            FD_SET(p.s, &wr);
            timeval t{0, 0};
            int n = select(0, &r, forWriting ? &wr : nullptr, nullptr, &t);
            if (n < 0)
                return false;
            if (n > 0)
                return true;
        } else {
            DWORD errs;
            COMSTAT st{};
            if (!ClearCommError(p.h, &errs, &st))
                return false; // unplugged
            if (st.cbInQue || forWriting)
                return true;
        }
        if (GetTickCount64() >= end)
            return true;
        if (w) {
            if (WaitForSingleObject(reinterpret_cast<HANDLE>(w->handle), 1) == WAIT_OBJECT_0)
                return true;
        } else
            Sleep(1);
    }
}
