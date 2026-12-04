#include "backend.h"
#include "check.h"
#include "grades.h"

#include <QClipboard>
#include <QDate>
#include <QCoreApplication>
#include <QGuiApplication>
#include <QRandomGenerator>
#include <QRegularExpression>

Backend::Backend(QObject *parent) : QObject(parent) {
    connect(&m_process, &QProcess::finished, this, [this](int code) {
        const QString said = QString::fromUtf8(m_process.readAllStandardError()).trimmed();
        if (m_running != Check::profile()) { // Switched meanwhile
            emit changed();
            reload();
            if (!m_config["user"].toString().isEmpty())
                refresh();
            return;
        }
        if (m_process.arguments().value(0) == "test")
            emit tested(code ? said : QString());
        else
            m_problem = code ? said : QString();
        emit changed(); // No longer busy
        reload();
    });
    connect(&m_process, &QProcess::errorOccurred, this, [this] { m_problem = tr("The check could not run."); emit changed(); });
    Check::useProfile(Check::current());
    reload();
}
QVariantList Backend::profiles() const {
    QVariantList out;
    for (const auto &p : Check::profiles())
        out.append(QVariantMap{{"id", p.id}, {"name", p.name}});
    return out;
}
QString Backend::profile() const { return Check::profile(); }
void Backend::switchTo(const QString &id) {
    Check::useProfile(id);
    Check::saveProfiles(Check::profiles(), id);
    m_problem.clear();
    m_config.clear();
    m_state.clear();
    reload();
    emit changed();
    emit profilesChanged();
    emit switched();
    if (!m_config["user"].toString().isEmpty())
        refresh();
}
static QString nameProblem(const QString &name, const QString &except = {}) {
    if (name.isEmpty() || name.size() > 40)
        return Backend::tr("Give it a name of up to 40 letters.");
    for (const auto &p : Check::profiles())
        if (p.id != except && !p.name.compare(name, Qt::CaseInsensitive))
            return Backend::tr("There already is a profile with that name.");
    return {};
}
QString Backend::addProfile(const QString &typed) {
    const QString name = typed.simplified(), problem = nameProblem(name);
    if (!problem.isEmpty())
        return problem;
    const QString id = QString::number(QRandomGenerator::system()->generate64(), 36);
    auto all = Check::profiles();
    all.append({id, name});
    if (!Check::saveProfiles(all, id))
        return tr("The settings could not be saved.");
    switchTo(id);
    return {};
}
QString Backend::renameProfile(const QString &typed) {
    const QString name = typed.simplified(), problem = nameProblem(name, Check::profile());
    if (!problem.isEmpty())
        return problem;
    auto all = Check::profiles();
    for (auto &p : all)
        if (p.id == Check::profile())
            p.name = name;
    if (!Check::saveProfiles(all, Check::profile()))
        return tr("The settings could not be saved.");
    emit profilesChanged();
    return {};
}
QString Backend::removeProfile() {
    if (busy())
        return tr("It is being checked right now. Try again in a moment.");
    const QString problem = Check::removeProfile(Check::profile());
    if (problem.isEmpty())
        switchTo(Check::current());
    return problem;
}
void Backend::reload() {
    const auto config = m_config, state = m_state;
    m_config = Check::readMap("config.json");
    m_state = Check::readMap("state.json");
    if (m_state["account"].toString() != m_config["url"].toString() + ' ' + m_config["user"].toString())
        m_state.clear();
    if (config != m_config || state != m_state) // Nothing new must not rebuild what someone is typing in
        emit changed();
}
void Backend::start(const QStringList &args) {
    if (busy())
        return;
    m_running = Check::profile();
    m_process.start(QCoreApplication::applicationFilePath(), args + QStringList{"--profile", m_running});
    emit changed();
}
void Backend::refresh() { start({"check", "--force"}); }

