// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Sascha Pape
#include "update.h"
#include "common.h"
#include "mainwindow.h"
#include <QtNetwork>
#include <QtWidgets>
#include <filesystem>

#ifndef OE_UPDATE_REPO
#define OE_UPDATE_REPO ""
#endif

static QString apiBase() {
#ifdef OE_SELFTEST
    if (qEnvironmentVariableIsSet("OE_UPDATE_API"))
        return qEnvironmentVariable("OE_UPDATE_API");
#endif
    return "https://api.github.com";
}
static QString webBase() { return apiBase().startsWith("https://api.github.com") ? QString("https://github.com") : apiBase(); }
static QNetworkRequest request(const QUrl &u) {
    QNetworkRequest q(u);
    q.setHeader(QNetworkRequest::UserAgentHeader, "Gravinator/" OE_VERSION);
    q.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    q.setTransferTimeout(20000); // without any progress
    return q;
}

bool Updater::repoFixed() { return !cleanRepo(OE_UPDATE_REPO).isEmpty(); }
QString Updater::repo() { return cleanRepo(repoFixed() ? QString(OE_UPDATE_REPO) : QSettings().value("updateRepo").toString()); }
QString Updater::cleanRepo(const QString &s) {
    static const QRegularExpression re(
        R"(^(?:https?://)?(?:www\.)?(?:github\.com/)?([A-Za-z0-9][A-Za-z0-9-]{0,38})/([A-Za-z0-9._-]{1,100}?)(?:\.git)?(?:/.*)?$)");
    auto m = re.match(s.trimmed());
    return m.hasMatch() && m.captured(2) != "." && m.captured(2) != ".." ? m.captured(1) + "/" + m.captured(2) : QString();
}
bool Updater::newer(const QString &a, const QString &b) {
    return QVersionNumber::fromString(a).normalized() > QVersionNumber::fromString(b).normalized();
}

Updater::Kind Updater::kind() {
#ifdef Q_OS_WIN
    return QFile::exists(QCoreApplication::applicationDirPath() + "/uninstall.exe") ? Setup : Other;
#else
    if (QFileInfo(qEnvironmentVariable("APPIMAGE")).isFile())
        return AppImage;
    if (QCoreApplication::applicationDirPath() != "/usr/lib/gravinator/bin")
        return Other;
    static const Kind k = [] {
        auto ok = [](const QString &p, const QStringList &a) {
            QProcess q;
            q.start(p, a);
            return q.waitForFinished(5000) && q.exitStatus() == QProcess::NormalExit && q.exitCode() == 0;
        };
        return ok("dpkg-query", {"-S", "/usr/lib/gravinator/gravinator.sh"}) ? Deb
               : ok("rpm", {"-q", "gravinator"})                              ? Rpm
                                                                             : Other;
    }();
    return k;
#endif
}

QString Updater::parse(const QByteArray &json, const QString &repo, Kind k, Release &r) {
    const auto o = QJsonDocument::fromJson(json).object();
    static const QRegularExpression num(R"((\d+(?:\.\d+)+))");
    r = {};
    r.version = num.match(o["tag_name"].toString()).captured(1);
    if (r.version.isEmpty())
        return L("Die neueste Veröffentlichung hat keine Versionsnummer.", "The latest release has no version number.");
    r.notes = o["body"].toString().left(20000);
    r.page = QUrl(webBase() + "/" + repo + "/releases/latest");
    const QString end = k == Setup ? "setup.exe" : k == AppImage ? ".appimage" : k == Deb ? ".deb" : k == Rpm ? ".rpm" : "";
    for (const auto &v : o["assets"].toArray()) {
        const auto a = v.toObject();
        const QString n = a["name"].toString();
        if (end.isEmpty() || !n.startsWith("gravinator", Qt::CaseInsensitive) || !n.endsWith(end, Qt::CaseInsensitive))
            continue;
        const QUrl u(a["browser_download_url"].toString(), QUrl::StrictMode);
        const QString d = a["digest"].toString();
        // only files of this very project, and only with a checksum
        if (!u.toString().startsWith(webBase() + "/" + repo + "/releases/download/", Qt::CaseInsensitive) || n.contains('/') ||
            n.contains('\\') || !d.startsWith("sha256:") || d.size() != 71)
            continue;
        r.asset = n;
        r.url = u;
        r.sha256 = d.mid(7).toLower();
        r.size = qint64(a["size"].toDouble());
        break;
    }
    return {};
}

