#include "check.h"
#include "grades.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QRegularExpression>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QProcess>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTemporaryFile>
#include <QUrl>
#include <QXmlStreamReader>
#include <algorithm>
#include <cmath>
#ifdef Q_OS_WIN
#include <windows.h>
#include <wincrypt.h>
#endif

namespace {
QString tr(const char *text) { return QCoreApplication::translate("Check", text); }
constexpr qint64 MaxReply = 32 << 20;

struct Reply { int status = 0; QByteArray body; QString error; QUrl location; };

// A null body gets the page instead. Cookies last as long as the process.
Reply post(const QString &url, const QByteArray &body, const QList<std::pair<QByteArray, QByteArray>> &headers) {
    static QNetworkAccessManager net;
    QNetworkRequest request{QUrl(url)};
    // Never followed: the password must reach no other host.
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setTransferTimeout(30000);
    for (const auto &[name, value] : headers)
        request.setRawHeader(name, value);
    auto *reply = body.isNull() ? net.get(request) : net.post(request, body);
    QEventLoop loop;
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    QObject::connect(reply, &QNetworkReply::downloadProgress, reply, [reply](qint64 got) { if (got > MaxReply) reply->abort(); });
    loop.exec();
    Reply out{reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), reply->readAll(), {}, reply->attribute(QNetworkRequest::RedirectionTargetAttribute).toUrl()};
    if (out.status == 0)
        out.error = reply->errorString();
    reply->deleteLater();
    return out;
}

struct Result { QVariantMap gradebook; QString problem; bool rejected = false; bool appBlocked = false; QVariantMap previous{}; };

// The current app's API. Nothing at all (no problem either) means the district does not have it.
Result viaJson(const QString &base, const QString &user, const QString &password) {
    const QString api = base + "/api/v1/mobile/PXPWebServices/";
    auto call = [&](const char *method, const QByteArray &authorization, const QVariantMap &request) {
        const QByteArray inner = QJsonDocument::fromVariant(request).toJson(QJsonDocument::Compact);
        const QVariantMap body{{"arguments", QVariantMap{{"request", QString::fromUtf8(inner)}}}};
        return post(api + method, QJsonDocument::fromVariant(body).toJson(QJsonDocument::Compact),
                    {{"Content-Type", "application/json"}, {"User-Agent", "ksoap"}, {"AppNameOSAndVersion", "StudentVUE|Android|1.9.16"}, {"Authorization", authorization}});
    };
    Reply r = call("AttemptLogin", "Basic " + (user + ':' + password).toUtf8().toBase64(),
                   {{"userID", QVariant::fromValue(nullptr)}, {"password", QVariant::fromValue(nullptr)}, {"userType", "Student"}});
    if (!r.error.isEmpty())
        return {{}, tr("StudentVUE could not be reached: %1").arg(r.error)};
    auto o = QJsonDocument::fromJson(r.body).object();
    if (r.status == 401 || r.status == 403)
        return {{}, tr("StudentVUE did not accept the user name or password."), true};
    if (r.status >= 500)
        return {{}, tr("StudentVUE has a problem (HTTP %1). Try again later.").arg(r.status)};
    if (o.isEmpty())
        return {};
    auto message = [](const QJsonObject &o) { return o["error"].toObject()["message"].toString().left(300); };
    const QString token = o["access_token"].toString();
    if (token.isEmpty() && message(o).contains("UPD5304")) // Only the newest official app is let in
        return {{}, {}, false, true};
    if (token.isEmpty())
        return {{}, tr("StudentVUE refused the sign-in: %1").arg(message(o)), o["error"].toObject()["code"].toString() != "500"};
    r = call("Gradebook", "Bearer " + token.toUtf8(), {{"reportPeriod", ""}, {"concurrentSchOrgYearGU", ""}, {"childIntID", 0}, {"languageCode", "en"}});
    o = QJsonDocument::fromJson(r.body).object();
    const auto data = o["data"].toObject();
    if (data["traditionalGradebook"].isObject())
        return {Grades::fromJson(data["traditionalGradebook"].toObject().toVariantMap()), {}};
    if (data["standardsGradebook"].isObject())
        return {{}, tr("Your school uses standards-based grades, which Finals cannot calculate with.")};
    return {{}, message(o).isEmpty() ? tr("StudentVUE sent no grades (HTTP %1).").arg(r.status) : message(o)};
}

// The older API, still on in some districts.
Result viaSoap(const QString &base, const QString &user, const QString &password) {
    const QString envelope = QStringLiteral("<?xml version=\"1.0\" encoding=\"utf-8\"?><soap:Envelope xmlns:xsi=\"http://www.w3.org/2001/XMLSchema-instance\" "
        "xmlns:xsd=\"http://www.w3.org/2001/XMLSchema\" xmlns:soap=\"http://schemas.xmlsoap.org/soap/envelope/\"><soap:Body>"
        "<ProcessWebServiceRequest xmlns=\"http://edupoint.com/webservices/\"><userID>%1</userID><password>%2</password><skipLoginLog>1</skipLoginLog>"
        "<parent>0</parent><webServiceHandleName>PXPWebServices</webServiceHandleName><methodName>Gradebook</methodName>"
        "<paramStr>&lt;Parms&gt;&lt;ChildIntID&gt;0&lt;/ChildIntID&gt;&lt;/Parms&gt;</paramStr></ProcessWebServiceRequest></soap:Body></soap:Envelope>")
        .arg(user.toHtmlEscaped(), password.toHtmlEscaped()); // Both at once, so a "%2" in the name stays as it is
    const Reply r = post(base + "/Service/PXPCommunication.asmx", envelope.toUtf8(),
                         {{"Content-Type", "text/xml; charset=utf-8"}, {"SOAPAction", "http://edupoint.com/webservices/ProcessWebServiceRequest"}});
    if (!r.error.isEmpty())
        return {{}, tr("StudentVUE could not be reached: %1").arg(r.error)};
    QXmlStreamReader xml(r.body);
    QString inner;
    while (!xml.atEnd())
        if (xml.readNext() == QXmlStreamReader::StartElement && xml.name() == QLatin1String("ProcessWebServiceRequestResult"))
            inner = xml.readElementText();
    if (inner.isEmpty())
        return {{}, tr("No StudentVUE was found at that address (HTTP %1).").arg(r.status)};
    const auto gradebook = Grades::fromXml(inner.toUtf8());
    if (!gradebook.isEmpty())
        return {gradebook, {}};
    QXmlStreamReader error(inner);
    error.readNextStartElement();
    const QString why = error.attributes().value("ERROR_MESSAGE").toString().left(300);
    if (why.contains("UPD5304"))
        return {{}, {}, false, true};
    return {{}, why.isEmpty() ? tr("StudentVUE sent something that is not a gradebook.") : why,
            why.contains("invalid user", Qt::CaseInsensitive) || why.contains("password", Qt::CaseInsensitive)};
}

