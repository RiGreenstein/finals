#pragma once

#include <QColor>
#include <QFileSystemWatcher>
#include <QHash>
#include <QObject>
#include <QProcess>
#include <QTimer>

class Theme : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString accent READ accent NOTIFY changed)
    Q_PROPERTY(QString accentForeground READ accentForeground NOTIFY changed)
    Q_PROPERTY(int radius READ radius NOTIFY changed)
    Q_PROPERTY(bool dark READ dark NOTIFY changed)
    Q_PROPERTY(QColor background READ background NOTIFY changed)
    Q_PROPERTY(QColor foreground READ foreground NOTIFY changed)
    Q_PROPERTY(QColor panel READ panel NOTIFY changed)
    Q_PROPERTY(QColor raised READ raised NOTIFY changed)
    Q_PROPERTY(QColor line READ line NOTIFY changed)
    Q_PROPERTY(QColor secondary READ secondary NOTIFY changed)
    Q_PROPERTY(QColor red READ red NOTIFY changed)
    Q_PROPERTY(QColor green READ green NOTIFY changed)
    Q_PROPERTY(QColor yellow READ yellow NOTIFY changed)

public:
    explicit Theme(const QString &currentDirectory = {}, QObject *parent = nullptr, const QString &hyprctl = {});
    ~Theme() override;

    QString accent() const { return m_colors.value("accent", "#FFD60A"); }
    QString accentForeground() const;
    int radius() const { return m_radius; }

    bool dark() const { return background().lightnessF() < .5; }
    QColor background() const { return color("background", "#16171d"); }
    QColor foreground() const { return color("foreground", "#d6d8df"); }
    // Derived from the two colors every theme has, so contrast holds whatever the theme's own grays are.
    QColor panel() const { return mix(.035); }
    QColor raised() const { return mix(.09); }
    QColor line() const { return mix(.16); }
    QColor secondary() const { return mix(.68); }
    QColor red() const { return color("red", "#f7768e"); }
    QColor green() const { return color("green", "#9ece6a"); }
    QColor yellow() const { return color("yellow", "#e0af68"); }

    static QHash<QString, QString> readColors(const QString &path);

signals:
    void changed();

private:
    void reload();
    void refreshRounding();
    QColor color(const QString &name, const char *fallback) const { return QColor(m_colors.value(name, fallback)); }
    QColor mix(double amount) const;

    QString m_directory;
    QHash<QString, QString> m_colors;
    QFileSystemWatcher m_watcher;
    QTimer m_debounce;
    QString m_hyprctl;
    int m_radius = 0;
    QProcess m_roundingProcess;
    QTimer m_roundingPoll, m_roundingTimeout;
};