void Updater::cancel() {
    if (rep) {
        rep->disconnect(this);
        rep->abort();
        rep->deleteLater();
        rep = nullptr;
    }
}
void Updater::check() {
    cancel();
    const QString p = repo();
    if (p.isEmpty()) {
        emit failed(L("Es ist noch keine GitHub-Adresse eingetragen.", "No GitHub address has been entered yet."));
        return;
    }
    auto q = request(QUrl(apiBase() + "/repos/" + p + "/releases/latest"));
    q.setRawHeader("Accept", "application/vnd.github+json");
    rep = net.get(q);
    connect(rep, &QNetworkReply::finished, this, [this, p] {
        QNetworkReply *a = rep;
        rep = nullptr;
        a->deleteLater();
        const int code = a->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        Release r;
        QString why;
        if (code == 404)
            why = L("Unter dieser Adresse gibt es noch keine Veröffentlichung, oder das Projekt ist nicht öffentlich.",
                    "There is no release at this address yet, or the project is not public.");
        else if (code == 403 || code == 429)
            why = L("GitHub nimmt gerade keine weiteren Anfragen an. Bitte in einer Stunde noch einmal versuchen.",
                    "GitHub accepts no more requests right now. Please try again in an hour.");
        else if (a->error() != QNetworkReply::NoError)
            why = L("GitHub ist nicht erreichbar. Besteht eine Internetverbindung?\n(%1)",
                    "GitHub cannot be reached. Is there an internet connection?\n(%1)")
                      .arg(a->errorString());
        else
            why = parse(a->readAll(), p, kind(), r);
        if (why.isEmpty())
            emit found(r);
        else
            emit failed(why);
    });
}

namespace {
class Dialog : public QDialog {
  public:
    Dialog(MainWindow *w, const Release *first) : QDialog(w), w(w) {
        setWindowTitle(L("Updates", "Updates"));
        auto *v = new QVBoxLayout(this);
        state = new QLabel;
        state->setWordWrap(true);
        state->setMinimumWidth(480);
        v->addWidget(state);
        notes = new QTextBrowser;
        notes->setOpenExternalLinks(true);
        notes->setMinimumHeight(190);
        notes->hide();
        v->addWidget(notes);
        bar = new QProgressBar;
        bar->hide();
        v->addWidget(bar);
        if (!Updater::repoFixed()) {
            auto *h = new QHBoxLayout;
            h->addWidget(new QLabel(L("GitHub-Projekt", "GitHub project")));
            addr = new QLineEdit(Updater::repo());
            addr->setPlaceholderText(L("Benutzername/gravinator", "username/gravinator"));
            h->addWidget(addr, 1);
            auto *s = new QPushButton(L("Suchen", "Check"));
            h->addWidget(s);
            v->addLayout(h);
            connect(s, &QPushButton::clicked, this, [this] { look(); });
            s->setAutoDefault(false);
            again = s;
        }
        auto *au = new QCheckBox(L("Beim Start nach Updates suchen", "Check for updates at startup"));
        au->setToolTip(L("Fragt nur bei GitHub nach der neuesten Version. Installiert wird erst nach deinem Klick.",
                         "Only asks GitHub for the latest version. Nothing is installed until you click."));
        au->setChecked(QSettings().value("updateCheck", true).toBool());
        connect(au, &QCheckBox::toggled, this, [](bool on) { QSettings().setValue("updateCheck", on); });
        v->addWidget(au);
        auto *b = new QHBoxLayout;
        skip = new QPushButton(L("Diese Version überspringen", "Skip this version"));
        go = new QPushButton(L("Jetzt aktualisieren", "Update now"));
        go->setObjectName("primary");
        end = new QPushButton(L("Schließen", "Close"));
        for (auto *x : {skip, go, end})
            x->setAutoDefault(false);
        b->addWidget(skip);
        b->addStretch();
        b->addWidget(end);
        b->addWidget(go);
        v->addLayout(b);
        skip->hide();
        go->hide();
        connect(end, &QPushButton::clicked, this, &QDialog::reject);
        connect(skip, &QPushButton::clicked, this, [this] {
            QSettings().setValue("updateSkip", rel.version);
            reject();
        });
        connect(go, &QPushButton::clicked, this, [this] { next(); });
        connect(&up, &Updater::found, this, [this](const Release &r) { show(r); });
        connect(&up, &Updater::failed, this, [this](const QString &t) { say(t); });
        if (first)
            show(*first);
        else if (Updater::repo().isEmpty())
            state->setText(L("Trage hier dein GitHub-Projekt ein. Gravinator sucht dort nach neuen Versionen.",
                             "Enter the GitHub project here. Gravinator looks for new versions there."));
        else
            look();
    }
    void reject() override {
        if (installing)
            return; // a package installation must not be interrupted
        up.cancel();
        stopLoad();
        QDialog::reject();
    }

  private:
    MainWindow *w;
    Updater up;
    Release rel;
    QLabel *state;
    QTextBrowser *notes;
    QProgressBar *bar;
    QLineEdit *addr = nullptr;
    QPushButton *skip, *go, *end, *again = nullptr;
    QNetworkAccessManager net;
    QPointer<QNetworkReply> rep;
    std::unique_ptr<QTemporaryDir> tmp;
    QFile out;
    QCryptographicHash sum{QCryptographicHash::Sha256};
    bool installing = false, ready = false;

