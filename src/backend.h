#pragma once
#include "grades.h"
#include <QObject>
#include <QProcess>
#include <QVariant>

// What the window shows. Every fetch is a `finals check` beside it, the same one the timer runs.
class Backend : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantMap config READ config NOTIFY changed)
    Q_PROPERTY(QVariantList courses READ courses NOTIFY changed)
    Q_PROPERTY(QString period READ period NOTIFY changed)
    Q_PROPERTY(QString checked READ checked NOTIFY changed)
    Q_PROPERTY(QString problem READ problem NOTIFY changed)
    Q_PROPERTY(bool semester READ semester NOTIFY changed)
    Q_PROPERTY(QVariantList profiles READ profiles NOTIFY profilesChanged) // [{id, name}]
    Q_PROPERTY(QString profile READ profile NOTIFY profilesChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
public:
    explicit Backend(QObject *parent = nullptr);
    QVariantMap config() const { return m_config; }
    QVariantList courses() const { return m_state["gradebook"].toMap()["courses"].toList(); }
    QString period() const { return m_state["gradebook"].toMap()["period"].toString(); }
    QString checked() const { return m_state["checked"].toString(); }
    QString problem() const { return m_problem.isEmpty() ? m_state["problem"].toString().isEmpty() ? (!m_state["mailProblem"].toString().isEmpty() ? m_state["mailProblem"] : !m_state["phoneProblem"].toString().isEmpty() ? m_state["phoneProblem"] : m_state["pcProblem"]).toString() : m_state["problem"].toString() : m_problem; }
    bool semester() const;
    bool busy() const { return m_process.state() != QProcess::NotRunning; }

    QVariantList profiles() const;
    QString profile() const;

    Q_INVOKABLE void switchTo(const QString &id);
    Q_INVOKABLE QString addProfile(const QString &name); // A problem, or ""; it becomes the current one
    Q_INVOKABLE QString renameProfile(const QString &name);
    Q_INVOKABLE QString removeProfile(); // The current one
    Q_INVOKABLE void reload();
    Q_INVOKABLE void refresh();
    Q_INVOKABLE QString signIn(const QString &url, const QString &user, const QString &password); // A problem, or ""
    Q_INVOKABLE void signOut();
    Q_INVOKABLE QString saveAlerts(bool notify, bool mail, const QString &email, const QString &smtpUser, const QString &smtpHost, const QString &password, bool phone, bool pc);
    Q_INVOKABLE void test();
    Q_INVOKABLE void setPlan(const QString &courseId, const QVariantMap &plan); // How the final counts
    Q_INVOKABLE QVariantMap plan(const QVariantMap &course) const;
    Q_INVOKABLE QVariantMap finalOf(const QVariantMap &course, const QVariantMap &plan) const; // {ids, names, possible: what is left to score, graded}
    Q_INVOKABLE void setScale(const QVariantList &scale); // [{letter, from}]
    Q_INVOKABLE QVariantList scale() const;
    Q_INVOKABLE QVariant needed(const QVariantMap &course, const QVariantMap &plan, double target) const; // Percent, or null
    Q_INVOKABLE QVariant projected(const QVariantMap &course, const QVariantList &replaced, const QVariantList &added) const;
    Q_INVOKABLE QVariantList history(const QVariantMap &course) const { return Grades::history(course); }
    Q_INVOKABLE QVariantList overview() const; // [{course, target, needed, final, study, level, letter}]
    Q_INVOKABLE QVariantList semesters() const; // Past ones: [{label, gpa, weighted, count, own}], own: typed in
    Q_INVOKABLE QVariantMap likely(const QVariantMap &course, const QString &category) const { return Grades::likely(course, category); }
    Q_INVOKABLE QVariantList outcomes(const QVariantMap &course, const QVariantMap &assignment) const; // With nothing, 70% and all of it
    Q_INVOKABLE void set(const QString &key, const QVariant &value);
    Q_INVOKABLE QVariant gpa(const QVariantList &marks, bool weighted, bool plusMinus) const;
    Q_INVOKABLE void copy(const QString &text) const;
    Q_INVOKABLE QString letter(double percent) const;
signals:
    void changed();
    void profilesChanged();
    void switched();
    void tested(const QString &problem);
private:
    int level(const QString &id, const QString &title) const;
    void start(const QStringList &args);
    QVariantMap m_config, m_state;
    QString m_problem, m_running; // m_running: the profile being checked
    QProcess m_process;
};
