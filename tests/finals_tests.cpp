#include "check.h"
#include "fixtures.h"
#include "grades.h"
#include <QJsonDocument>
#include <QDir>
#include <QProcess>
#include <QStandardPaths>
#include <QTest>

class FinalsTests : public QObject {
    Q_OBJECT
    QVariantMap book() { return Grades::fromJson(QJsonDocument::fromJson(Json).toVariant().toMap()); }
    QVariantMap bio() { return book()["courses"].toList()[0].toMap(); }
private slots:
    void initTestCase() { QStandardPaths::setTestModeEnabled(true); QDir(Check::dataDir()).removeRecursively(); } // Never the real grades
    void cleanupTestCase() { QDir(Check::dataDir()).removeRecursively(); }
    void profiles() {
        QCOMPARE(Check::profiles().size(), 1);
        QCOMPARE(Check::current(), "main");
        const QString first = Check::dataDir();
        QVERIFY(Check::writeMap("config.json", {{"user", "one"}}));
        auto all = Check::profiles();
        all.append(Check::Profile{"testtwo", "Two"});
        QVERIFY(Check::saveProfiles(all, "testtwo"));
        QCOMPARE(Check::current(), "testtwo");
        Check::useProfile("testtwo");
        QVERIFY(Check::dataDir() != first);
        QVERIFY(Check::readMap("config.json").isEmpty());
        QVERIFY(Check::writeMap("config.json", {{"user", "two"}}));
        Check::useProfile("main");
        QCOMPARE(Check::readMap("config.json")["user"].toString(), "one");
        for (const char *bad : {"../x", "", "a/b", "A", "x\n"}) { // Only ever a plain folder name
            Check::useProfile(bad);
            QCOMPARE(Check::dataDir(), first);
        }
        QCOMPARE(Check::removeProfile("testtwo"), "");
        QCOMPARE(Check::current(), "main");
        QVERIFY(!QDir(first + "/profiles/testtwo").exists());
        QCOMPARE(Check::readMap("config.json")["user"].toString(), "one");
        QVERIFY(!Check::removeProfile("main").isEmpty()); // The last one
    }
    void bothApisAgree() {
        QCOMPARE(QJsonDocument::fromVariant(Grades::fromXml(Xml)), QJsonDocument::fromVariant(book()));
        QVERIFY(Grades::fromXml("<RT_ERROR ERROR_MESSAGE=\"no\"/>").isEmpty());
        QVERIFY(Grades::fromXml("<Gradebook><Courses>").isEmpty());
        QCOMPARE(bio()["percent"].toDouble(), 91.4);
        QCOMPARE(bio()["categories"].toList().size(), 3);
        QVERIFY(!book()["courses"].toList()[1].toMap().contains("percent"));
        const auto a = bio()["assignments"].toList();
        QVERIFY(!a[0].toMap().contains("points"));
        QCOMPARE(a[0].toMap()["possible"].toDouble(), 50.);
        QVERIFY(!a[2].toMap()["counts"].toBool());
        QVERIFY(Grades::fromJson({})["courses"].toList().isEmpty());
    }
    void needed() {
        QCOMPARE(*Grades::neededByWeight(85, 90, 20), 110.);
        QCOMPARE(*Grades::neededByWeight(90, 80, 20), 40.);
        QCOMPARE(*Grades::neededByWeight(90, 85, 20, 80, 40), 85.); // 80*.4 + 90*.4 + 85*.2
        QVERIFY(!Grades::neededByWeight(90, 80, 0));
        QVERIFY(!Grades::neededByWeight(90, 80, 60, 80, 60));
        QCOMPARE(Grades::finalWeight(bio()), 20.);
        // Labs 90%, tests (80 + x) / 200; both 40: 82.5 needs tests at 75, x = 70.
        QCOMPARE(*Grades::neededByPoints(bio(), "Tests", 100, 82.5), 70.);
        QVERIFY(!Grades::neededByPoints(bio(), "Nothing", 100, 80));
        QVariantMap flat{{"assignments", QVariantList{QVariantMap{{"id", "x"}, {"counts", true}, {"points", 80.}, {"possible", 100.}}}}};
        QCOMPARE(*Grades::neededByPoints(flat, "", 100, 85), 90.);
        QCOMPARE(*Grades::neededByPoints({}, "", 50, 90), 90.);
    }
    void finalInGradebook() {
        auto item = [](const char *id, const char *name, QVariant points) {
            QVariantMap a{{"id", id}, {"name", name}, {"category", "Exam"}, {"counts", true}, {"possible", 4.}};
            if (points.isValid())
                a["points"] = points;
            return QVariant(a);
        };
        QVariantMap c{{"categories", QVariantList{QVariantMap{{"name", "Exam"}, {"weight", 50}, {"points", 12}, {"possible", 16}}, QVariantMap{{"name", "Quiz"}, {"weight", 50}, {"points", 9}, {"possible", 10}}}},
                      {"assignments", QVariantList{item("m", "MCQ Final Exam", {}), item("f", "FRQ Final Exam", {}), item("x", "Problem Set Finalized", {}), item("r", "Final Review", {}), item("g", "Old Final", 3.)}}};
        QCOMPARE(Grades::finals(c), (QStringList{"m", "f"}));
        // Exam (12 + 8x) / 24 and quiz 90, so 80 needs the exam at 70: x = .6
        QCOMPARE(*Grades::neededOn(c, {"m", "f"}, 80), 60.);
        QVERIFY(!Grades::neededOn(c, {"g"}, 80)); // Graded
        QVERIFY(!Grades::neededOn(c, {}, 80));
        // A 0 that holds the place is in the 16 already: (12 + 4x) / 16 = .9, x = .6
        c["assignments"] = QVariantList{item("z", "Final", 0.)};
        QCOMPARE(Grades::finals(c), QStringList{"z"});
        QCOMPARE(*Grades::neededOn(c, {"z"}, 90), 60.);
        // Without categories, in plain points.
        QVariantMap flat{{"assignments", QVariantList{item("a", "Work", 3.), item("b", "Fall Final", {})}}};
        QCOMPARE(*Grades::neededOn(flat, {"b"}, 80), 85.);
    }
    void overview() {
        auto m = [](const char *l, int level) { return QVariant(QVariantMap{{"letter", l}, {"level", level}}); };
        QCOMPARE(*Grades::gpa({m("A-", 1), m("B+", 0), m("D", 1), m("F", 0), m("A", 2), m("N/A", 0)}, false, false), 2.); // 4 3 1 0
        QCOMPARE(*Grades::gpa({m("A-", 1), m("B+", 0), m("D", 1), m("F", 0)}, true, false), 2.25); // No point more for a D
        QCOMPARE(*Grades::gpa({m("A-", 0), m("B+", 0), m("A+", 0)}, false, true), 11. / 3);
        QVERIFY(!Grades::gpa({m("N/A", 0)}, true, true));
        auto n = [](const char *l, double from, QVariant need) { return QVariant(QVariantMap{{"letter", l}, {"from", from}, {"need", need}}); };
        auto s = Grades::study({n("A", 90, 110.), n("B", 80, 60.), n("C", 70, 10.)});
        QCOMPARE(s["letter"].toString(), "B");
        QCOMPARE(s["need"].toDouble(), 60.);
        QCOMPARE(s["swing"].toDouble(), 2.);
        QCOMPARE(Grades::study({n("A", 90, 300.), n("B", 80, 250.)})["letter"].toString(), "");
        QCOMPARE(Grades::study({n("A", 90, QVariant::fromValue(nullptr)), n("B", 80, QVariant::fromValue(nullptr))})["swing"].toDouble(), 0.);
    }
    void history() {
        auto a = [](const char *date, const char *category, double points) { return QVariant(QVariantMap{{"date", date}, {"category", category}, {"counts", true}, {"points", points}, {"possible", 10.}}); };
        const QVariantList work{a("10/2/2026", "T", 5), a("2026-09-01", "Q", 10), a("2026-10-02", "T", 7), a("soon", "T", 0)};
        const auto flat = Grades::history({{"assignments", work}});
        QCOMPARE(flat.size(), 2);
        QCOMPARE(flat[0].toMap()["percent"].toDouble(), 100.);
        QCOMPARE(flat[1].toMap()["date"].toString(), "2026-10-02");
        QCOMPARE(flat[1].toMap()["percent"].toDouble(), 22. / 30 * 100);
        auto w = [](const char *n, double weight) { return QVariant(QVariantMap{{"name", n}, {"weight", weight}, {"points", 99}, {"possible", 100}}); };
        const auto both = Grades::history({{"assignments", work}, {"categories", QVariantList{w("T", 50), w("Q", 50)}}});
        QCOMPARE(both[1].toMap()["percent"].toDouble(), 80.);
    }
    void handover() {
        QVERIFY(!Check::importAll("{}").isEmpty());
        QVERIFY(!Check::importAll("not json").isEmpty());
        const QByteArray plain = R"({"profiles":[{"id":"a","config":{"url":"http://x.y","user":"me"},"password":"p"}]})"; // Not https
        const QByteArray outside = R"({"profiles":[{"id":"../a","config":{"url":"https://x.y","user":"me"},"password":"p"}]})";
        QVERIFY(!Check::importAll(outside).isEmpty());
        QVERIFY(!Check::importAll(plain).isEmpty());
    }
    void whatIf() {
        QCOMPARE(*Grades::projected(bio(), {}, {}), 91.4);
        // Labs 1130 / 1250 = 90.4, tests 80
        QCOMPARE(*Grades::projected(bio(), {QVariantMap{{"id", "1"}, {"points", 50}}}, {}), 85.2);
        QCOMPARE(*Grades::projected(bio(), {QVariantMap{{"id", "2"}, {"points", 10}}}, {}), 86.); // Tests 82
        QCOMPARE(*Grades::projected(bio(), {}, {QVariantMap{{"category", "Tests"}, {"points", 100}, {"possible", 100}}}), 90.);
        QCOMPARE(*Grades::projected(bio(), {QVariantMap{{"id", "3"}, {"points", 9}}}, {}), 85.); // Does not count
    }
    void news() {
        QVERIFY(Grades::changes({}, book()).isEmpty());
        QVERIFY(Grades::changes(book(), book()).isEmpty());
        // As it is after a round through the file.
        QVERIFY(Grades::changes(QJsonDocument::fromJson(QJsonDocument::fromVariant(book()).toJson()).toVariant().toMap(), book()).isEmpty());
        const auto now = Grades::fromJson(QJsonDocument::fromJson(QByteArray(Json).replace("50 Points Possible", "45 / 50").replace("8 / 10", "9 / 10").replace("91.4", "92")).toVariant().toMap());
        const auto n = Grades::changes(book(), now);
        QCOMPARE(n, (QStringList{"Biology: Lab graded 45 / 50", "Biology: Test is now 9 / 10 (was 8 / 10)", "Biology: grade is now 92% A- (was 91.4% A-)"}));
    }
    void portal() {
        const auto json = [](QByteArray s) { return QJsonDocument::fromJson(s).toVariant(); };
        const auto classes = [&](QByteArray data) { return QVariantList{QVariantMap{{"id", 7}, {"name", "Biology "}, {"teacher", "T"}, {"data", json(data)}, {"items", json(Items)}}}; };
        const auto book = Grades::fromPortal("S1", classes(Class));
        QCOMPARE(book["period"].toString(), "S1");
        const auto c = book["courses"].toList()[0].toMap();
        QCOMPARE(c["title"].toString(), "Biology");
        QCOMPARE(c["percent"].toDouble(), 91.4);
        QCOMPARE(c["categories"].toList(), bio()["categories"].toList());
        QCOMPARE(Grades::finalWeight(c), 20.);
        QVariantMap a;
        for (const auto &v : c["assignments"].toList())
            a[v.toMap()["name"].toString()] = v;
        QCOMPARE(a.keys(), (QStringList{"Bonus", "Lab", "Practice", "Test"}));
        QCOMPARE(a["Lab"].toMap()["possible"].toDouble(), 50.);
        QVERIFY(!a["Lab"].toMap().contains("points"));
        QCOMPARE(a["Lab"].toMap()["date"].toString(), "2026-09-02");
        QCOMPARE(a["Test"].toMap()["text"].toString(), "8 / 10");
        QVERIFY(!a["Practice"].toMap()["counts"].toBool());
        QCOMPARE(a["Bonus"].toMap()["possible"].toDouble(), 0.);
        // A 0 to 4 scale: the percentage comes from the categories.
        const auto rubric = Grades::fromPortal("S1", classes(QByteArray(Class).replace("\"maxValue\":100", "\"maxValue\":4")));
        QCOMPARE(rubric["courses"].toList()[0].toMap()["percent"].toDouble(), 85.);
    }
    void semesterFirst() {
        auto m = [](const char *n) { return QVariant(QVariantMap{{"Name", n}}); };
        QCOMPARE(Check::markPeriod({m("P3"), m("Fall")})["Name"].toString(), "Fall");
        QCOMPARE(Check::markPeriod({m("P6"), m("Spring")})["Name"].toString(), "Spring");
        QCOMPARE(Check::markPeriod({m("P3"), m("S1")})["Name"].toString(), "S1");
        QCOMPARE(Check::markPeriod({m("P4")})["Name"].toString(), "P4");
        QVERIFY(Check::markPeriod({}).isEmpty());
    }
    void semesterFromPeriods() {
        auto cls = [](const char *mark, QVariantList grades, QVariantList work) {
            return QVariantMap{{"id", 1}, {"name", "Spanish"}, {"data", QVariantMap{{"GradingPeriodName", "Fall"}, {"isAssignmentWeightingOn", true},
                {"classGrades", QVariantList{QVariantMap{{"calculatedMark", mark}, {"maxValue", 100}, {"totalWeightedPercentage", 0}}}},
                {"measureTypes", QVariantList{QVariantMap{{"id", 7}, {"name", "Tests"}, {"weight", 60}}, QVariantMap{{"id", 8}, {"name", "Class"}, {"weight", 40}}}},
                {"measureTypeGrades", grades}, {"assignments", work}}}};
        };
        auto g = [](int id, double w, double pts, double of) { return QVariant(QVariantMap{{"measureTypeId", id}, {"measureTypeWeight", w}, {"points", pts}, {"pointsPossible", of}}); };
        auto a = [](const char *id, int type, double score, double of) { return QVariant(QVariantMap{{"gradeBookId", id}, {"measureTypeId", type}, {"score", score}, {"pointsPossible", of}}); };
        const auto semester = cls("N/A", {}, {});
        QVERIFY(Check::ungraded(semester["data"].toMap()));
        QVERIFY(!Check::ungraded(cls("B", {}, {})["data"].toMap()));
        const auto p1 = cls("A", {g(7, 60, 9, 10), g(8, 40, 10, 10)}, {a("1", 7, 9, 10), a("2", 8, 10, 10)});
        const auto p2 = cls("C", {g(7, 60, 6, 10), g(8, 40, 5, 10)}, {a("3", 7, 6, 10), a("4", 8, 5, 10)});
        const auto course = Grades::fromPortal("Fall", {Check::combined(semester, {p1, p2})})["courses"].toList()[0].toMap();
        QCOMPARE(course["assignments"].toList().size(), 4);
        QCOMPARE(course["id"].toString(), "1|Spanish|Fall"); // The same class as before, so no news of a new one
        QCOMPARE(course["percent"].toDouble(), 60 * 15 / 20. + 40 * 15 / 20.); // Points added up, not the periods averaged
        QVERIFY(Check::ungraded(Check::combined(semester, {p1})["data"].toMap())); // Still no letter of its own: Finals gives it one
    }
    void skipsAcknowledgement() {
        const QString page = R"(<form action="PXP2_Parent_Acknowledgements.aspx?AGU=0"><input type="hidden" name="__VIEWSTATE" value="v&amp;1" />
            <input type="submit" name="a$btnYes" value="I Acknowledge" /><input type="submit" name="a$btnSkip" value="Skip" /></form>)";
        QCOMPARE(Check::skipForm(page), QByteArray("__VIEWSTATE=v%261&a%24btnSkip=Skip"));
        QVERIFY(Check::skipForm("<input type=\"hidden\" name=\"x\" value=\"1\">").isEmpty());
    }
    void classStanding() {
        const QString page = "<div class=\"gb-class-row\" data-guid='7' data-period='x' data-mark-gu='ab-c'><div scope=\"row\">US</div>"
            "<li><span class=\"mark\">A</span>\n <span class=\"mark-count\">60</span></li><li><span class=\"mark\">B</span><span class=\"mark-count\">30</span></li>"
            "<li><span class=\"mark\">N/A</span><span class=\"mark-count\">5</span></li><li><span class=\"mark\">C</span><span class=\"mark-count\">10</span></li>"
            "<div class=\"gb-class-row\" data-guid='8' data-period='x' data-mark-gu='d'>";
        const auto counts = Check::markCounts(page);
        QCOMPARE(counts.size(), 1);
        const auto spread = counts["7|AB-C"];
        QCOMPARE(spread.size(), 4);
        const QVariantList scale{QVariantMap{{"letter", "A"}, {"from", 90}}, QVariantMap{{"letter", "B"}, {"from", 80}}, QVariantMap{{"letter", "C"}, {"from", 70}}, QVariantMap{{"letter", "D"}, {"from", 60}}};
        // 40 of 100 below an A; a 95 is half way through the A's 60.
        auto s = Grades::standing(spread, "A", 95, scale);
        QCOMPARE(s["percentile"].toDouble(), 70.);
        QCOMPARE(s["top"].toDouble(), 30.);
        QCOMPARE(s["shares"].toList().size(), 3); // N/A left out
        QVERIFY(Grades::standing(spread, "A-", 100, scale)["top"].toDouble() == 1.); // A- counts as an A; never "top 0%"
        QCOMPARE(Grades::standing(spread, "B", 85, scale)["percentile"].toDouble(), 25.);
        QVERIFY(Grades::standing(spread, "D", 65, scale).isEmpty()); // Nobody shown with a D
    }
    void pcHealth() {
        const auto now = QDateTime::fromString("2026-12-02T12:00:00", Qt::ISODate);
        QVariantMap s;
        QCOMPARE(Check::pcProblem(s, {{"checked", "2026-12-02T11:50:00"}}, now), QString());
        QVERIFY(!Check::pcProblem(s, {{"checked", "2026-12-02T11:50:00"}, {"rejected", true}}, now).isEmpty());
        QCOMPARE(Check::pcProblem(s, {}, now.addSecs(3600)), QString());
        QVERIFY(Check::pcProblem(s, {{"checked", "2026-12-02T11:50:00"}}, now.addSecs(9000)).contains("has not checked"));
        QCOMPARE(Check::pcProblem(s, {}, now.addSecs(9000)), QString()); // One miss
        QVERIFY(Check::pcProblem(s, {}, now.addSecs(9600)).contains("reached"));
        QCOMPARE(Check::pcProblem(s, {{"checked", "2026-12-02T14:50:00"}}, now.addSecs(10800)), QString());
        QVariantMap fresh; // Never seen: the two hours start now
        QCOMPARE(Check::pcProblem(fresh, {}, now), QString());
    }
    void semesters() {
        const QDate fall(2026, 12, 2), spring(2027, 5, 2);
        QCOMPARE(Check::semesterKey("Fall", fall), QString("2026–27 Fall"));
        QCOMPARE(Check::semesterKey("S2", spring), QString("2026–27 S2"));
        QCOMPARE(Check::semesterKey("P4", spring), QString());
        auto all = Check::archived({}, book(), fall);
        QCOMPARE(all.keys(), QStringList{"2026–27 S1"});
        QCOMPARE(all["2026–27 S1"].toList().size(), 1); // Art has no grade
        QCOMPARE(Check::archived(all, {{"period", "S1"}}, fall), all); // Empty for a moment
        QCOMPARE(Check::archived(all, {{"period", "P4"}, {"courses", book()["courses"]}}, spring), all);
    }
    void likely() {
        QVariantList work;
        for (double p : {10., 6., 8., 7., 9.})
            work.append(QVariantMap{{"name", "Unit Test"}, {"category", "Tests"}, {"counts", true}, {"points", p}, {"possible", 10.}});
        work.append(QVariantMap{{"name", "Homework"}, {"category", "HW"}, {"counts", true}, {"points", 1.}, {"possible", 10.}});
        work.append(QVariantMap{{"name", "Quiz"}, {"category", "HW"}, {"counts", true}, {"points", 0.}, {"possible", 10.}}); // Not graded yet
        const auto l = Grades::likely({{"assignments", work}}, "Tests");
        QCOMPARE(l["low"].toDouble(), 70.);
        QCOMPARE(l["high"].toDouble(), 90.);
        QCOMPARE(l["count"].toInt(), 5);
        QVERIFY(Grades::likely({{"assignments", work.mid(3)}}, "").isEmpty());
    }
    void keepsInStep() {
        QCOMPARE(*Grades::whatIf(bio(), {}, {}), 91.4);
        QCOMPARE(*Grades::whatIf(bio(), {QVariantMap{{"id", "2"}, {"points", 10}}}, {}), 92.4); // One better, on the school's number
    }
    void slowsDown() {
        const auto now = QDateTime::fromString("2026-12-02T12:00:00", Qt::ISODate);
        auto state = [&](int tried, int until) { return QVariantMap{{"tried", now.addSecs(-60 * tried).toString(Qt::ISODate)}, {"slowUntil", now.addSecs(60 * until).toString(Qt::ISODate)}}; };
        QVERIFY(Check::waits(state(10, 60), now));
        QVERIFY(!Check::waits(state(30, 60), now));
        QVERIFY(!Check::waits(state(10, -1), now));
        QVERIFY(!Check::waits(state(-10, 60), now)); // The clock was set back
        QVERIFY(!Check::waits({}, now));
    }
    void pages() {
        const QString form = "<input type='hidden' name='v' value='a+b&amp;c'><input name=\"u$n\" type=\"text\"><input type=\"password\" name=\"p\"><input type='checkbox' name='x'><input type='submit' name='s' value='Login'>";
        QCOMPARE(Check::loginForm(form, "me", "p&=%2"), "v=a%2Bb%26c&u%24n=me&p=p%26%3D%252&s=Login");
        QVERIFY(Check::loginForm("<p>", "me", "p").isEmpty());
        QCOMPARE(Check::scriptObject("if (PXP.A == 1) x; PXP.A = {\"a\":\"}\\\"{\",\"b\":{\"c\":1}}; y={}", "PXP.A")["b"].toMap()["c"].toInt(), 1);
        QVERIFY(Check::scriptObject("PXP.A = {\"a\":", "PXP.A").isEmpty());
    }
    void addresses() {
        QCOMPARE(Check::baseUrl("http://a.edupoint.com/PXP2_Login_Student.aspx?regenerateSessionId=True"), "https://a.edupoint.com");
        QCOMPARE(Check::baseUrl(" portal.x.org/pxp/ "), "https://portal.x.org/pxp");
        for (const char *bad : {"", "ftp://a.b", "https://u:p@a.b", "nothing", "https://"})
            QCOMPARE(Check::baseUrl(bad), QString());
    }
    void mail() {
        const QVariantMap c{{"smtpHost", "h"}, {"smtpUser", "a@b\nurl = \"x\""}, {"email", "c@d\r\nBcc: e"}};
        const auto config = Check::mailConfig(c, "p\"w\\", "/f");
        QVERIFY(config.contains(":p\\\"w\\\\\"\n"));
        QCOMPARE(config.count("\nurl ="), 1);
        QVERIFY(!Check::mail(c, "s\r\nBcc: x", "b").contains("\nBcc"));
    }
    void sender() {
        const auto own = Check::withSender({{"smtpUser", "a@b"}, {"smtpHost", "h"}, {"email", ""}});
        QCOMPARE(own["email"].toString(), "a@b"); // Blank sends to the sender
        QCOMPARE(Check::withSender({{"smtpUser", "a@b"}, {"smtpHost", "h"}, {"email", "c@d"}})["email"].toString(), "c@d");
    }
};
QTEST_GUILESS_MAIN(FinalsTests)
#include "finals_tests.moc"