    void say(const QString &t) {
        state->setText(t);
        bar->hide();
        end->setEnabled(true);
        if (again)
            again->setEnabled(true);
        QTimer::singleShot(0, this, [this] { adjustSize(); }); // long messages need more lines
    }
    void look() {
        if (addr) {
            const QString p = Updater::cleanRepo(addr->text());
            if (p.isEmpty()) {
                say(L("Das ist keine gültige Adresse. Beispiel: github.com/Benutzername/gravinator",
                      "This is not a valid address. Example: github.com/username/gravinator"));
                return;
            }
            addr->setText(p);
            QSettings().setValue("updateRepo", p);
        }
        notes->hide();
        go->hide();
        skip->hide();
        state->setText(L("Suche nach Updates …", "Checking for updates …"));
        up.check();
    }
    void show(const Release &r) {
        rel = r;
        if (!Updater::newer(r.version, OE_VERSION)) {
            say(L("Gravinator ist auf dem neuesten Stand (Version %1).", "Gravinator is up to date (version %1).").arg(OE_VERSION));
            return;
        }
        QString t = L("<b>Gravinator %1 ist verfügbar.</b> Installiert ist Version %2.",
                      "<b>Gravinator %1 is available.</b> Version %2 is installed.")
                        .arg(r.version, OE_VERSION);
        if (r.asset.isEmpty())
            t += "<br>" + L("Für diese Installation gibt es dort kein passendes Paket. Die Seite zeigt alle Dateien.",
                            "There is no matching package for this installation. The page shows all files.");
        say(t);
        if (!r.notes.trimmed().isEmpty()) {
            notes->setMarkdown(r.notes);
            notes->show();
        }
        go->setText(r.asset.isEmpty() ? L("Seite öffnen", "Open page") : L("Jetzt aktualisieren", "Update now"));
        go->show();
        go->setEnabled(true);
        skip->show();
    }
    void next() {
        if (ready) { // installed: start the new version
            const auto k = Updater::kind();
            const QString prog = k == Updater::AppImage ? qEnvironmentVariable("APPIMAGE") : "/usr/bin/gravinator";
            if (w->mc.jobActive() || !w->close())
                return;
            QProcess::startDetached(prog, {});
            accept();
            return;
        }
        if (rel.asset.isEmpty()) {
            QDesktopServices::openUrl(rel.page);
            return;
        }
        if (busyJob())
            return;
        load();
    }
    bool busyJob() {
        if (!w->mc.jobActive())
            return false;
        state->setText(L("Der Laser arbeitet noch. Bitte zuerst die Gravur beenden.",
                         "The laser is still working. Please finish the engraving first."));
        return true;
    }
    void stopLoad() {
        if (rep) {
            rep->disconnect(this);
            rep->abort();
            rep->deleteLater();
            rep = nullptr;
        }
        out.close();
    }
    void fail(const QString &t) {
        stopLoad();
        installing = false;
        say(t);
        end->setText(L("Schließen", "Close"));
        go->setText(L("Noch einmal versuchen", "Try again"));
        go->setEnabled(true);
        skip->show();
    }
    void load() {
        tmp = std::make_unique<QTemporaryDir>(); // readable for this user only
        out.setFileName(tmp->filePath(rel.asset));
        if (!tmp->isValid() || !out.open(QIODevice::WriteOnly)) {
            fail(L("Es lässt sich keine Datei anlegen. Ist die Festplatte voll?", "Cannot create a file. Is the disk full?"));
            return;
        }
        sum.reset();
        go->setEnabled(false);
        skip->hide();
        if (again)
            again->setEnabled(false);
        end->setText(L("Abbrechen", "Cancel"));
        state->setText(L("Lade Gravinator %1 …", "Downloading Gravinator %1 …").arg(rel.version));
        bar->setRange(0, 100);
        bar->setValue(0);
        bar->show();
        rep = net.get(request(rel.url));
        auto take = [this] {
            const QByteArray d = rep->readAll();
            sum.addData(d);
            return out.write(d) == d.size() && out.size() <= rel.size;
        };
        connect(rep, &QNetworkReply::readyRead, this, [this, take] {
            if (rep->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() != 200)
                return;
            if (!take())
                fail(L("Die Datei lässt sich nicht speichern.", "The file cannot be saved."));
            else if (rel.size > 0)
                bar->setValue(int(100 * out.size() / rel.size));
        });
        connect(rep, &QNetworkReply::finished, this, [this, take] {
            if (rep->error() != QNetworkReply::NoError) {
                fail(L("Das Laden wurde unterbrochen: %1", "The download was interrupted: %1").arg(rep->errorString()));
                return;
            }
            const bool ok = take() && out.flush();
            stopLoad();
            if (!ok || QString::fromLatin1(sum.result().toHex()) != rel.sha256) {
                tmp.reset();
                fail(L("Die geladene Datei ist beschädigt und wurde verworfen. Es wurde nichts verändert.",
                       "The downloaded file is damaged and was discarded. Nothing has been changed."));
                return;
            }
            install(out.fileName());
        });
    }
    void done() {
        installing = false;
        ready = true;
        say(L("<b>Gravinator %1 ist installiert.</b> Nach dem Neustart läuft die neue Version.",
              "<b>Gravinator %1 is installed.</b> The new version runs after a restart.")
                .arg(rel.version));
        notes->hide();
        end->setText(L("Später", "Later"));
        go->setText(L("Neu starten", "Restart"));
        go->setEnabled(true);
    }
    void install(const QString &f) {
        end->setText(L("Schließen", "Close"));
        bar->setRange(0, 0);
        const auto k = Updater::kind();
        if (busyJob()) {
            fail(state->text());
            return;
        }
        if (k == Updater::Setup) {
            // closes the program (asks about unsaved changes), then the installer replaces and restarts it
            if (!w->close()) {
                fail(L("Das Update wurde nicht installiert.", "The update was not installed."));
                return;
            }
            tmp->setAutoRemove(false); // the installer still needs it
            if (!QProcess::startDetached(f, {"/S", "/UPDATE"}))
                QMessageBox::warning(nullptr, "Gravinator",
                                     L("Der Installer ließ sich nicht starten. Er liegt hier:\n%1",
                                       "The installer could not be started. It is here:\n%1")
                                         .arg(QDir::toNativeSeparators(f)));
            accept();
            return;
        }
        if (k == Updater::AppImage) {
            namespace fs = std::filesystem;
            const QString old = QFileInfo(qEnvironmentVariable("APPIMAGE")).canonicalFilePath(), neu = old + ".new";
            QFile::remove(neu);
            std::error_code e;
            bool ok = QFile::copy(f, neu) &&
                      QFile::setPermissions(neu, QFile::permissions(old) | QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
            if (ok)
                fs::rename(neu.toStdString(), old.toStdString(), e); // in one step: there is always a complete file
            if (!ok || e) {
                QFile::remove(neu);
                fail(L("Die Datei lässt sich nicht ersetzen: %1\nLiegt sie in einem Ordner, in den du schreiben darfst?",
                       "Cannot replace the file: %1\nIs it in a folder you may write to?")
                         .arg(old));
                return;
            }
            done();
            return;
        }
        installing = true;
        end->setEnabled(false);
        state->setText(L("Gravinator %1 wird installiert. Dafür wird dein Passwort abgefragt.",
                         "Installing Gravinator %1. You will be asked for your password.")
                           .arg(rel.version));
        auto *p = new QProcess(this);
        p->setProcessChannelMode(QProcess::MergedChannels);
        connect(p, &QProcess::errorOccurred, this, [this, p](QProcess::ProcessError e) {
            if (e == QProcess::FailedToStart) {
                p->deleteLater();
                manual(L("Es konnte kein Passwort abgefragt werden.", "Could not ask for the password."));
            }
        });
        connect(p, &QProcess::finished, this, [this, p](int code, QProcess::ExitStatus s) {
            p->deleteLater();
            if (s == QProcess::NormalExit && code == 0)
                done();
            else if (code == 126)
                fail(L("Abgebrochen. Es wurde nichts verändert.", "Cancelled. Nothing has been changed."));
            else
                manual(code == 127 ? L("Es konnte kein Passwort abgefragt werden.", "Could not ask for the password.")
                                   : QString::fromLocal8Bit(p->readAll()).trimmed().right(600));
        });
        // the package needs no others, so no package list and no internet are involved
        p->start("pkexec", k == Updater::Deb ? QStringList{"dpkg", "-i", f} : QStringList{"rpm", "-U", "--nosignature", f});
    }
    // last resort: keep the checked package and show how to install it by hand
    void manual(const QString &why) {
        const QString dir = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
        QDir().mkpath(dir);
        const QString to = dir + "/" + rel.asset;
        QFile::remove(to);
        const bool kept = QFile::copy(tmp->filePath(rel.asset), to);
        fail(why.toHtmlEscaped().replace("\n", "<br>") +
             (kept ? "<br><br>" + L("Das Paket liegt hier und lässt sich auch von Hand installieren:<br>%1",
                                    "The package is here and can also be installed by hand:<br>%1")
                                      .arg(to.toHtmlEscaped())
                   : QString()));
    }
};
} // namespace

void updateDialog(MainWindow *w, const Release *r) { Dialog(w, r).exec(); }