// The website, signed in to as a browser does, for districts that shut the mobile APIs.
// previous: the semester before as well, as finals are often graded after the next period began.
Result viaPortal(const QString &base, const QString &user, const QString &password, bool previous) {
    const QUrl host(base);
    const QByteArray origin = (host.scheme() + "://" + host.authority()).toUtf8();
    const QString page = base + "/PXP2_Login_Student.aspx?regenerateSessionId=True";
    Reply r = post(page, {}, {});
    if (!r.error.isEmpty())
        return {{}, tr("StudentVUE could not be reached: %1").arg(r.error)};
    if (r.status >= 300 && r.status < 400)
        return {{}, tr("Your district signs in somewhere else, such as Google or Microsoft, which Finals cannot use."), true};
    const QByteArray form = Check::loginForm(QString::fromUtf8(r.body), user, password);
    if (r.status != 200 || form.isEmpty())
        return {{}, tr("The StudentVUE sign-in page could not be read (HTTP %1).").arg(r.status)};
    r = post(page, form, {{"Content-Type", "application/x-www-form-urlencoded"}, {"Origin", origin}, {"Referer", page.toUtf8()}});
    if (!r.error.isEmpty())
        return {{}, tr("StudentVUE could not be reached: %1").arg(r.error)};
    if (r.status >= 500)
        return {{}, tr("StudentVUE has a problem (HTTP %1). Try again later.").arg(r.status)};
    if (r.status == 200)
        return {{}, tr("StudentVUE did not accept the user name or password."), true};
    if (r.location.isEmpty() || r.location.path().contains("login", Qt::CaseInsensitive) || (!r.location.isRelative() && r.location.host() != host.host()))
        return {{}, tr("StudentVUE did not finish the sign-in (HTTP %1). Your account may need a step on the website first.").arg(r.status), true};

    const QString gradebook = base + "/PXP2_Gradebook.aspx?AGU=0";
    r = post(gradebook, {}, {});
    QString html = QString::fromUtf8(r.body);
    // Documents to acknowledge stand in front of the gradebook. Skip leaves the answer to the student.
    static const QRegularExpression action("<form\\b[^>]*action=\"([^\"]*Acknowledgements\\.aspx[^\"]*)\"");
    for (int i = 0; i < 10; ++i) {
        const auto m = action.match(html);
        const QByteArray form = Check::skipForm(html);
        if (!m.hasMatch() || form.isEmpty())
            break;
        const QString to = base + '/' + QString(m.captured(1)).replace("&amp;", "&");
        post(to, form, {{"Content-Type", "application/x-www-form-urlencoded"}, {"Origin", origin}, {"Referer", to.toUtf8()}});
        r = post(gradebook, {}, {});
        html = QString::fromUtf8(r.body);
    }
    const auto focus = Check::scriptObject(html, "PXP.GBFocusData"), current = Check::scriptObject(html, "PXP.GBCurrentFocus");
    const QString student = current["FocusArgs"].toMap()["studentGU"].toString();
    QVariantMap period, before;
    const auto periods = focus["Schools"].toList().value(0).toMap()["GradingPeriods"].toList();
    for (const auto &p : periods)
        if (period.isEmpty() || (p.toMap()["defaultFocus"].toBool() && !period["defaultFocus"].toBool()))
            period = p.toMap();
    for (const auto &v : periods) {
        const auto p = v.toMap();
        if (p["GU"] == period["GU"])
            break;
        if (!Check::semesterKey(Check::markPeriod(p["MarkPeriods"].toList())["Name"].toString(), QDate::currentDate()).isEmpty())
            before = p;
    }
    const auto spread = Check::markCounts(html);
    if ((period.isEmpty() || student.isEmpty()) && html.contains("Acknowledgements.aspx"))
        return {{}, tr("StudentVUE wants something acknowledged first. Sign in on the StudentVUE website once and press Acknowledge.")};
    if (period.isEmpty() || student.isEmpty())
        return {{}, tr("Signed in, but the gradebook page could not be read (HTTP %1).").arg(r.status)};
    QString failed;
    // only: class names to load, all when empty
    auto fetch = [&](const QVariantMap &period, const QVariant &mark, const QStringList &only) -> QVariantList {
    auto call = [&](const QString &path, const QVariantMap &body, QList<std::pair<QByteArray, QByteArray>> headers) {
        headers += {{"Content-Type", "application/json; charset=UTF-8"}, {"Accept", "application/json"}, {"X-Requested-With", "XMLHttpRequest"},
                    {"Origin", origin}, {"Referer", (gradebook + "&studentGU=" + student).toUtf8()}};
        const Reply reply = post(base + path, QJsonDocument::fromVariant(body).toJson(QJsonDocument::Compact), headers);
        const auto document = QJsonDocument::fromJson(reply.body);
        if (failed.isEmpty() && (reply.status != 200 || !document.isObject()))
            failed = tr("Signed in, but the grades could not be read (%1, HTTP %2).").arg(path.section('/', -1).section('=', -1)).arg(reply.status);
        return document.toVariant().toMap();
    };
    auto service = [&](const QString &method, const QVariantMap &request) {
        const auto d = call("/service/PXP2Communication.asmx/" + method, {{"request", request}}, {{"AGU", "0"}})["d"].toMap();
        if (failed.isEmpty() && (d.isEmpty() || !d["Error"].isNull()))
            failed = tr("Signed in, but the grades could not be read (%1).").arg(method);
        return d;
    };
    auto transfer = [&](const QByteArray &key, const QString &name, const QString &method, const QVariantMap &parameters) {
        return call("/api/GB/ClientSideData/Transfer?action=" + name + '-' + method,
                    {{"FriendlyName", name}, {"Method", method}, {"Parameters", QString::fromUtf8(QJsonDocument::fromVariant(parameters).toJson(QJsonDocument::Compact))}},
                    {{"CURRENT_WEB_PORTAL", "StudentVUE"}, {"FOCUS_KEY", key}});
    };
    const auto list = service("GradebookFocusClassInfo", {{"gradingPeriodGU", period["GU"]}, {"AGU", "0"}, {"orgYearGU", period["OrgYearGU"]},
                                                         {"schoolID", period["schoolID"]}, {"markPeriodGU", mark}});
    QVariantList classes;
    const auto found = list["Data"].toMap()["Classes"].toList();
    for (const auto &v : found) { // One at a time: loading a class moves the session to it
        const auto info = v.toMap();
        if (!only.isEmpty() && !only.contains(info["Name"].toString()))
            continue;
        const QByteArray key = service("LoadControl", {{"control", info["ClassDetailControl"]}, {"parameters", QVariantMap{
            {"schoolID", period["schoolID"]}, {"classID", info["ID"]}, {"gradePeriodGU", period["GU"]}, {"subjectID", -1}, {"teacherID", -1},
            {"markPeriodGU", mark}, {"assignmentID", -1}, {"standardIdentifier", QVariant::fromValue(nullptr)}, {"viewName", QVariant::fromValue(nullptr)},
            {"studentGU", student}, {"AGU", "0"}, {"OrgYearGU", period["OrgYearGU"]}}}})["FOCUS_KEY"].toString().remove('\r').remove('\n').toUtf8();
        if (!failed.isEmpty())
            return {};
        if (key.isEmpty())
            continue; // A class without a gradebook
        const auto data = transfer(key, "genericdata.classdata", "GetClassData", {});
        if (failed.isEmpty() && !data.contains("classId"))
            continue;
        const auto items = transfer(key, "pxp.course.content.items", "LoadWithOptions", {{"loadOptions", QVariantMap{
            {"sort", QVariantList{QVariantMap{{"selector", "due_date"}, {"desc", false}}}}, {"filter", QVariantList()},
            {"group", QVariantList{QVariantMap{{"Selector", "Week"}, {"desc", false}}}}, {"requireTotalCount", true}, {"userData", QVariantMap()}}},
            {"clientState", QVariantMap()}});
        if (!failed.isEmpty())
            return {};
        classes.append(QVariantMap{{"id", info["ID"]}, {"name", info["Name"]}, {"teacher", info["TeacherName"]}, {"data", data}, {"items", items}});
    }
    if (failed.isEmpty() && classes.isEmpty() && !found.isEmpty() && only.isEmpty())
        failed = tr("Signed in and found %1 classes, but none has grades Finals can read.").arg(found.size());
    return classes;
    };
    auto load = [&](const QVariantMap &period) -> Result {
        const auto chosen = Check::markPeriod(period["MarkPeriods"].toList());
        auto classes = fetch(period, chosen["GU"], {});
        QStringList blank;
        for (const auto &c : classes)
            if (Check::ungraded(c.toMap()["data"].toMap()))
                blank += c.toMap()["name"].toString();
        // A class with no semester grade gets the periods of the semester added up: this one's own and those since the last.
        if (failed.isEmpty() && !blank.isEmpty() && !Check::semesterKey(chosen["Name"].toString(), QDate::currentDate()).isEmpty()) {
            QVariantList parts;
            for (qsizetype i = periods.indexOf(period); i >= 0; --i) {
                const auto p = periods[i].toMap();
                QVariant mark;
                bool semester = false;
                for (const auto &m : p["MarkPeriods"].toList()) {
                    if (!Check::semesterKey(m.toMap()["Name"].toString(), QDate::currentDate()).isEmpty())
                        semester = true;
                    else if (mark.isNull())
                        mark = m.toMap()["GU"];
                }
                if (semester && p["GU"] != period["GU"])
                    break;
                if (!mark.isNull())
                    parts += fetch(p, mark, blank);
                if (!failed.isEmpty())
                    break;
            }
            for (auto &c : classes) {
                QVariantList own;
                for (const auto &part : parts)
                    if (part.toMap()["name"] == c.toMap()["name"])
                        own += part;
                if (!own.isEmpty())
                    c = Check::combined(c.toMap(), own);
            }
        }
        if (!failed.isEmpty())
            return {{}, failed};
        for (auto &c : classes) {
            auto m = c.toMap();
            m["spread"] = spread.value(m["id"].toString() + '|' + chosen["GU"].toString().toUpper());
            c = m;
        }
        return {Grades::fromPortal(chosen.value("Name", period["Name"]).toString(), classes), {}};
    };
    Result result = load(period);
    if (previous && !before.isEmpty() && result.problem.isEmpty())
        result.previous = load(before).gradebook;
    return result;
}

