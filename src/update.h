// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Sascha Pape
// Looks for new versions in the releases of a GitHub project, downloads the matching package and installs it.
#pragma once
#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>
#include <QUrl>
class MainWindow;

struct Release {
    QString version, notes, asset, sha256;
    QUrl page, url;
    qint64 size = 0;
};

class Updater : public QObject {
    Q_OBJECT
  public:
    enum Kind { Setup, AppImage, Deb, Rpm, Other };
    explicit Updater(QObject *p = nullptr) : QObject(p) {}
    void check();
    void cancel();
    static Kind kind();                      // how this copy was installed
    static QString repo();                   // "owner/project" or empty
    static QString cleanRepo(const QString &); // accepts the full address too; empty if it makes no sense
    static bool repoFixed();                 // built in, cannot be changed by the user
    static bool newer(const QString &a, const QString &b);
    // reads GitHub's answer; an error text is returned if it is not usable
    static QString parse(const QByteArray &json, const QString &repo, Kind k, Release &out);
  signals:
    void found(const Release &r); // the latest release, newer or not
    void failed(const QString &why);

  private:
    QNetworkAccessManager net;
    QPointer<QNetworkReply> rep;
};

// Shows the update window. With a release it starts with that one, otherwise it looks for it first.
void updateDialog(MainWindow *w, const Release *r = nullptr);
