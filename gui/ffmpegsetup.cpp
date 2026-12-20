// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#include "ffmpegsetup.hpp"

#include "appinfo.hpp"
#include "i18n_qt.hpp"
#include "theme.hpp"
#include "util.hpp"

#include <QApplication>
#include <QCheckBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDirIterator>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QProcess>
#include <QProgressDialog>
#include <QPushButton>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTextBrowser>
#include <QTimer>
#include <QVBoxLayout>

#ifdef _WIN32
#include <windows.h>
#endif

namespace ffmpegsetup {

namespace {

[[maybe_unused]] QString qs(const std::string& s) { return QString::fromStdString(s); }  // Windows only

bool runs(const char* tool) {
    std::string out;
    return visualtv::run_capture({tool, "-version"}, out) == 0 && out.find("version") != std::string::npos;
}

// GPL v3 text: shipped with the Windows package (licenses/), on Linux from the system
QString gplText() {
    const QString exeDir = QCoreApplication::applicationDirPath();
    for (const QString& f : {exeDir + "/licenses/GPL-3.0.txt", QStringLiteral("/usr/share/common-licenses/GPL-3"),
                             QStringLiteral("/usr/share/licenses/common/GPL3/license.txt")}) {
        QFile file(f);
        if (file.open(QIODevice::ReadOnly)) return QString::fromUtf8(file.readAll());
    }
    return {};
}

// Show FFmpeg's licence terms; true only if the user accepted them.
bool acceptLicence(QWidget* parent) {
    QDialog dlg(parent);
    dlg.setWindowTitle(T("ffmpeg.licence.title"));
    dlg.resize(760, 620);
    auto* v = new QVBoxLayout(&dlg);
#ifdef _WIN32
    auto* intro = new QLabel(T("ffmpeg.licence.intro_win").arg(appinfo::name()), &dlg);
#else
    auto* intro = new QLabel(T("ffmpeg.licence.intro_linux").arg(appinfo::name()), &dlg);
#endif
    intro->setWordWrap(true);
    intro->setOpenExternalLinks(true);
    v->addWidget(intro);
    auto* text = new QTextBrowser(&dlg);
    const QString gpl = gplText();
    if (!gpl.isEmpty()) text->setPlainText(gpl);
    else text->setHtml(T("ffmpeg.licence.full_text").arg(QStringLiteral("<a href='https://www.gnu.org/licenses/gpl-3.0.html'>gnu.org/licenses/gpl-3.0</a>")));
    text->setOpenExternalLinks(true);
    // readable on light and dark themes; the agree button looks disabled until the box is ticked
    const Theme& th = theme();
    dlg.setStyleSheet(QStringLiteral("QTextBrowser { background: %1; color: %2; border: 1px solid %3; border-radius: 8px; padding: 6px; }"
                                     "QPushButton:disabled { background: transparent; color: %4; border: 1px solid %4; }")
                          .arg(th.bgBottom.name(), th.text.name(), th.panelBorder.name(QColor::HexArgb), th.textDim.name()));
    intro->setText(intro->text().replace(QStringLiteral("<a href="), QStringLiteral("<a style='color:%1' href=").arg(th.accent2.name())));
    v->addWidget(text, 1);
    auto* agree = new QCheckBox(T("ffmpeg.licence.agree"), &dlg);
    v->addWidget(agree);
    auto* bb = new QDialogButtonBox(&dlg);
    auto* ok = bb->addButton(
#ifdef _WIN32
        T("ffmpeg.licence.accept_download"),
#else
        T("ffmpeg.licence.accept_install"),
#endif
        QDialogButtonBox::AcceptRole);
    bb->addButton(T("ffmpeg.btn.cancel"), QDialogButtonBox::RejectRole);
    ok->setEnabled(false);
    QObject::connect(agree, &QCheckBox::toggled, ok, &QPushButton::setEnabled);
    QObject::connect(bb, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    v->addWidget(bb);
    return dlg.exec() == QDialog::Accepted && agree->isChecked();
}

#ifdef _WIN32
// Add `dir` to the user's PATH (HKCU\Environment), keeping the value's type (REG_EXPAND_SZ), and tell running
// programs (Explorer) about it.
bool addToUserPath(const QString& dir) {
    HKEY key;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Environment", 0, KEY_READ | KEY_WRITE, &key) != ERROR_SUCCESS) return false;
    DWORD type = REG_EXPAND_SZ, size = 0;
    std::wstring cur;
    if (RegQueryValueExW(key, L"Path", nullptr, &type, nullptr, &size) == ERROR_SUCCESS && size > 0) {
        cur.resize(size / sizeof(wchar_t));
        RegQueryValueExW(key, L"Path", nullptr, &type, reinterpret_cast<BYTE*>(cur.data()), &size);
        while (!cur.empty() && cur.back() == L'\0') cur.pop_back();
    } else {
        type = REG_EXPAND_SZ;
    }
    const std::wstring add = QDir::toNativeSeparators(dir).toStdWString();
    bool ok = true;
    if (QString::fromStdWString(cur).split(';').contains(QString::fromStdWString(add), Qt::CaseInsensitive) == false) {
        std::wstring nv = cur.empty() ? add : cur + (cur.back() == L';' ? L"" : L";") + add;
        ok = RegSetValueExW(key, L"Path", 0, type == REG_SZ ? REG_SZ : REG_EXPAND_SZ, reinterpret_cast<const BYTE*>(nv.c_str()),
                            DWORD((nv.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS;
    }
    RegCloseKey(key);
    DWORD_PTR res;
    SendMessageTimeoutW(HWND_BROADCAST, WM_SETTINGCHANGE, 0, reinterpret_cast<LPARAM>(L"Environment"), SMTO_ABORTIFHUNG, 3000, &res);
    return ok;
}

// Newest stable "ffmpeg-n<ver>-latest-win64-gpl-<ver>.zip" of BtbN's "latest" release (falls back to master).
QUrl findDownload(QNetworkAccessManager& net, QString& name) {
    QNetworkRequest rq(QUrl(QStringLiteral("https://api.github.com/repos/BtbN/FFmpeg-Builds/releases/latest")));
    rq.setRawHeader("Accept", "application/vnd.github+json");
    rq.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("VisualTV-ffmpeg-setup"));
    QNetworkReply* r = net.get(rq);
    QEventLoop loop;
    QObject::connect(r, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    QTimer::singleShot(20000, &loop, &QEventLoop::quit);
    loop.exec();
    QUrl best(QStringLiteral("https://github.com/BtbN/FFmpeg-Builds/releases/download/latest/ffmpeg-master-latest-win64-gpl.zip"));
    name = QStringLiteral("ffmpeg-master-latest-win64-gpl.zip");
    if (r->isFinished() && r->error() == QNetworkReply::NoError) {
        static const QRegularExpression re(QStringLiteral("^ffmpeg-n(\\d+)\\.(\\d+)-latest-win64-gpl-[\\d.]+\\.zip$"));
        int bestV = -1;
        for (const auto& a : QJsonDocument::fromJson(r->readAll()).object().value("assets").toArray()) {
            const QString n = a.toObject().value("name").toString();
            const auto m = re.match(n);
            if (!m.hasMatch()) continue;
            const int vv = m.captured(1).toInt() * 1000 + m.captured(2).toInt();
            if (vv > bestV) {
                bestV = vv;
                best = QUrl(a.toObject().value("browser_download_url").toString());
                name = n;
            }
        }
    }
    r->deleteLater();
    return best;
}

bool setupWindows(QWidget* parent) {
    QNetworkAccessManager net;
    QString name;
    const QUrl url = findDownload(net, name);
    const QString base = QFileInfo(qs(visualtv::tools_dir())).absolutePath();  // …/visualtv/ffmpeg
    QDir().mkpath(base);
    const QString zip = base + "/" + name, tmp = base + "/unpack";

    QProgressDialog prog(T("ffmpeg.setup.loading").arg(name), T("ffmpeg.btn.cancel"), 0, 100, parent);
    prog.setWindowTitle(T("ffmpeg.setup.title"));
    prog.setWindowModality(Qt::WindowModal);
    prog.setMinimumDuration(0);
    prog.setValue(0);
    QFile out(zip);
    if (!out.open(QIODevice::WriteOnly)) {
        QMessageBox::warning(parent, T("ffmpeg.setup.title"), T("ffmpeg.setup.cannot_write").arg(base));
        return false;
    }
    QNetworkRequest rq(url);
    rq.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("VisualTV-ffmpeg-setup"));
    QNetworkReply* r = net.get(rq);
    QEventLoop loop;
    QObject::connect(r, &QNetworkReply::readyRead, &loop, [&] { out.write(r->readAll()); });
    QObject::connect(r, &QNetworkReply::downloadProgress, &loop, [&](qint64 got, qint64 total) {
        if (total > 0) prog.setValue(int(got * 100 / total));
        prog.setLabelText(T("ffmpeg.setup.loading_progress").arg(name).arg(got / 1048576).arg(total > 0 ? total / 1048576 : 0));
    });
    QObject::connect(&prog, &QProgressDialog::canceled, r, &QNetworkReply::abort);
    QObject::connect(r, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    loop.exec();
    out.write(r->readAll());
    out.close();
    const bool okDl = r->error() == QNetworkReply::NoError;
    const QString err = r->errorString();
    r->deleteLater();
    if (!okDl) {
        QFile::remove(zip);
        if (!prog.wasCanceled())
            QMessageBox::warning(parent, T("ffmpeg.setup.title"), T("ffmpeg.setup.download_failed").arg(err));
        return false;
    }
    // unpack with Windows' own tar (Windows 10 and later)
    prog.setLabelText(T("ffmpeg.setup.unpacking"));
    prog.setRange(0, 0);
    QDir(tmp).removeRecursively();
    QDir().mkpath(tmp);
    QProcess tar;
    tar.start(QStringLiteral("tar"), {QStringLiteral("-xf"), QDir::toNativeSeparators(zip), QStringLiteral("-C"), QDir::toNativeSeparators(tmp)});
    while (!tar.waitForFinished(100)) QCoreApplication::processEvents();
    QString binDir;
    for (QDirIterator it(tmp, {QStringLiteral("ffmpeg.exe")}, QDir::Files, QDirIterator::Subdirectories); it.hasNext();) {
        binDir = QFileInfo(it.next()).absolutePath();
        break;
    }
    if (binDir.isEmpty() || !QFile::exists(binDir + "/ffprobe.exe")) {
        QMessageBox::warning(parent, T("ffmpeg.setup.title"), T("ffmpeg.setup.unpack_failed").arg(tar.errorString()));
        return false;
    }
    const QString dest = qs(visualtv::tools_dir());
    QDir(dest).removeRecursively();
    QDir().mkpath(dest);
    for (const QString& f : {QStringLiteral("ffmpeg.exe"), QStringLiteral("ffprobe.exe")}) QFile::copy(binDir + "/" + f, dest + "/" + f);
    QFile::copy(QFileInfo(binDir).absolutePath() + "/LICENSE.txt", base + "/LICENSE.txt");  // the build's own licence text
    QDir(tmp).removeRecursively();
    QFile::remove(zip);
    addToUserPath(dest);
    visualtv::use_tools_dir();  // this process (and everything it starts) finds it right away
    return true;
}
#else
bool setupLinux(QWidget* parent) {
    const bool apt = !QStandardPaths::findExecutable(QStringLiteral("apt-get")).isEmpty();
    const bool pk = !QStandardPaths::findExecutable(QStringLiteral("pkexec")).isEmpty();
    if (!apt || !pk) {
        QMessageBox::information(parent, T("ffmpeg.setup.title"),
                                 T("ffmpeg.setup.use_package_manager"));
        return false;
    }
    QProgressDialog prog(T("ffmpeg.setup.installing"), QString(), 0, 0, parent);
    prog.setWindowTitle(T("ffmpeg.setup.title"));
    prog.setWindowModality(Qt::WindowModal);
    prog.setMinimumDuration(0);
    prog.show();
    QProcess p;
    p.setProcessChannelMode(QProcess::MergedChannels);
    p.start(QStringLiteral("pkexec"), {QStringLiteral("apt-get"), QStringLiteral("install"), QStringLiteral("-y"), QStringLiteral("ffmpeg")});
    while (!p.waitForFinished(100)) QCoreApplication::processEvents();
    if (p.exitStatus() != QProcess::NormalExit || p.exitCode() != 0) {
        prog.close();
        const QString log = QString::fromLocal8Bit(p.readAll()).right(600);
        QMessageBox::warning(parent, T("ffmpeg.setup.title"),
                             T("ffmpeg.setup.install_failed").arg(p.exitCode()).arg(log));
        return false;
    }
    return true;
}
#endif

}  // namespace

bool available() { return runs("ffmpeg") && runs("ffprobe"); }

bool runSetup(QWidget* parent) {
    if (!acceptLicence(parent)) return false;
#ifdef _WIN32
    const bool done = setupWindows(parent);
#else
    const bool done = setupLinux(parent);
#endif
    if (!done) return false;
    if (available()) {
        QMessageBox::information(parent, T("ffmpeg.setup.title"), T("ffmpeg.setup.done").arg(appinfo::name()));
        return true;
    }
    QMessageBox::warning(parent, T("ffmpeg.setup.title"), T("ffmpeg.setup.not_starting"));
    return false;
}

void checkAtStart(QWidget* parent) {
    QTimer::singleShot(1200, parent, [parent] {
        if (available()) return;
        QMessageBox box(parent);
        box.setIcon(QMessageBox::Warning);
        box.setWindowTitle(T("ffmpeg.missing.title"));
        box.setText(T("ffmpeg.missing.text"));
#ifdef _WIN32
        box.setInformativeText(T("ffmpeg.missing.info_win").arg(appinfo::name()));
#else
        box.setInformativeText(T("ffmpeg.missing.info_linux").arg(appinfo::name()));
#endif
        auto* go = box.addButton(
#ifdef _WIN32
            T("ffmpeg.missing.btn_download"),
#else
            T("ffmpeg.missing.btn_install"),
#endif
            QMessageBox::AcceptRole);
        box.addButton(T("ffmpeg.missing.btn_later"), QMessageBox::RejectRole);
        box.setDefaultButton(go);
        box.exec();
        if (box.clickedButton() == go) runSetup(parent);
    });
}

}  // namespace ffmpegsetup