void popup(const QString &title, const QString &body) {
#ifdef Q_OS_WIN // The task there runs without a desktop
    Q_UNUSED(title)
    Q_UNUSED(body)
    return;
#endif
    QProcess::startDetached("notify-send", {"-a", "Finals", "-i", "finals", "--", title, body.toHtmlEscaped()});
}

QString sendMail(const QVariantMap &profileConfig, const QString &subject, const QString &body) {
    const auto config = Check::withSender(profileConfig);
    const QString password = Check::mailPassword();
    if (password.isEmpty())
        return tr("The email password is not in the keyring.");
    QTemporaryFile file; // Readable only by this user
    if (!file.open() || file.write(Check::mail(config, subject, body)) < 0 || !file.flush())
        return tr("The email could not be written.");
    QProcess curl;
    curl.start("curl", {"--config", "-"});
    curl.write(Check::mailConfig(config, password, file.fileName()));
    curl.closeWriteChannel();
    if (!curl.waitForFinished(60000) || curl.exitCode() != 0)
        return tr("The email was not sent: %1").arg(QString::fromUtf8(curl.readAllStandardError()).trimmed().left(300));
    return {};
}

QString sendPhone(const QVariantMap &config, const QString &title, const QString &body) {
    const QVariantMap message{{"topic", config["topic"]}, {"title", title}, {"message", body.left(3500)}, {"tags", QVariantList{"mortar_board"}}};
    const Reply r = post(config.value("ntfy", "https://ntfy.sh").toString(), QJsonDocument::fromVariant(message).toJson(QJsonDocument::Compact), {{"Content-Type", "application/json"}});
    return r.status == 200 ? QString() : tr("The phone alert was not sent: %1").arg(r.error.isEmpty() ? QString("HTTP %1").arg(r.status) : r.error);
}
}