QString Backend::signIn(const QString &url, const QString &user, const QString &password) {
    const QString base = Check::baseUrl(url);
    if (base.isEmpty())
        return tr("Enter the address you open StudentVUE at, such as https://district.edupoint.com.");
    if (user.trimmed().isEmpty() || password.isEmpty())
        return tr("Enter your user name and password.");
    if (!Check::storeSecret("password", password))
        return tr("The password could not be stored in the keyring.");
    m_config["url"] = base;
    m_config["user"] = user.trimmed();
    if (!Check::writeMap("config.json", m_config))
        return tr("The settings could not be saved.");
    reload();
    refresh();
    return {};
}
void Backend::signOut() {
    Check::storeSecret("password", {});
    m_config.remove("user");
    Check::writeMap("config.json", m_config);
    Check::writeMap("state.json", {});
    m_problem.clear();
    reload();
}
QString Backend::saveAlerts(bool notify, bool mail, const QString &email, const QString &smtpUser, const QString &smtpHost, const QString &password, bool phone, bool pc) {
    if (mail && (!email.contains('@') || !smtpUser.contains('@') || smtpHost.trimmed().isEmpty()))
        return tr("Email needs an address to send to, one to send from, and a mail server.");
    if (mail && password.isEmpty() && Check::secret("email").isEmpty())
        return tr("Paste the app password.");
    if (!password.isEmpty() && !Check::storeSecret("email", password.simplified().remove(' '))) // Google shows app passwords with spaces
        return tr("The email password could not be stored in the keyring.");
    m_config["notify"] = notify;
    m_config["phone"] = phone;
    if (m_config.contains("pc"))
        m_config["pc"] = pc;
    if (phone && m_config["topic"].toString().isEmpty()) { // Whoever knows it can read the alerts, so it is not guessable
        QString topic = "finals-";
        for (int i = 0; i < 16; ++i)
            topic += QChar("abcdefghjkmnpqrstuvwxyz23456789"[QRandomGenerator::system()->bounded(31)]);
        m_config["topic"] = topic;
    }
    m_config["mail"] = mail;
    m_config["email"] = email.trimmed();
    m_config["smtpUser"] = smtpUser.trimmed();
    m_config["smtpHost"] = smtpHost.trimmed();
    if (!Check::writeMap("config.json", m_config))
        return tr("The settings could not be saved.");
    emit changed();
    return {};
}
void Backend::test() { start({"test"}); }

