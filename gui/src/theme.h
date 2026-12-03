#pragma once

#include <QColor>
#include <QFileSystemWatcher>
#include <QObject>
#include <QString>

class Theme : public QObject {
    Q_OBJECT
    Q_PROPERTY(QColor background READ background NOTIFY changed)
    Q_PROPERTY(QColor surface READ surface NOTIFY changed)
    Q_PROPERTY(QColor surfaceAlt READ surfaceAlt NOTIFY changed)
    Q_PROPERTY(QColor foreground READ foreground NOTIFY changed)
    Q_PROPERTY(QColor muted READ muted NOTIFY changed)
    Q_PROPERTY(QColor accent READ accent NOTIFY changed)
    Q_PROPERTY(int radius READ radius NOTIFY changed)

public:
    explicit Theme(const QString &themeDir = QString(), QObject *parent = nullptr);

    QColor background() const { return m_background; }
    QColor surface() const { return m_surface; }
    QColor surfaceAlt() const { return m_surfaceAlt; }
    QColor foreground() const { return m_foreground; }
    QColor muted() const { return m_muted; }
    QColor accent() const { return m_accent; }
    int radius() const { return m_radius; }

    Q_INVOKABLE void reload();

signals:
    void changed();

private:
    void armWatcher();
    void loadColors();
    void loadHyprlandRadius();

    QString m_themeDir;
    QFileSystemWatcher m_watcher;
    QColor m_background{"#111217"};
    QColor m_surface{"#1A1C24"};
    QColor m_surfaceAlt{"#232631"};
    QColor m_foreground{"#ECEFF4"};
    QColor m_muted{"#9BA3B4"};
    QColor m_accent{"#FFD60A"};
    int m_radius = 0;
};
