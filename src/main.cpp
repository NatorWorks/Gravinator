// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Sascha Pape
#include "dialogs.h"
#include "mainwindow.h"
#include <QApplication>
#ifdef Q_OS_WIN
#include <windows.h>
#undef L // our own L() translates
#endif
#include <QFileInfo>
#include <QLocale>
#include <QLibraryInfo>
#include <QScreen>
#include <QSettings>
#include <QProxyStyle>
#include <QStyleFactory>
#include <QTranslator>
#include <QTimer>
void runSelfTest(const QString &port);

class Style : public QProxyStyle {
  public:
    Style() : QProxyStyle(QStyleFactory::create("Fusion")) {}
    int styleHint(StyleHint h, const QStyleOption *o, const QWidget *w, QStyleHintReturn *r) const override {
        return h == SH_DialogButtonBox_ButtonsHaveIcons ? 0 : QProxyStyle::styleHint(h, o, w, r);
    }
};

static const char *css = R"(
* { font-size: 10pt; }
QToolBar { background: #24282D; border: 0; border-bottom: 1px solid #14161A; padding: 5px 8px; spacing: 2px; }
QToolButton { color: #D9DEE3; padding: 6px 10px; border-radius: 5px; background: transparent; border: 0; }
QToolButton:hover { background: #343A41; } QToolButton:checked { background: #2F6FED; color: white; } QToolButton:disabled { color: #636B74; }
QToolButton#lang { padding: 6px 8px; font-weight: 600; }
QToolButton#coffee { background: #FFD43B; color: #1D1505; font-weight: 600; padding: 3px 10px; margin-right: 8px; } QToolButton#coffee:hover { background: #FFE066; } QToolButton#coffee:pressed { background: #E8BD20; }
QToolButton#op { background: #343A42; border: 1px solid #454D57; padding: 4px 6px; text-align: left; } QToolButton#op:hover { background: #404852; } QToolButton#op:checked { background: #2F6FED; border-color: #6FA3FF; }
QToolButton#more { padding: 4px 2px; color: #AEB7C0; } QToolButton#more:checked { background: transparent; color: #D9DEE3; }
QToolButton#mode { padding: 3px 16px; font-weight: 600; background: #343A41; border-radius: 0; } QToolButton#mode:checked { background: #2F6FED; color: white; }
QMenuBar { background: #24282D; } QWidget#appname, QWidget#appname QLabel { background: transparent; font-weight: 600; } QMenuBar::item { padding: 5px 10px; background: transparent; } QMenuBar::item:selected { background: #343A41; }
QGroupBox { border: 1px solid #383E46; border-radius: 7px; margin-top: 9px; padding: 10px 8px 8px 8px; font-weight: 600; } QGroupBox::title { subcontrol-origin: margin; left: 10px; padding: 0 4px; color: #C4CBD2; }
QPushButton { background: #383F47; border: 1px solid #48505A; border-radius: 5px; padding: 6px 10px; color: #E8EBEE; } QPushButton:hover { background: #434B55; } QPushButton:pressed { background: #2C3238; } QPushButton:disabled { color: #6D757E; background: #2C3136; border-color: #363C43; }
QPushButton#primary { background: #2F6FED; border-color: #2F6FED; color: white; font-weight: 600; } QPushButton#primary:hover { background: #4A84F2; } QPushButton#primary:disabled { background: #2B3850; border-color: #2B3850; color: #7F8CA3; }
QPushButton#stop:enabled { background: #B3261E; border-color: #B3261E; color: white; font-weight: 600; } QPushButton#stop:enabled:hover { background: #CC3A31; }
QPushButton#focus { font-weight: 600; } QPushButton#focus:enabled { border: 1px solid #F0A330; color: #FFC76B; } QPushButton#focus:checked { background: #F0A330; color: #1D1505; }
QPushButton#jog { padding: 0; font-size: 13pt; }
QFrame#card { background: #1B1E22; border-radius: 7px; } QLabel#state { font-size: 11pt; font-weight: 600; } QLabel#state[kind="ok"] { color: #57C98B; } QLabel#state[kind="busy"] { color: #6FA3FF; } QLabel#state[kind="bad"] { color: #FF7B70; } QLabel#state[kind="off"] { color: #9AA3AD; } QLabel#hint { color: #FFC76B; } QFrame#footer { background: #24282D; border-top: 1px solid #14161A; } QLabel#pos { font-size: 11pt; color: #E8EBEE; }
QProgressBar { background: #1B1E22; border: 0; border-radius: 4px; height: 16px; text-align: center; color: white; } QProgressBar::chunk { background: #2F6FED; border-radius: 4px; }
QScrollBar:vertical { background: transparent; width: 9px; margin: 0; } QScrollBar::handle:vertical { background: #4A525C; border-radius: 4px; min-height: 30px; } QScrollBar::add-line, QScrollBar::sub-line { height: 0; width: 0; } QScrollBar::add-page, QScrollBar::sub-page { background: transparent; }
QListWidget, QPlainTextEdit, QTableWidget { background: #1F2327; border: 1px solid #383E46; border-radius: 5px; }
)";

void applyLanguage(const QString &want) {
    static QTranslator *tr = nullptr;
    const QLocale sys = QLocale::system();
    g_english = want.isEmpty() ? sys.language() != QLocale::German && sys.language() != QLocale::C : want != "de";
    QLocale::setDefault(g_english ? QLocale(QLocale::English) : QLocale(QLocale::German));
    delete tr; // removes Qt's own German texts (OK, Cancel, file dialog)
    tr = nullptr;
    if (g_english)
        return;
    tr = new QTranslator(qApp);
    for (const QString &p : {QLibraryInfo::path(QLibraryInfo::TranslationsPath),
                             QCoreApplication::applicationDirPath() + "/../translations", QString(":/translations")})
        if (tr->load("qtbase_de", p)) {
            qApp->installTranslator(tr);
            break;
        }
}

#ifndef Q_OS_WIN
// Wayland and X11 are both built in. The better match comes first, the other one steps in if it cannot be reached.
static void choosePlatform() {
    const QByteArray forced = qgetenv("QT_QPA_PLATFORM");
    const QByteArray wish = QSettings("gravinator", "gravinator").value("platform").toByteArray();
    QByteArrayList order;
    if (!forced.isEmpty())
        order << forced; // set by the user or the desktop
    else if (wish == "wayland" || wish == "xcb")
        order << wish;
    const bool wl = !qgetenv("WAYLAND_DISPLAY").isEmpty() || qgetenv("XDG_SESSION_TYPE") == "wayland";
    for (const char *p : {wl ? "wayland" : "xcb", wl ? "xcb" : "wayland"})
        if (!order.join(';').contains(p))
            order << p;
    qputenv("QT_QPA_PLATFORM", order.join(';'));
    // GNOME leaves the title bar to the program: use the one that always has all buttons and our colours
    if (!qEnvironmentVariableIsSet("QT_WAYLAND_DECORATION"))
        qputenv("QT_WAYLAND_DECORATION", "bradient");
}
#endif

int main(int argc, char **argv) {
#ifndef Q_OS_WIN
    // The packages bring their own Qt. Plugin folders of the desktop's Qt must not get mixed in.
    if (QFile::exists(QFileInfo("/proc/self/exe").canonicalPath() + "/qt.conf")) {
        if (qEnvironmentVariableIsSet("OE_LD_ORIG")) { // programs we start must not inherit our library path
            qputenv("LD_LIBRARY_PATH", qgetenv("OE_LD_ORIG"));
            qunsetenv("OE_LD_ORIG");
        }
        qunsetenv("QT_PLUGIN_PATH");
        qunsetenv("QT_QPA_PLATFORM_PLUGIN_PATH");
    }
#endif
    QApplication::setApplicationName("gravinator");
    QApplication::setApplicationDisplayName("Gravinator");
    QApplication::setOrganizationName("gravinator");
    QApplication::setApplicationVersion(OE_VERSION);
    QGuiApplication::setDesktopFileName("io.github.gravinator");
#ifdef Q_OS_WIN
    CreateMutexW(nullptr, FALSE, L"GravinatorRunning"); // lets the installer notice a running program
    QApplication app(argc, argv);
#else
    choosePlatform();
    QApplication app(argc, argv);
    qunsetenv("QT_QPA_PLATFORM"); // not meant for programs started from here
#endif
    { // up to version 1.0.2 the program was called Open Engraver: take over its settings once
        QSettings now, before("open-engraver", "open-engraver");
        if (now.allKeys().isEmpty())
            for (const QString &key : before.allKeys())
                now.setValue(key, before.value(key));
    }
    applyLanguage(QSettings().value("lang").toString());
    app.setStyle(new Style);
    QPalette p;
    QColor bg("#2A2F35"), fg("#E1E5E9");
    p.setColor(QPalette::Window, bg);
    p.setColor(QPalette::WindowText, fg);
    p.setColor(QPalette::Base, "#1F2327");
    p.setColor(QPalette::AlternateBase, "#262A2F");
    p.setColor(QPalette::Text, fg);
    p.setColor(QPalette::Button, "#383F47");
    p.setColor(QPalette::ButtonText, fg);
    p.setColor(QPalette::Highlight, "#2F6FED");
    p.setColor(QPalette::HighlightedText, Qt::white);
    p.setColor(QPalette::ToolTipBase, "#1B1E22");
    p.setColor(QPalette::ToolTipText, fg);
    p.setColor(QPalette::PlaceholderText, "#7C8590");
    p.setColor(QPalette::Link, "#7FAEFF");
    p.setColor(QPalette::Light, "#4A525C");
    p.setColor(QPalette::Mid, "#22262A");
    p.setColor(QPalette::Dark, "#181B1E");
    p.setColor(QPalette::Shadow, "#101214");
    for (auto r : {QPalette::Text, QPalette::WindowText, QPalette::ButtonText})
        p.setColor(QPalette::Disabled, r, "#6D757E");
    app.setPalette(p);
    app.setStyleSheet(css);
#ifdef OE_SELFTEST
    if (app.arguments().value(1) == "--selftest") {
        runSelfTest(app.arguments().value(2));
        return 0;
    }
#endif
    if (app.arguments().value(1) == "--uninstall") { // menu entry of the program icon
        uninstallDialog(nullptr);
        return 0;
    }
    MainWindow w;
    w.showMaximized();
    if (app.arguments().size() > 1)
        QTimer::singleShot(0, &w, [&] { w.openFiles(app.arguments().mid(1)); });
#ifdef OE_SELFTEST
    extern void uiTest(MainWindow *);
    extern void uiFlow(MainWindow *);
    extern void uiMill(MainWindow *);
    extern void uiShots(MainWindow *);
    if (qEnvironmentVariableIsSet("OE_UITEST"))
        QTimer::singleShot(500, &w, [&] { qgetenv("OE_UITEST") == "4" ? uiShots(&w) : qgetenv("OE_UITEST") == "3" ? uiMill(&w) : qgetenv("OE_UITEST") == "2" ? uiFlow(&w) : uiTest(&w); });
#endif
    return app.exec();
}