void Backend::setPlan(const QString &id, const QVariantMap &plan) {
    auto plans = m_config["plans"].toMap();
    plans[id] = plan;
    m_config["plans"] = plans;
    Check::writeMap("config.json", m_config);
}
QVariantMap Backend::plan(const QVariantMap &course) const {
    const double known = Grades::finalWeight(course);
    QVariantMap plan{{"byPoints", false}, {"weight", known > 0 ? known : 20}, {"combine", false}, {"earlier", 0}, {"earlierWeight", 0}, {"category", ""}, {"worth", 100}, {"target", 90}};
    plan.insert(m_config["plans"].toMap()[course["id"].toString()].toMap());
    return plan;
}
QVariantMap Backend::finalOf(const QVariantMap &course, const QVariantMap &plan) const {
    // "finals" is there once someone chose, even if they chose none.
    const QStringList ids = plan.contains("finals") ? plan["finals"].toStringList() : Grades::finals(course);
    QStringList found, names;
    double left = 0;
    for (const auto &v : course["assignments"].toList()) {
        const auto a = v.toMap();
        if (!ids.contains(a["id"].toString()))
            continue;
        found.append(a["id"].toString());
        const bool open = Grades::open(a);
        names.append(open ? a["name"].toString() : tr("%1 (%2)").arg(a["name"].toString(), a["text"].toString()));
        left += open ? a["possible"].toDouble() : 0;
    }
    return {{"ids", found}, {"names", names.join(" + ")}, {"possible", left}, {"graded", !found.isEmpty() && left <= 0}};
}
void Backend::setScale(const QVariantList &scale) {
    m_config["scale"] = scale;
    Check::writeMap("config.json", m_config);
    emit changed();
}
QVariantList Backend::scale() const {
    const auto saved = m_config["scale"].toList();
    if (!saved.isEmpty())
        return saved;
    return {QVariantMap{{"letter", "A"}, {"from", 90}}, QVariantMap{{"letter", "B"}, {"from", 80}}, QVariantMap{{"letter", "C"}, {"from", 70}}, QVariantMap{{"letter", "D"}, {"from", 60}}};
}
static QVariant value(const std::optional<double> &v) { return v ? QVariant(*v) : QVariant::fromValue(nullptr); }
QVariant Backend::needed(const QVariantMap &course, const QVariantMap &p, double target) const {
    const auto final = finalOf(course, p);
    if (const auto ids = final["ids"].toStringList(); !ids.isEmpty())
        return value(Grades::neededOn(course, ids, target));
    if (p["byPoints"].toBool())
        return value(Grades::neededByPoints(course, p["category"].toString(), p["worth"].toDouble(), target));
    if (!course.contains("percent"))
        return QVariant::fromValue(nullptr);
    return value(Grades::neededByWeight(course["percent"].toDouble(), target, p["weight"].toDouble(), p["combine"].toBool() ? p["earlier"].toDouble() : 0, p["combine"].toBool() ? p["earlierWeight"].toDouble() : 0));
}
QVariant Backend::projected(const QVariantMap &course, const QVariantList &replaced, const QVariantList &added) const { return value(Grades::whatIf(course, replaced, added)); }
QString Backend::letter(double percent) const {
    for (const auto &s : scale())
        if (percent >= s.toMap()["from"].toDouble())
            return s.toMap()["letter"].toString();
    return "F";
}
int Backend::level(const QString &id, const QString &title) const {
    static const QRegularExpression harder("\\b(AP|IB|H|HN|HON|Honors)\\b", QRegularExpression::CaseInsensitiveOption);
    const auto levels = m_config["levels"].toMap();
    return levels.contains(id) ? levels[id].toInt() : harder.match(title).hasMatch() ? 1 : 0;
}
static QString letterOf(const QVariantMap &course, const Backend &backend) {
    static const QRegularExpression mark("^[A-DF][+-]?$");
    const QString given = course["letter"].toString();
    return mark.match(given).hasMatch() ? given : course.contains("percent") ? backend.letter(course["percent"].toDouble()) : QString();
}
bool Backend::semester() const { return !Check::semesterKey(period(), QDate::currentDate()).isEmpty(); }
QVariantList Backend::semesters() const {
    QVariantList out;
    const auto file = Check::readMap("semesters.json");
    const auto all = file["account"].toString() == m_config["url"].toString() + ' ' + m_config["user"].toString() ? file["all"].toMap() : QVariantMap();
    const QString current = Check::semesterKey(period(), QDate::currentDate());
    for (auto it = all.begin(); it != all.end(); ++it) {
        if (it.key() == current)
            continue;
        QVariantList marks;
        for (const auto &v : it.value().toList()) {
            const auto c = v.toMap();
            const int l = level(c["id"].toString(), c["title"].toString());
            if (l != 2)
                marks.append(QVariantMap{{"letter", letterOf(c, *this)}, {"level", l}});
        }
        const bool plusMinus = m_config["plusMinus"].toBool();
        if (const auto g = Grades::gpa(marks, false, plusMinus))
            out.append(QVariantMap{{"label", it.key()}, {"gpa", *g}, {"weighted", Grades::gpa(marks, true, plusMinus).value_or(*g)}, {"count", marks.size()}, {"own", false}});
    }
    for (const auto &v : m_config["semesters"].toList()) {
        auto s = v.toMap();
        s["own"] = true;
        out.append(s);
    }
    return out;
}
QVariantList Backend::outcomes(const QVariantMap &course, const QVariantMap &a) const {
    QVariantList out;
    for (const double part : {0., .7, 1.})
        out.append(value(Grades::whatIf(course, {QVariantMap{{"id", a["id"]}, {"points", a["possible"].toDouble() * part}}}, {})));
    return out;
}
QVariantList Backend::overview() const {
    QVariantList out;
    for (const auto &v : courses()) {
        const auto c = v.toMap(), p = plan(c), final = finalOf(c, p);
        QVariantList needs;
        for (const auto &s : scale()) {
            const auto row = s.toMap();
            needs.append(QVariantMap{{"letter", row["letter"]}, {"from", row["from"]}, {"need", needed(c, p, row["from"].toDouble())}});
        }
        const QString id = c["id"].toString();
        out.append(QVariantMap{{"course", c}, {"target", p["target"]}, {"needed", final["graded"].toBool() ? QVariant::fromValue(nullptr) : needed(c, p, p["target"].toDouble())},
            {"final", final}, {"guess", final["ids"].toStringList().isEmpty() && !m_config["plans"].toMap().contains(id) && Grades::finalWeight(c) <= 0},
            {"study", final["graded"].toBool() ? Grades::study({}) : Grades::study(needs)},
            {"likely", Grades::likely(c, QString())}, {"level", level(id, c["title"].toString())},
            {"letter", letterOf(c, *this)}});
    }
    return out;
}
void Backend::set(const QString &key, const QVariant &v) {
    m_config[key] = v;
    Check::writeMap("config.json", m_config);
    emit changed();
}
QVariant Backend::gpa(const QVariantList &marks, bool weighted, bool plusMinus) const { return value(Grades::gpa(marks, weighted, plusMinus)); }
void Backend::copy(const QString &text) const { QGuiApplication::clipboard()->setText(text); }
