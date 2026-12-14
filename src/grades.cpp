#include "grades.h"

#include <QCoreApplication>
#include <QDate>
#include <QRegularExpression>
#include <QXmlStreamReader>
#include <algorithm>
#include <cmath>

namespace {
QString tr(const char *text) { return QCoreApplication::translate("Grades", text); }

// Both APIs use the same names in different cases.
QVariant lower(const QVariant &v) {
    if (v.typeId() == QMetaType::QVariantMap) {
        QVariantMap out;
        const auto map = v.toMap();
        for (auto it = map.begin(); it != map.end(); ++it)
            out[it.key().toLower()] = lower(it.value());
        return out;
    }
    if (v.typeId() == QMetaType::QVariantList) {
        QVariantList out;
        for (const auto &item : v.toList())
            out.append(lower(item));
        return out;
    }
    return v;
}
QVariantList list(const QVariant &v) {
    if (v.typeId() == QMetaType::QVariantList)
        return v.toList();
    return v.typeId() == QMetaType::QVariantMap && !v.toMap().isEmpty() ? QVariantList{v} : QVariantList{};
}
std::optional<double> number(const QVariant &v) {
    QString s = v.toString().trimmed().remove(',');
    if (s.endsWith('%'))
        s.chop(1);
    bool ok = false;
    const double n = s.toDouble(&ok);
    return ok && std::isfinite(n) ? std::optional(n) : std::nullopt;
}

QVariantMap assignment(const QVariantMap &a) {
    QVariantMap out{{"name", a["measure"]}, {"category", a["type"]}, {"date", a["duedate"].toString().section('T', 0, 0)}};
    const QString id = a["gradebookid"].toString();
    out["id"] = id.isEmpty() ? a["measure"].toString() + '|' + a["type"].toString() + '|' + a["date"].toString() : id;
    out["counts"] = !a["notes"].toString().contains("not for grading", Qt::CaseInsensitive);
    // "8 / 10" once graded, "10 Points Possible" before.
    static const QRegularExpression graded("^\\s*(-?[\\d.,]+)\\s*/\\s*([\\d.,]+)\\s*$"), open("^\\s*([\\d.,]+)\\s+points? possible", QRegularExpression::CaseInsensitiveOption);
    const QString text = a["points"].toString();
    std::optional<double> points, possible;
    if (const auto m = graded.match(text); m.hasMatch()) {
        points = number(m.captured(1));
        possible = number(m.captured(2));
    } else if (const auto m = open.match(text); m.hasMatch()) {
        possible = number(m.captured(1));
    } else {
        points = number(a["point"]);
        possible = number(a["pointpossible"]);
    }
    if (points)
        out["points"] = *points;
    if (possible)
        out["possible"] = *possible;
    QString score = a["displayscore"].toString();
    if (score.isEmpty())
        score = a["score"].toString();
    out["text"] = points && possible ? QString("%1 / %2").arg(*points).arg(*possible) : score.isEmpty() ? text : score;
    return out;
}

QVariantMap normalize(const QVariantMap &raw) {
    const auto g = lower(raw).toMap();
    QVariantMap out{{"period", g["reportingperiod"].toMap()["gradeperiod"]}};
    QVariantList periods, courses;
    for (const auto &p : list(g["reportingperiods"].typeId() == QMetaType::QVariantMap ? g["reportingperiods"].toMap()["reportperiod"] : g["reportingperiods"]))
        periods.append(QVariantMap{{"index", p.toMap()["index"]}, {"name", p.toMap()["gradeperiod"]}});
    auto inner = [](const QVariant &v, const char *name) { // XML wraps its lists in an element
        return list(v.typeId() == QMetaType::QVariantMap && v.toMap().contains(name) ? v.toMap()[name] : v);
    };
    for (const auto &c : inner(g["courses"], "course")) {
        const auto course = c.toMap();
        const auto marks = inner(course["marks"], "mark");
        for (const auto &m : marks) {
            const auto mark = m.toMap();
            QString title = course["title"].toString();
            if (title.isEmpty())
                title = course["coursename"].toString();
            const QString id = course["period"].toString() + '|' + title + '|' + mark["markname"].toString();
            if (marks.size() > 1)
                title += " · " + mark["markname"].toString();
            QVariantMap entry{{"id", id}, {"title", title}, {"teacher", course["staff"]}, {"letter", mark["calculatedscorestring"]}};
            if (!mark["spread"].toList().isEmpty())
                entry["spread"] = mark["spread"];
            QVariantList categories, assignments;
            const auto summary = mark["gradecalculationsummary"];
            for (const char *name : {"assignmentgradecalc", "assignmentgradecalcs", "gradecalcs"}) {
                if (categories.isEmpty())
                    for (const auto &k : summary.typeId() == QMetaType::QVariantMap ? list(summary.toMap()[name]) : list(summary)) {
                        const auto row = k.toMap();
                        const QString type = row["type"].toString();
                        if (type.compare("total", Qt::CaseInsensitive) != 0)
                            categories.append(QVariantMap{{"name", type}, {"weight", number(row["weight"]).value_or(0)},
                                {"points", number(row["points"]).value_or(0)}, {"possible", number(row["pointspossible"]).value_or(0)}});
                    }
            }
            for (const auto &a : inner(mark["assignments"], "assignment"))
                assignments.append(assignment(a.toMap()));
            entry["categories"] = categories;
            entry["assignments"] = assignments;
            // An empty class shows as 0 with the letter N/A.
            const auto percent = number(mark["calculatedscoreraw"]);
            if (percent && !(*percent == 0 && (entry["letter"].toString().isEmpty() || entry["letter"].toString().startsWith("N/A"))))
                entry["percent"] = *percent;
            courses.append(entry);
        }
    }
    out["periods"] = periods;
    out["courses"] = courses;
    return out;
}

// An element as a map of its attributes and child elements; repeated children become a list.
QVariantMap element(QXmlStreamReader &xml, int depth = 0) {
    QVariantMap out;
    for (const auto &a : xml.attributes())
        out[a.name().toString()] = a.value().toString();
    while (xml.readNextStartElement()) {
        const QString name = xml.name().toString();
        if (depth > 20) {
            xml.skipCurrentElement();
            continue;
        }
        const QVariant child = element(xml, depth + 1);
        if (!out.contains(name))
            out[name] = child;
        else if (out[name].typeId() == QMetaType::QVariantList)
            out[name] = out[name].toList() << child;
        else
            out[name] = QVariantList{out[name], child};
    }
    return out;
}

struct Total { double weight = 0, points = 0, possible = 0; };

// Category totals: the school's own where it gives them, since it knows about drops and curves.
QMap<QString, Total> totals(const QVariantMap &course) {
    QMap<QString, Total> t;
    for (const auto &c : course["categories"].toList()) {
        const auto k = c.toMap();
        t[k["name"].toString()] = {k["weight"].toDouble(), k["points"].toDouble(), k["possible"].toDouble()};
    }
    if (t.isEmpty())
        for (const auto &v : course["assignments"].toList()) {
            const auto a = v.toMap();
            if (!a["counts"].toBool() || !a.contains("points") || !a.contains("possible"))
                continue;
            t[""].points += a["points"].toDouble();
            t[""].possible += a["possible"].toDouble();
        }
    return t;
}
bool weighted(const QMap<QString, Total> &t) {
    for (const auto &k : t)
        if (k.weight > 0)
            return true;
    return false;
}
std::optional<double> grade(const QMap<QString, Total> &t) {
    const bool byWeight = weighted(t);
    double sum = 0, weight = 0;
    for (const auto &k : t) {
        if (byWeight && (k.weight <= 0 || k.possible <= 0))
            continue; // Schools leave empty categories out and spread their weight
        sum += byWeight ? k.weight * k.points / k.possible : k.points;
        weight += byWeight ? k.weight : k.possible;
    }
    return weight > 0 ? std::optional(sum / weight * 100) : std::nullopt;
}
// The grade is a straight line in the score, from none of the points to all of them.
std::optional<double> onLine(std::optional<double> none, std::optional<double> all, double target) {
    if (!none || !all || *all - *none < 1e-9)
        return {};
    return (target - *none) / (*all - *none) * 100;
}
// Where a category's scores go.
Total &at(QMap<QString, Total> &t, const QString &category) {
    return t[t.contains(category) ? category : !weighted(t) && !t.isEmpty() ? t.firstKey() : category];
}
}