namespace Check {
static QString s_profile = "main";
static QString rootDir() { return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/finals"; }
static bool validId(const QString &id) { // It becomes a folder's name
    static const QRegularExpression plain("^[a-z0-9]{1,16}\\z");
    return plain.match(id).hasMatch();
}
QString profile() { return s_profile; }
void useProfile(const QString &id) { s_profile = validId(id) ? id : "main"; }
QString dataDir() { return s_profile == "main" ? rootDir() : rootDir() + "/profiles/" + s_profile; }

static QVariantMap readFile(const QString &path) {
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).toVariant().toMap() : QVariantMap();
}
static bool writeFile(const QString &path, const QVariantMap &map) {
    const QString dir = QFileInfo(path).path();
    QDir().mkpath(dir);
    QFile::setPermissions(dir, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    QSaveFile f(path);
    return f.open(QIODevice::WriteOnly) && f.write(QJsonDocument::fromVariant(map).toJson()) >= 0 && f.commit();
}
QVariantMap readMap(const QString &name) { return readFile(dataDir() + '/' + name); }
bool writeMap(const QString &name, const QVariantMap &map) { return writeFile(dataDir() + '/' + name, map); }

QList<Profile> profiles() {
    QList<Profile> out;
    for (const auto &v : readFile(rootDir() + "/profiles.json")["all"].toList()) {
        const auto p = v.toMap();
        if (validId(p["id"].toString()))
            out.append({p["id"].toString(), p["name"].toString(), p["sent"].toBool()});
    }
    if (out.isEmpty())
        out.append({"main", tr("My grades")});
    return out;
}
QString current() {
    const QString id = readFile(rootDir() + "/profiles.json")["current"].toString();
    const auto all = profiles();
    for (const auto &p : all)
        if (p.id == id)
            return id;
    return all[0].id;
}
bool saveProfiles(const QList<Profile> &all, const QString &current) {
    QVariantList list;
    for (const auto &p : all)
        list.append(QVariantMap{{"id", p.id}, {"name", p.name}, {"sent", p.sent}});
    return writeFile(rootDir() + "/profiles.json", {{"current", current}, {"all", list}});
}
QString removeProfile(const QString &id) {
    auto all = profiles();
    const auto gone = std::find_if(all.begin(), all.end(), [&](const Profile &p) { return p.id == id; });
    if (gone == all.end() || all.size() < 2)
        return tr("The last profile stays.");
    const QString was = s_profile;
    useProfile(id);
    QString problem;
    QDir().mkpath(dataDir());
    QLockFile lock(dataDir() + "/check.lock");
    if (!lock.tryLock(1000)) {
        problem = tr("It is being checked right now. Try again in a moment.");
    } else if (!storeSecret("password", {}) || !storeSecret("email", {})) {
        problem = tr("Its passwords could not be removed.");
    } else {
        all.erase(gone);
        if (!saveProfiles(all, was == id ? all[0].id : was))
            problem = tr("The settings could not be saved.");
        else
            for (const char *name : {"config.json", "state.json", "semesters.json"})
                QFile::remove(dataDir() + '/' + name);
    }
    lock.unlock();
    if (problem.isEmpty() && id != "main")
        QDir().rmdir(dataDir());
    useProfile(was);
    return problem;
}
// "Name: text", once there are several to tell apart.
static QString named(const QString &text) {
    const auto all = profiles();
    for (const auto &p : all)
        if (all.size() > 1 && p.id == s_profile)
            return p.name + ": " + text;
    return text;
}

QString baseUrl(const QString &typed) {
    QString s = typed.trimmed();
    if (s.startsWith("http://", Qt::CaseInsensitive))
        s = "https" + s.mid(4);
    if (!s.contains("://"))
        s = "https://" + s;
    const QUrl u(s, QUrl::StrictMode);
    if (!u.isValid() || u.scheme() != "https" || !u.host().contains('.') || !u.userInfo().isEmpty())
        return {};
    QString path = u.path();
    if (path.section('/', -1).contains('.')) // A page such as PXP2_Login_Student.aspx
        path = path.section('/', 0, -2);
    while (path.endsWith('/'))
        path.chop(1);
    return "https://" + u.host() + (u.port() > 0 ? ':' + QString::number(u.port()) : QString()) + path;
}

static QString attribute(const QString &tag, const QString &name) {
    const auto m = QRegularExpression("\\s" + name + "\\s*=\\s*(?:\"([^\"]*)\"|'([^']*)')", QRegularExpression::CaseInsensitiveOption).match(tag);
    QString v = m.captured(1) + m.captured(2);
    return v.replace("&quot;", "\"").replace("&#39;", "'").replace("&lt;", "<").replace("&gt;", ">").replace("&amp;", "&");
}
static const QRegularExpression tag("<(?:input|button)\\b[^>]*>", QRegularExpression::CaseInsensitiveOption);
QHash<QString, QVariantList> markCounts(const QString &html) {
    static const QRegularExpression row("<div class=\"gb-class-row\" data-guid='(\\d+)'[^>]*data-mark-gu='([^']+)'"),
        mark("<span class=\"mark\">([^<]*)</span>\\s*<span class=\"mark-count\">\\s*(\\d+)");
    QHash<QString, QVariantList> out;
    for (auto it = row.globalMatch(html); it.hasNext();) {
        const auto m = it.next();
        const auto next = row.match(html, m.capturedEnd());
        const QString part = html.mid(m.capturedEnd(), (next.hasMatch() ? next.capturedStart() : html.size()) - m.capturedEnd());
        QVariantList counts;
        for (auto c = mark.globalMatch(part); c.hasNext();) {
            const auto one = c.next();
            counts.append(QVariantMap{{"letter", one.captured(1).trimmed()}, {"count", one.captured(2).toInt()}});
        }
        if (!counts.isEmpty())
            out[m.captured(1) + '|' + m.captured(2).toUpper()] = counts;
    }
    return out;
}
QByteArray skipForm(const QString &html) {
    QByteArray out;
    bool skip = false;
    for (auto it = tag.globalMatch(html); it.hasNext();) {
        const QString t = it.next().captured(), name = attribute(t, "name"), type = attribute(t, "type").toLower();
        const bool button = type == "submit" && name.endsWith("$btnSkip");
        if (name.isEmpty() || (type != "hidden" && !button))
            continue;
        skip |= button;
        out += (out.isEmpty() ? "" : "&") + QUrl::toPercentEncoding(name) + '=' + QUrl::toPercentEncoding(attribute(t, "value"));
    }
    return skip ? out : QByteArray();
}
QByteArray loginForm(const QString &html, const QString &user, const QString &password) {
    QByteArray out;
    bool named = false, secret = false, submit = false;
    for (auto it = tag.globalMatch(html); it.hasNext();) {
        const QString t = it.next().captured(), name = attribute(t, "name"), type = attribute(t, "type").toLower();
        QString value = attribute(t, "value");
        if (name.isEmpty())
            continue;
        if ((type == "text" || type == "email") && !named) {
            value = user;
            named = true;
        } else if (type == "password" && !secret) {
            value = password;
            secret = true;
        } else if (type == "submit" && !submit) {
            submit = true;
        } else if (type != "hidden") {
            continue;
        }
        out += (out.isEmpty() ? "" : "&") + QUrl::toPercentEncoding(name) + '=' + QUrl::toPercentEncoding(value);
    }
    return named && secret ? out : QByteArray();
}
QString semesterKey(const QString &period, const QDate &date) {
    static const QRegularExpression semester("^(S\\d|Sem|Fall|Spring)", QRegularExpression::CaseInsensitiveOption);
    if (!semester.match(period).hasMatch())
        return {};
    const int year = date.month() >= 7 ? date.year() : date.year() - 1;
    return QString("%1–%2 %3").arg(year).arg((year + 1) % 100, 2, 10, QChar('0')).arg(period);
}
QVariantMap archived(QVariantMap semesters, const QVariantMap &gradebook, const QDate &date) {
    const QString key = semesterKey(gradebook["period"].toString(), date);
    QVariantList courses;
    for (const auto &v : gradebook["courses"].toList()) {
        const auto c = v.toMap();
        if (c.contains("percent"))
            courses.append(QVariantMap{{"id", c["id"]}, {"title", c["title"]}, {"letter", c["letter"]}, {"percent", c["percent"]}});
    }
    if (!key.isEmpty() && !courses.isEmpty())
        semesters[key] = courses;
    return semesters;
}
QVariantMap markPeriod(const QVariantList &marks) {
    for (const auto &m : marks)
        if (!semesterKey(m.toMap()["Name"].toString(), QDate::currentDate()).isEmpty())
            return m.toMap();
    return marks.value(0).toMap();
}
bool ungraded(const QVariantMap &data) {
    const auto g = data["classGrades"].toList().value(0).toMap();
    const QString mark = g["manualMark"].toString().isEmpty() ? g["calculatedMark"].toString() : g["manualMark"].toString();
    return mark.isEmpty() || mark.startsWith("N/A");
}
QVariantMap combined(QVariantMap semester, const QVariantList &parts) {
    auto data = semester["data"].toMap();
    QVariantList groups = semester["items"].toMap()["responseData"].toMap()["data"].toList();
    // Lists of objects joined on an id; with `sum`, these fields are added where the id repeats.
    auto join = [](QVariantList into, const QVariantList &more, const QString &id, const QStringList &sum = {}) {
        for (const auto &v : more) {
            const auto m = v.toMap();
            auto at = std::find_if(into.begin(), into.end(), [&](const QVariant &x) { return x.toMap()[id] == m[id]; });
            if (at == into.end()) {
                into.append(m);
            } else if (!sum.isEmpty()) {
                auto was = at->toMap();
                for (const auto &f : sum)
                    was[f] = was[f].toDouble() + m[f].toDouble();
                *at = was;
            }
        }
        return into;
    };
    QVariantList grades; // Only the periods' own: the semester's are all empty
    for (const auto &v : parts) {
        const auto d = v.toMap()["data"].toMap();
        data["assignments"] = join(data["assignments"].toList(), d["assignments"].toList(), "gradeBookId");
        data["measureTypes"] = join(data["measureTypes"].toList(), d["measureTypes"].toList(), "id");
        data["gradeBookCategories"] = join(data["gradeBookCategories"].toList(), d["gradeBookCategories"].toList(), "id");
        grades = join(grades, d["measureTypeGrades"].toList(), "measureTypeId", {"points", "pointsPossible", "assignmentCount"});
        if (d["isAssignmentWeightingOn"].toBool())
            data["isAssignmentWeightingOn"] = true;
        groups += v.toMap()["items"].toMap()["responseData"].toMap()["data"].toList();
    }
    data["measureTypeGrades"] = grades;
    data["classGrades"] = QVariantList{QVariantMap{{"maxValue", 0}}}; // No letter or percentage: Finals works it out from the points
    semester["data"] = data;
    semester["items"] = QVariantMap{{"responseData", QVariantMap{{"data", groups}}}};
    return semester;
}
QVariantMap scriptObject(const QString &html, const QString &name) {
    const auto at = QRegularExpression(QRegularExpression::escape(name) + "\\s*=\\s*(?=\\{)").match(html);
    if (!at.hasMatch())
        return {};
    const qsizetype start = at.capturedEnd();
    int depth = 0;
    bool text = false;
    for (qsizetype i = start; i < html.size(); ++i) {
        const QChar c = html[i];
        if (text) {
            if (c == '\\')
                ++i;
            else if (c == '"')
                text = false;
        } else if (c == '"') {
            text = true;
        } else if (c == '{') {
            ++depth;
        } else if (c == '}' && --depth == 0) {
            return QJsonDocument::fromJson(html.mid(start, i + 1 - start).toUtf8()).toVariant().toMap();
        }
    }
    return {};
}

#ifdef Q_OS_WIN
// Bound to this computer, in a folder only this account may read: a key of the account's own is out of
// reach for a task that runs while nobody is logged in.
bool storeSecret(const QString &kind, const QString &value) {
    const QString path = dataDir() + "/secret-" + kind;
    if (value.isEmpty())
        return !QFile::exists(path) || QFile::remove(path);
    QByteArray plain = value.toUtf8();
    DATA_BLOB in{DWORD(plain.size()), reinterpret_cast<BYTE *>(plain.data())}, out{};
    if (!CryptProtectData(&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_LOCAL_MACHINE | CRYPTPROTECT_UI_FORBIDDEN, &out))
        return false;
    QDir().mkpath(dataDir());
    QSaveFile f(path);
    const bool ok = f.open(QIODevice::WriteOnly) && f.write(reinterpret_cast<char *>(out.pbData), out.cbData) == out.cbData && f.commit();
    LocalFree(out.pbData);
    return ok;
}
QString secret(const QString &kind) {
    QFile f(dataDir() + "/secret-" + kind);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    QByteArray sealed = f.readAll();
    DATA_BLOB in{DWORD(sealed.size()), reinterpret_cast<BYTE *>(sealed.data())}, out{};
    if (!CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out))
        return {};
    const QString value = QString::fromUtf8(reinterpret_cast<char *>(out.pbData), out.cbData);
    LocalFree(out.pbData);
    return value;
}
#else
static QString keyName(const QString &kind) { return s_profile == "main" ? kind : kind + '-' + s_profile; }
bool storeSecret(const QString &kind, const QString &value) {
    QProcess p;
    if (value.isEmpty()) {
        p.start("secret-tool", {"clear", "app", "finals", "kind", keyName(kind)});
    } else {
        p.start("secret-tool", {"store", "--label", "Finals " + kind, "app", "finals", "kind", keyName(kind)});
        p.write(value.toUtf8());
        p.closeWriteChannel();
    }
    return p.waitForFinished(60000) && p.exitStatus() == QProcess::NormalExit && (value.isEmpty() || p.exitCode() == 0);
}
QString secret(const QString &kind) {
    QProcess p;
    p.start("secret-tool", {"lookup", "app", "finals", "kind", keyName(kind)});
    return p.waitForFinished(60000) && p.exitCode() == 0 ? QString::fromUtf8(p.readAllStandardOutput()) : QString();
}
#endif

QString mailPassword() {
    const QString own = secret("email"), was = s_profile;
    if (!own.isEmpty() || was == "main")
        return own;
    useProfile("main");
    const QString shared = secret("email");
    useProfile(was);
    return shared;
}
QVariantMap withSender(QVariantMap config) {
    if (config["smtpUser"].toString().isEmpty()) {
        const QString was = s_profile;
        useProfile("main");
        const auto main = readMap("config.json");
        useProfile(was);
        config["smtpUser"] = main["smtpUser"];
        config["smtpHost"] = main["smtpHost"];
    }
    if (config["email"].toString().isEmpty())
        config["email"] = config["smtpUser"];
    return config;
}

static QByteArray quoted(QString s) {
    s.remove('\n').remove('\r');
    return '"' + s.replace('\\', "\\\\").replace('"', "\\\"").toUtf8() + '"';
}
QByteArray mailConfig(const QVariantMap &config, const QString &password, const QString &file) {
    const QString user = config["smtpUser"].toString(), host = config.value("smtpHost").toString();
    return "silent\nshow-error\nmax-time = 45\nssl-reqd\nproto = \"=smtps\"\nurl = " + quoted("smtps://" + host + ":465")
         + "\nuser = " + quoted(user + ':' + password) + "\nmail-from = " + quoted(user)
         + "\nmail-rcpt = " + quoted(config["email"].toString()) + "\nupload-file = " + quoted(file) + '\n';
}
QByteArray mail(const QVariantMap &config, const QString &subject, const QString &body) {
    auto address = [&](const char *key) { return config[key].toString().remove('\n').remove('\r').toUtf8(); };
    return "From: Finals <" + address("smtpUser") + ">\r\nTo: <" + address("email") + ">\r\nSubject: =?UTF-8?B?" + subject.toUtf8().toBase64()
         + "?=\r\nDate: " + QDateTime::currentDateTime().toString(Qt::RFC2822Date).toUtf8()
         + "\r\nMIME-Version: 1.0\r\nContent-Type: text/plain; charset=utf-8\r\nContent-Transfer-Encoding: base64\r\n\r\n"
         + [&] { // Lines of mail are at most 998 bytes
               const QByteArray all = body.toUtf8().toBase64();
               QByteArray lines;
               for (qsizetype i = 0; i < all.size(); i += 76)
                   lines += all.mid(i, 76) + "\r\n";
               return lines;
           }();
}
QString test() {
    const auto config = readMap("config.json");
    QStringList problems;
    const QString title = named(tr("Finals can reach you")), body = tr("This is a test. Grade updates will arrive like this.");
    if (config["mail"].toBool())
        problems += sendMail(config, title, body);
    if (config["phone"].toBool())
        problems += sendPhone(config, title, body);
    problems.removeAll(QString());
    return problems.join('\n');
}

QByteArray exportAll() {
    QVariantList all;
    const QString was = s_profile;
    for (const auto &p : profiles()) {
        useProfile(p.id);
        auto config = readMap("config.json");
        config.remove("pc");
        if (!config["user"].toString().isEmpty())
            all.append(QVariantMap{{"id", p.id}, {"name", p.name}, {"config", config}, {"password", secret("password")}, {"email", secret("email")}});
    }
    useProfile(was);
    return QJsonDocument::fromVariant(QVariantMap{{"profiles", all}}).toJson(QJsonDocument::Compact);
}
QString handover() {
    const QString was = s_profile;
    QString problem;
    for (const auto &p : profiles()) {
        useProfile(p.id);
        auto config = readMap("config.json");
        if (config["user"].toString().isEmpty())
            continue;
        config["pc"] = true;
        if (!writeMap("config.json", config))
            problem = tr("The settings could not be saved.");
    }
    useProfile(was);
    return problem;
}
QString importAll(const QByteArray &document) {
    const auto sent = QJsonDocument::fromJson(document).toVariant().toMap()["profiles"].toList();
    QStringList ids;
    for (const auto &v : sent) { // All of it, before any of it is kept
        const auto one = v.toMap(), config = one["config"].toMap();
        const QString id = one["id"].toString();
        if (!validId(id) || ids.contains(id) || config["user"].toString().isEmpty() || one["password"].toString().isEmpty() || baseUrl(config["url"].toString()) != config["url"].toString())
            return tr("That is not a Finals sign-in.");
        ids += id;
    }
    if (ids.isEmpty())
        return tr("That is not a Finals sign-in.");
    const QString was = s_profile, shown = current();
    const bool first = !QFile::exists(rootDir() + "/profiles.json");
    auto all = profiles();
    QStringList dropped; // Sent before, and no longer on the computer that sends
    for (const auto &p : all)
        if (!ids.contains(p.id) && (p.sent || (p.id == "main" && first)))
            dropped += p.id;
    for (const auto &v : sent) {
        const auto one = v.toMap();
        const Profile p{one["id"].toString(), one["name"].toString(), true};
        useProfile(p.id);
        const bool kept = storeSecret("password", one["password"].toString()) && storeSecret("email", one["email"].toString()) && writeMap("config.json", one["config"].toMap());
        useProfile(was);
        if (!kept)
            return tr("The sign-in could not be stored.");
        const auto known = std::find_if(all.begin(), all.end(), [&](const Profile &x) { return x.id == p.id; });
        if (known == all.end())
            all.append(p);
        else
            *known = p;
    }
    if (!saveProfiles(all, shown))
        return tr("The settings could not be saved.");
    for (const auto &id : dropped)
        if (const QString problem = removeProfile(id); !problem.isEmpty())
            return problem;
    return {};
}

QByteArray bar() {
    useProfile(current());
    const auto state = readMap("state.json");
    QStringList lines;
    QStringList names, grades;
    for (const auto &v : state["gradebook"].toMap()["courses"].toList()) {
        const auto c = v.toMap();
        if (!c.contains("percent"))
            continue;
        const double p = c["percent"].toDouble();
        names += c["title"].toString().left(14).trimmed();
        grades += QString::number(p, 'f', 1);
        lines += QString("%1% %2  %3").arg(p).arg(c["letter"].toString(), c["title"].toString());
    }
    const auto news = state["news"].toMap();
    if (!news.isEmpty())
        lines += QStringList{"", news["at"].toString().replace('T', ' ').left(16)} + news["lines"].toStringList().mid(0, 4);
    QFile shell(QDir::homePath() + "/.config/omarchy/shell.json");
    const QString position = shell.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(shell.readAll())["bar"]["position"].toString() : QString();
    const bool side = position == "left" || position == "right"; // Too narrow for both in a line
    const QString problem = state["problem"].toString();
    if (!problem.isEmpty())
        lines.prepend(problem);
    const auto all = profiles();
    for (const auto &p : all)
        if (all.size() > 1 && p.id == s_profile)
            lines.prepend(p.name);
    QString text = "\U000F0474";
    if (!grades.isEmpty()) { // The next class every time the bar asks, which is every 5 seconds
        const auto i = QDateTime::currentSecsSinceEpoch() / 5 % grades.size();
        qsizetype width = 0; // The same for all, so the bar does not shift
        for (const auto &n : names)
            width = std::max(width, n.size());
        text += side ? '\n' + grades[i].section('.', 0, 0) : ' ' + (names[i] + ' ' + grades[i] + '%').leftJustified(width + 7);
    }
    // The bar may read markup.
    return QJsonDocument::fromVariant(QVariantMap{{"text", text},
        {"tooltip", lines.join('\n').replace('<', QChar(0x2039)).replace('&', '+')}, {"class", problem.isEmpty() ? "" : "warning"}}).toJson(QJsonDocument::Compact);
}

bool waits(const QVariantMap &state, const QDateTime &now) {
    auto at = [&](const char *key) { return QDateTime::fromString(state[key].toString(), Qt::ISODate); };
    const auto tried = at("tried"), until = at("slowUntil");
    return until.isValid() && now < until && tried.isValid() && tried <= now && tried.secsTo(now) < 28 * 60; // Less than 30, as timers drift
}

QString pcProblem(QVariantMap &state, const QVariantMap &pc, const QDateTime &now) {
    const bool reached = !pc["checked"].toString().isEmpty();
    if (reached)
        state["pcSeen"] = pc["checked"];
    else if (state["pcSeen"].toString().isEmpty())
        state["pcSeen"] = now.toString(Qt::ISODate);
    state["pcMisses"] = reached ? 0 : state["pcMisses"].toInt() + 1;
    if (reached && pc["rejected"].toBool())
        return tr("Your PC stopped checking: %1").arg(pc["problem"].toString());
    const auto seen = QDateTime::fromString(state["pcSeen"].toString(), Qt::ISODate);
    if (seen.secsTo(now) < 2 * 3600 || (!reached && state["pcMisses"].toInt() < 2))
        return {};
    return reached ? tr("Your PC has not checked since %1.").arg(seen.toString("MMM d, h:mm AP"))
                   : tr("Your PC can't be reached. Last check: %1.").arg(seen.toString("MMM d, h:mm AP"));
}

// Started before the grades are fetched, so a PC that is off costs no extra wait.
static void askPc(QProcess &ssh, const QString &host) {
    static const QRegularExpression plain("^[A-Za-z0-9][A-Za-z0-9._-]*$");
    if (!plain.match(host).hasMatch())
        return;
    ssh.start("ssh", {"-T", "-o", "BatchMode=yes", "-o", "ConnectTimeout=10", "-o", "LogLevel=ERROR", host, "type %LOCALAPPDATA%\\finals\\" + (s_profile == "main" ? QString() : "profiles\\" + s_profile + '\\') + "state.json"});
    ssh.closeWriteChannel();
}
static QVariantMap pcState(QProcess &ssh) {
    ssh.waitForFinished(30000); // It may have finished already
    if (ssh.state() != QProcess::NotRunning || ssh.exitStatus() != QProcess::NormalExit || ssh.exitCode() != 0)
        return {};
    return QJsonDocument::fromJson(ssh.readAllStandardOutput()).toVariant().toMap();
}

QString run(bool force) {
    const auto config = readMap("config.json");
    if (config["user"].toString().isEmpty())
        return force ? tr("Sign in first.") : QString();
    QLockFile lock(dataDir() + "/check.lock");
    if (!lock.tryLock(force ? 60000 : 0))
        return force ? tr("Another check is still running.") : QString();
    auto state = readMap("state.json");
    const QString account = config["url"].toString() + ' ' + config["user"].toString();
    if (state["account"].toString() != account) // Someone else's grades are not news
        state = {{"account", account}};
    if (state["rejected"].toBool() && !force)
        return {};
    const auto now = QDateTime::currentDateTime();
    if (!force && waits(state, now))
        return {};
    state["tried"] = now.toString(Qt::ISODate);
    QProcess ssh;
    if (config["pc"].toBool())
        askPc(ssh, config.value("pcHost", "homepc").toString());

    const QString password = secret("password");
    Result r;
    if (password.isEmpty()) {
        r.problem = tr("The StudentVUE password could not be read. Unlock the keyring, or sign in again.");
    } else {
        const QString url = config["url"].toString(), user = config["user"].toString();
        // Once the mobile APIs turned us away, they are not sent the password again.
        r.appBlocked = state["portal"].toBool();
        if (!r.appBlocked)
            r = viaJson(url, user, password);
        if (r.gradebook.isEmpty() && r.problem.isEmpty() && !r.appBlocked)
            r = viaSoap(url, user, password);
        if (r.appBlocked) {
            state["portal"] = true;
            r = viaPortal(url, user, password, state["looked"].toString() != now.date().toString(Qt::ISODate)); // Once a day
        }
    }
    struct Way { QString pending, problem; QString (*send)(const QVariantMap &, const QString &, const QString &); };
    QList<Way> ways;
    if (!config["pc"].toBool()) { // Else another computer sends them
        if (config["mail"].toBool())
            ways.append({"pending", "mailProblem", sendMail});
        if (config["phone"].toBool())
            ways.append({"pendingPhone", "phoneProblem", sendPhone});
    }
    if (!r.problem.isEmpty()) {
        state["problem"] = r.problem;
        state["rejected"] = r.rejected;
        state["slowUntil"] = now.addDays(1).toString(Qt::ISODate);
        if (r.rejected && !force) {
            const QString title = named(tr("Finals stopped checking")), body = tr("%1\nOpen Finals and press Refresh to start again.").arg(r.problem);
            popup(title, body);
            for (const auto &way : ways)
                state[way.problem] = way.send(config, title, body);
        }
    } else {
        state["problem"] = QString();
        state["rejected"] = false;
        state["checked"] = QDateTime::currentDateTime().toString(Qt::ISODate);
        // A gradebook that is empty for a moment must not make everything news again.
        if (!r.gradebook["courses"].toList().isEmpty() || state["gradebook"].toMap().isEmpty()) {
            const auto news = Grades::changes(state["gradebook"].toMap(), r.gradebook);
            state["gradebook"] = r.gradebook;
            if (!news.isEmpty()) {
                if (config.value("notify", true).toBool())
                    popup(named(news.size() == 1 ? tr("Grade updated") : tr("%1 grade updates").arg(news.size())), news.mid(0, 6).join('\n'));
                state["news"] = QVariantMap{{"at", state["checked"]}, {"lines", news}};
                for (const auto &way : ways)
                    state[way.pending] = state[way.pending].toStringList() + news;
            }
        }
    }
    if (r.problem.isEmpty()) {
        auto semesters = readMap("semesters.json");
        if (semesters["account"].toString() != account)
            semesters = {{"account", account}};
        auto all = semesters["all"].toMap();
        if (!r.previous.isEmpty())
            all = archived(all, r.previous, now.date());
        semesters["all"] = archived(all, r.gradebook, now.date());
        if (writeMap("semesters.json", semesters))
            state["looked"] = now.date().toString(Qt::ISODate);
        if (config["pc"].toBool()) { // Only while this computer is online itself
            const QString was = state["pcProblem"].toString(), is = pcProblem(state, pcState(ssh), now);
            state["pcProblem"] = is;
            if (!is.isEmpty() && was.isEmpty())
                popup(named(tr("Finals on your PC")), is);
        } else {
            state.remove("pcProblem");
        }
    }
    // Stored before sending, so a crash here can repeat no news; what is unsent waits.
    if (!writeMap("state.json", state))
        return tr("The grades could not be saved in %1.").arg(dataDir());
    for (const auto &way : ways) {
        const auto pending = state[way.pending].toStringList();
        if (pending.isEmpty())
            continue;
        const QString failed = way.send(config, named(pending.size() == 1 ? pending[0] : tr("%1 grade updates").arg(pending.size())), pending.join('\n'));
        if (failed.isEmpty())
            state[way.pending] = QStringList();
        else if (state[way.problem].toString() != failed)
            popup(named(tr("Finals could not reach you")), failed);
        state[way.problem] = failed;
        writeMap("state.json", state);
    }
    return r.problem;
}
}
