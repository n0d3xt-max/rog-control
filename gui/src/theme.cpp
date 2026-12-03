#include "theme.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTextStream>
#include <QTimer>

Theme::Theme(const QString &themeDir, QObject *parent)
    : QObject(parent),
      m_themeDir(themeDir.isEmpty()
                     ? QDir::homePath() + "/.local/state/omarchy/current/theme"
                     : themeDir) {
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, [this]() {
        // Theme switches replace symlinks/files, so re-arm watcher after a brief beat.
        QTimer::singleShot(80, this, &Theme::reload);
    });
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, [this]() {
        QTimer::singleShot(80, this, &Theme::reload);
    });
    reload();
}

void Theme::reload() {
    loadColors();
    loadHyprlandRadius();
    armWatcher();
    emit changed();
}

void Theme::armWatcher() {
    if (!m_watcher.files().isEmpty()) m_watcher.removePaths(m_watcher.files());
    if (!m_watcher.directories().isEmpty()) m_watcher.removePaths(m_watcher.directories());

    QString colorsPath = m_themeDir + "/colors.toml";
    if (QFileInfo::exists(colorsPath)) m_watcher.addPath(colorsPath);
    if (QFileInfo::exists(m_themeDir)) m_watcher.addPath(m_themeDir);
    QString parentDir = QFileInfo(m_themeDir).absolutePath();
    if (QFileInfo::exists(parentDir)) m_watcher.addPath(parentDir);
}

void Theme::loadColors() {
    m_background = QColor("#111217");
    m_surface = QColor("#1A1C24");
    m_surfaceAlt = QColor("#232631");
    m_foreground = QColor("#ECEFF4");
    m_muted = QColor("#9BA3B4");
    m_accent = QColor("#FFD60A");

    QFile f(m_themeDir + "/colors.toml");
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return;

    QTextStream in(&f);
    QRegularExpression rx(R"(^\s*([a-zA-Z0-9_]+)\s*=\s*["'](#[0-9A-Fa-f]{6})["'])");
    while (!in.atEnd()) {
        auto m = rx.match(in.readLine());
        if (!m.hasMatch()) continue;
        QString key = m.captured(1);
        QColor c(m.captured(2));
        if (!c.isValid()) continue;
        if (key == "background") {
            m_background = c;
            m_surface = c.lighter(128);
            m_surfaceAlt = c.lighter(155);
        } else if (key == "foreground") {
            m_foreground = c;
            m_muted = c;
            m_muted.setAlphaF(0.65);
        } else if (key == "accent") {
            m_accent = c;
        }
    }
}

void Theme::loadHyprlandRadius() {
    QProcess proc;
    proc.start("hyprctl", {"getoption", "decoration:rounding"});
    if (!proc.waitForFinished(400)) {
        m_radius = 0;
        return;
    }
    QString out = QString::fromUtf8(proc.readAllStandardOutput());
    QRegularExpression rx(R"(int:\s*(\d+))");
    auto m = rx.match(out);
    m_radius = m.hasMatch() ? qBound(0, m.captured(1).toInt(), 20) : 0;
}