namespace Grades {
QVariantMap fromJson(const QVariantMap &g) { return normalize(g); }

// Field names as in github.com/mooncake39/Waypoint (MIT), which maps the same replies.
QVariantMap fromPortal(const QString &period, const QVariantList &classes) {
    QVariantList courses;
    for (const auto &v : classes) {
        const auto c = v.toMap(), data = c["data"].toMap();
        const auto graded = data["classGrades"].toList().value(0).toMap();
        QHash<QString, QString> types, kinds;
        for (const auto &m : data["measureTypes"].toList())
            types[m.toMap()["id"].toString()] = m.toMap()["name"].toString().trimmed();
        for (const auto &k : data["gradeBookCategories"].toList())
            kinds[k.toMap()["id"].toString()] = k.toMap()["name"].toString().toLower();

        QVariantList rows, assignments;
        QSet<QString> done, used;
        QHash<QString, QVariantMap> byId;
        for (const auto &a : data["assignments"].toList()) {
            byId[a.toMap()["gradeBookId"].toString()] = a.toMap();
            used.insert(a.toMap()["measureTypeId"].toString());
        }
        auto row = [&](const QString &id, const QVariant &weight, const QVariant &points, const QVariant &possible) {
            if (!done.contains(id))
                rows.append(QVariantMap{{"type", types.value(id, id)}, {"weight", weight}, {"points", points}, {"pointspossible", possible}});
            done.insert(id);
        };
        if (data["isAssignmentWeightingOn"].toBool()) {
            for (const auto &m : data["measureTypeGrades"].toList())
                row(m.toMap()["measureTypeId"].toString(), m.toMap()["measureTypeWeight"], m.toMap()["points"], m.toMap()["pointsPossible"]);
            for (const auto &m : data["measureTypes"].toList()) // Empty ones, such as a final to come
                if (m.toMap()["weight"].toDouble() > 0 || used.contains(m.toMap()["id"].toString()))
                    row(m.toMap()["id"].toString(), m.toMap()["weight"], 0, 0);
        }
        QSet<QString> listed;
        auto add = [&](const QString &id, const QVariantMap &item) {
            const auto a = byId.value(id);
            if (listed.contains(id) || a["hideInPortal"].toBool())
                return;
            listed.insert(id);
            const QString kind = kinds.value(a["gradeBookCategoryId"].toString()), typeId = a["measureTypeId"].toString();
            const bool counts = a.value("isForGrading", true).toBool() && !a["excused"].toBool() && kind != "not for grading";
            std::optional<double> possible = number(item["pointsPossible"]), points;
            if (!possible)
                possible = number(a["pointsPossible"]);
            if (!item.isEmpty()) {
                points = number(item["points"]);
            } else if (const auto raw = number(a["score"])) { // Scored out of one number, worth another
                const double most = a["maxValue"].toDouble();
                points = most > 0 ? *raw / most * a["pointsPossible"].toDouble() : *raw;
            }
            if (kind == "extra credit")
                possible = 0; // It adds points without adding to what is possible
            const QString outOf = QString::number(possible.value_or(0), 'g', 12);
            QString name = item["title"].toString().trimmed();
            if (name.isEmpty())
                name = a["category"].toString();
            QString type = types.value(typeId);
            if (type.isEmpty())
                type = item["assignmentType"].toString().isEmpty() ? a["category"].toString() : item["assignmentType"].toString();
            assignments.append(QVariantMap{{"gradebookid", id}, {"measure", name}, {"type", type},
                {"duedate", item["due_date"].toString().isEmpty() ? a["dueDate"] : item["due_date"]},
                {"points", points ? QString::number(*points, 'g', 12) + " / " + outOf : outOf + " Points Possible"},
                {"notes", counts ? "" : "(Not For Grading)"}});
        };
        for (const auto &group : c["items"].toMap()["responseData"].toMap()["data"].toList())
            for (const auto &i : group.toMap()["items"].toList())
                if (i.toMap()["itemType"] == "GradeBookItem")
                    add(i.toMap()["itemID"].toString(), i.toMap());
        for (const auto &a : data["assignments"].toList())
            add(a.toMap()["gradeBookId"].toString(), {});

        const QString manual = graded["manualMark"].toString();
        courses.append(QVariantMap{{"period", c["id"]}, {"title", c["name"].toString().trimmed()}, {"staff", c["teacher"]},
            {"marks", QVariantList{QVariantMap{{"markname", data["GradingPeriodName"]},
                {"calculatedscorestring", manual.isEmpty() ? graded["calculatedMark"].toString() : manual},
                // On another scale, such as 0 to 4, it is not a percentage.
                {"calculatedscoreraw", graded["maxValue"].toDouble() == 100 ? graded["totalWeightedPercentage"] : QVariant()},
                {"gradecalculationsummary", QVariantMap{{"assignmentgradecalc", rows}}}, {"assignments", assignments}, {"spread", c["spread"]}}}}});
    }
    auto out = normalize({{"reportingperiod", QVariantMap{{"gradeperiod", period}}}, {"courses", courses}});
    auto list = out["courses"].toList();
    for (auto &v : list) {
        auto course = v.toMap();
        if (const auto p = course.contains("percent") ? std::nullopt : grade(totals(course)))
            course["percent"] = *p;
        v = course;
    }
    out["courses"] = list;
    return out;
}

QVariantMap standing(const QVariantList &spread, const QString &letter, std::optional<double> percent, const QVariantList &scale) {
    QStringList order; // Best first
    for (const auto &s : scale)
        order += s.toMap()["letter"].toString().left(1);
    order += "F";
    QList<double> counts(order.size());
    double total = 0;
    for (const auto &v : spread) {
        const auto i = order.indexOf(v.toMap()["letter"].toString().left(1)); // A- counts as an A, N/A not at all
        if (i >= 0) {
            counts[i] += v.toMap()["count"].toDouble();
            total += v.toMap()["count"].toDouble();
        }
    }
    const auto mine = order.indexOf(letter.left(1));
    if (mine < 0 || total <= 0 || counts[mine] <= 0)
        return {};
    double below = 0;
    for (auto i = mine + 1; i < order.size(); ++i)
        below += counts[i];
    // Where the percentage sits between this letter's cutoff and the next one up; the middle without one.
    const double low = mine < scale.size() ? scale[mine].toMap()["from"].toDouble() : 0,
                 high = mine > 0 ? scale[mine - 1].toMap()["from"].toDouble() : 100;
    const double within = percent && high > low ? std::clamp((*percent - low) / (high - low), 0., 1.) : .5;
    QVariantList shares;
    for (qsizetype i = 0; i < order.size(); ++i)
        if (counts[i] > 0)
            shares.append(QVariantMap{{"letter", order[i]}, {"share", 100 * counts[i] / total}, {"mine", i == mine}});
    const double percentile = 100 * (below + within * counts[mine]) / total;
    return {{"percentile", percentile}, {"top", std::max(1., std::round(100 - percentile))}, {"shares", shares}};
}

QVariantMap fromXml(const QByteArray &bytes) {
    QXmlStreamReader xml(bytes);
    if (!xml.readNextStartElement() || xml.name() != QLatin1String("Gradebook"))
        return {};
    const auto map = element(xml);
    return xml.hasError() ? QVariantMap() : normalize(map);
}

std::optional<double> neededByWeight(double current, double target, double finalWeight, double earlier, double earlierWeight) {
    const double rest = 100 - finalWeight - earlierWeight;
    if (finalWeight <= 0 || earlierWeight < 0 || rest < 0)
        return {};
    return (target * 100 - current * rest - earlier * earlierWeight) / finalWeight;
}

std::optional<double> neededByPoints(const QVariantMap &course, const QString &category, double worth, double target) {
    auto t = totals(course);
    if (worth <= 0)
        return {};
    const QString key = t.contains(category) ? category : t.isEmpty() || !weighted(t) ? t.isEmpty() ? QString() : t.firstKey() : QString();
    if (!t.isEmpty() && !t.contains(key))
        return {};
    t[key].possible += worth;
    const auto none = grade(t);
    t[key].points += worth;
    return onLine(none, grade(t), target);
}

bool open(const QVariantMap &a) { return a["counts"].toBool() && a["possible"].toDouble() > 0 && a["points"].toDouble() == 0; }

QStringList finals(const QVariantMap &course) {
    static const QRegularExpression is("\\bfinals?\\b", QRegularExpression::CaseInsensitiveOption),
        not_("\\b(draft|review|study|guide|practice|prep|project|essay)\\b", QRegularExpression::CaseInsensitiveOption);
    QStringList ids;
    for (const auto &v : course["assignments"].toList()) {
        const auto a = v.toMap();
        const QString name = a["name"].toString();
        if (open(a) && !not_.match(name).hasMatch() && (is.match(name).hasMatch() || is.match(a["category"].toString()).hasMatch()))
            ids.append(a["id"].toString());
    }
    return ids;
}

std::optional<double> neededOn(const QVariantMap &course, const QStringList &ids, double target) {
    auto none = totals(course), all = none;
    for (const auto &v : course["assignments"].toList()) {
        const auto a = v.toMap();
        if (!ids.contains(a["id"].toString()) || !open(a))
            continue;
        const QString category = a["category"].toString();
        const double possible = a["possible"].toDouble(), more = a.contains("points") ? 0 : possible; // A 0 is in the totals already
        at(none, category).possible += more;
        auto &k = at(all, category);
        k.possible += more;
        k.points += possible;
    }
    return onLine(grade(none), grade(all), target);
}

std::optional<double> projected(const QVariantMap &course, const QVariantList &replaced, const QVariantList &added) {
    auto t = totals(course);
    // The change is applied to the totals, so whatever the school did to them stays.
    for (const auto &r : replaced)
        for (const auto &v : course["assignments"].toList()) {
            const auto a = v.toMap();
            if (a["id"] != r.toMap()["id"] || !a["counts"].toBool() || !a.contains("possible"))
                continue;
            auto &k = at(t, a["category"].toString());
            k.points += r.toMap()["points"].toDouble() - a["points"].toDouble();
            if (!a.contains("points"))
                k.possible += a["possible"].toDouble();
        }
    for (const auto &v : added) {
        auto &k = at(t, v.toMap()["category"].toString());
        k.points += v.toMap()["points"].toDouble();
        k.possible += v.toMap()["possible"].toDouble();
    }
    if (replaced.isEmpty() && added.isEmpty() && course.contains("percent"))
        return course["percent"].toDouble();
    return grade(t);
}

std::optional<double> whatIf(const QVariantMap &course, const QVariantList &replaced, const QVariantList &added) {
    auto bare = course;
    bare.remove("percent");
    const auto ours = projected(bare, {}, {}), then = projected(bare, replaced, added);
    return then && ours && course.contains("percent") ? std::optional(*then - *ours + course["percent"].toDouble()) : then;
}

QVariantMap likely(const QVariantMap &course, const QString &category) {
    static const QRegularExpression test("\\b(test|exam|quiz|quizz?es|midterm|final)s?\\b", QRegularExpression::CaseInsensitiveOption);
    QList<double> same, all;
    for (const auto &v : course["assignments"].toList()) {
        const auto a = v.toMap();
        if (!a["counts"].toBool() || a["possible"].toDouble() <= 0 || !a.contains("points") || open(a)
            || !test.match(a["name"].toString() + ' ' + a["category"].toString()).hasMatch())
            continue;
        all.append(a["points"].toDouble() / a["possible"].toDouble() * 100);
        if (!category.isEmpty() && a["category"] == category)
            same.append(all.last());
    }
    auto &s = same.size() >= 3 ? same : all;
    if (s.size() < 3)
        return {};
    std::sort(s.begin(), s.end());
    auto at = [&](double q) {
        const double i = q * (s.size() - 1);
        const auto low = qsizetype(i);
        return low + 1 < s.size() ? s[low] + (i - low) * (s[low + 1] - s[low]) : s[low];
    };
    return {{"low", at(.25)}, {"high", at(.75)}, {"count", s.size()}};
}

double finalWeight(const QVariantMap &course) {
    static const QRegularExpression name("\\bfinals?\\b", QRegularExpression::CaseInsensitiveOption);
    double sum = 0, found = 0;
    for (const auto &c : course["categories"].toList()) {
        const auto k = c.toMap();
        sum += k["weight"].toDouble();
        if (name.match(k["name"].toString()).hasMatch() && k["possible"].toDouble() <= 0)
            found += k["weight"].toDouble();
    }
    return sum > 0 ? found / sum * 100 : 0;
}

QVariantList history(const QVariantMap &course) {
    QMultiMap<QDate, QVariantMap> work;
    for (const auto &v : course["assignments"].toList()) {
        const auto a = v.toMap();
        const QString text = a["date"].toString();
        QDate date = QDate::fromString(text.left(10), Qt::ISODate);
        if (!date.isValid())
            date = QDate::fromString(text.section(' ', 0, 0), "M/d/yyyy");
        if (date.isValid() && a["counts"].toBool() && a.contains("points") && a.contains("possible"))
            work.insert(date, a);
    }
    auto t = totals(course);
    const bool byWeight = weighted(t);
    for (auto &k : t)
        k.points = k.possible = 0;
    QVariantList out;
    for (const auto &date : work.uniqueKeys()) {
        for (const auto &a : work.values(date)) {
            auto &k = t[byWeight ? a["category"].toString() : QString()];
            k.points += a["points"].toDouble();
            k.possible += a["possible"].toDouble();
        }
        if (const auto p = grade(t))
            out.append(QVariantMap{{"date", date.toString(Qt::ISODate)}, {"percent", *p}});
    }
    return out;
}

std::optional<double> gpa(const QVariantList &marks, bool weighted, bool plusMinus) {
    double sum = 0;
    int count = 0;
    for (const auto &v : marks) {
        const QString letter = v.toMap()["letter"].toString().toUpper();
        const int level = v.toMap()["level"].toInt(), at = letter.isEmpty() ? -1 : QString("FDCBA").indexOf(letter[0]);
        if (level == 2 || at < 0)
            continue;
        double points = at;
        if (plusMinus && at > 0 && letter.size() > 1)
            points += letter[1] == '-' ? -.3 : letter[1] == '+' && at < 4 ? .3 : 0;
        sum += points + (weighted && level == 1 && at >= 2 ? 1 : 0);
        ++count;
    }
    return count ? std::optional(sum / count) : std::nullopt;
}

QVariantMap study(const QVariantList &needs) {
    QVariantMap out{{"letter", ""}, {"need", 0.}, {"swing", 0.}};
    for (const auto &v : needs) {
        const auto n = v.toMap();
        if (!n["need"].isNull() && n["need"].toDouble() <= 100 && out["letter"].toString().isEmpty()) {
            out["letter"] = n["letter"];
            out["need"] = n["need"].toDouble();
        }
    }
    if (needs.size() > 1) {
        const auto a = needs.first().toMap(), b = needs.last().toMap();
        const double run = a["need"].toDouble() - b["need"].toDouble();
        if (!a["need"].isNull() && !b["need"].isNull() && run > 0)
            out["swing"] = (a["from"].toDouble() - b["from"].toDouble()) / run * 10;
    }
    return out;
}

QStringList changes(const QVariantMap &before, const QVariantMap &now) {
    QStringList out;
    if (before.isEmpty())
        return out; // The first look is not news
    QHash<QString, QVariantMap> old;
    for (const auto &c : before["courses"].toList())
        old[c.toMap()["id"].toString()] = c.toMap();
    const bool samePeriod = before["period"] == now["period"];
    for (const auto &c : now["courses"].toList()) {
        const auto course = c.toMap();
        const auto was = old.value(course["id"].toString());
        if (was.isEmpty())
            continue; // A new period or class
        const QString title = course["title"].toString();
        QHash<QString, QVariantMap> scores;
        for (const auto &a : was["assignments"].toList())
            scores[a.toMap()["id"].toString()] = a.toMap();
        for (const auto &v : course["assignments"].toList()) {
            const auto a = v.toMap();
            const auto previous = scores.value(a["id"].toString());
            if (!a.contains("points") || (previous.contains("points") && previous["points"] == a["points"] && previous["possible"] == a["possible"]))
                continue;
            out.append(previous.contains("points") ? tr("%1: %2 is now %3 (was %4)").arg(title, a["name"].toString(), a["text"].toString(), previous["text"].toString())
                                                   : tr("%1: %2 graded %3").arg(title, a["name"].toString(), a["text"].toString()));
        }
        if (samePeriod && (course["percent"] != was["percent"] || course["letter"] != was["letter"])) {
            auto show = [](const QVariantMap &m) { return m.contains("percent") ? QString("%1% %2").arg(m["percent"].toDouble()).arg(m["letter"].toString()).trimmed() : tr("no grade"); };
            out.append(tr("%1: grade is now %2 (was %3)").arg(title, show(course), show(was)));
        }
    }
    return out;
}
}
