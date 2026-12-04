// finals: StudentVUE grades, what you need on the final, and news when grades change.

#include <QFile>
#include <QGuiApplication>
#include <QIcon>
#include <QProcess>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <algorithm>
#include <cstdio>
#ifdef Q_OS_WIN
#include <fcntl.h>
#include <io.h>
#else
#include <unistd.h>
#endif

#include "backend.h"
#include "check.h"
#include "theme.h"

static bool print(const QByteArray &text) {
    return fwrite(text.constData(), 1, text.size(), stdout) == size_t(text.size()) && fflush(stdout) == 0;
}

// Every profile in a process of its own, so that no login sees another's cookies.
static QString checkAll(bool force) {
    QStringList problems;
    for (const auto &p : Check::profiles()) {
        QProcess one;
        one.start(QCoreApplication::applicationFilePath(), QStringList{"check", "--profile", p.id} + (force ? QStringList{"--force"} : QStringList()));
        if (!one.waitForFinished(4 * 60000) || one.exitStatus() != QProcess::NormalExit || one.exitCode())
            problems += p.name + ": " + (one.state() != QProcess::NotRunning ? QString("took too long") : QString::fromUtf8(one.readAllStandardError()).trimmed());
    }
    return problems.join('\n');
}

int main(int argc, char *argv[]) {
    if (argc > 1) {
        QCoreApplication app(argc, argv);
        const auto args = app.arguments();
        QString problem;
        const auto at = args.indexOf("--profile");
        const QString id = at > 0 ? args.value(at + 1) : Check::current();
        const auto all = Check::profiles();
        if (std::none_of(all.begin(), all.end(), [&](const Check::Profile &p) { return p.id == id; })) {
            fprintf(stderr, "no such profile\n");
            return 1;
        }
        Check::useProfile(id);
        if (args[1] == "check" && at < 0 && all.size() > 1)
            problem = checkAll(args.contains("--force"));
        else if (args[1] == "check")
            problem = Check::run(args.contains("--force"));
        else if (args[1] == "test")
            problem = Check::test();
        else if (args[1] == "bar")
            print(Check::bar());
#ifndef Q_OS_WIN
        else if (args[1] == "export") // Holds the passwords, so it goes into a pipe and never onto a screen
            problem = isatty(1) ? "export goes into a pipe: see bin/to-pc" : print(Check::exportAll()) ? "" : "could not write";
        else if (args[1] == "handover")
            problem = Check::handover();
#endif
        else if (args[1] == "import") {
            QFile in;
            problem = in.open(stdin, QIODevice::ReadOnly) ? Check::importAll(in.readAll()) : "could not read";
        }
        else
            problem = "usage: finals [check [--force] [--profile id] | test | bar | import]";
        if (!problem.isEmpty())
            fprintf(stderr, "%s\n", qPrintable(problem));
        return problem.isEmpty() ? 0 : 1;
    }
    QGuiApplication app(argc, argv);
    app.setApplicationName("finals");
    app.setDesktopFileName("finals");
    app.setWindowIcon(QIcon::fromTheme("finals"));
    QQuickStyle::setStyle("Material");

    Theme theme;
    Backend backend;
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty("theme", &theme);
    engine.rootContext()->setContextProperty("backend", &backend);
    engine.load(QUrl("qrc:/Main.qml"));
    if (engine.rootObjects().isEmpty())
        return 1;
    return app.exec();
}
