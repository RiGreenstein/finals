#pragma once
#include <QDateTime>
#include <QVariant>

// The part that talks to the school, the keyring and the mail server. Blocks, so the window runs it as `finals check`.
namespace Check {
// A login with its own settings, grades and passwords. "main" is the first, from before there were others.
struct Profile { QString id, name; bool sent = false; }; // sent: came from another computer
QList<Profile> profiles(); // Never empty
QString current(); // The one the window and the bar show
bool saveProfiles(const QList<Profile> &all, const QString &current);
QString removeProfile(const QString &id); // With its grades and passwords. A problem, or ""
void useProfile(const QString &id); // What everything below works on
QString profile();

QString dataDir();
QVariantMap readMap(const QString &name);
bool writeMap(const QString &name, const QVariantMap &map);

// "https://district.edupoint.com/PXP2_Login.aspx" to its base, or "" when it is not an address.
QString baseUrl(const QString &typed);

// The fields of the website's sign-in form, filled in and encoded. Empty when there is no such form.
// The form that presses Skip on a page of documents to acknowledge, empty when it has no Skip.
QByteArray skipForm(const QString &html);
QByteArray loginForm(const QString &html, const QString &user, const QString &password);
// How many in each class got each letter, as the gradebook page holds it for its "Class Grades" ring:
// "classID|MARKGU" to [{letter, count}].
QHash<QString, QVariantList> markCounts(const QString &html);
// The object a page's script assigns to `name`.
QVariantMap scriptObject(const QString &html, const QString &name);

// The semester, where a period such as "P3/S1" has both. Else the first.
QVariantMap markPeriod(const QVariantList &marks);
// A class the website shows with no grade for this mark, such as N/A for a semester its teacher leaves blank.
bool ungraded(const QVariantMap &classData);
// The class as the website loads it ({id, name, teacher, data, items}), with the work and category points of each period
// in `parts` added up as one grade, for a semester that has none of its own.
QVariantMap combined(QVariantMap semester, const QVariantList &parts);

bool storeSecret(const QString &kind, const QString &value); // "" removes it
QString secret(const QString &kind);
QString mailPassword(); // The profile's own, else the main profile's: one app password serves them all
QVariantMap withSender(QVariantMap config); // Fills the sender and mail server from the main profile, and "Send to" from the sender

// Fetches, stores, and tells what is new. force: also after a rejected password, which otherwise stops
// checking so the account is not locked. Returns a problem to show, or "".
QString run(bool force);
// After a failed check it is every 30 minutes for a day, however often the timer runs.
bool waits(const QVariantMap &state, const QDateTime &now);
// Whether the other computer still checks, from its state (empty when it could not be reached). Updates state and
// returns a problem, or "". Two misses in a row are needed, as a laptop that wakes up takes a moment to get online.
QString pcProblem(QVariantMap &state, const QVariantMap &pc, const QDateTime &now);
// "2026–27 Fall", or "" when it is not a semester.
QString semesterKey(const QString &period, const QDate &date);
// semesters with this gradebook's grades in it: {key: [{id, title, letter, percent}]}
QVariantMap archived(QVariantMap semesters, const QVariantMap &gradebook, const QDate &date);
QString test(); // Sends a test to wherever alerts go

// Every sign-in and its settings as one document, for the computer that should do the checking.
QByteArray exportAll();
QString importAll(const QByteArray &document); // A problem, or ""
QString handover(); // From now on the other computer sends the alerts
QByteArray bar(); // For Omarchy's bar

// curl's configuration for one mail. The password travels on its stdin, never in its arguments.
QByteArray mailConfig(const QVariantMap &config, const QString &password, const QString &file);
QByteArray mail(const QVariantMap &config, const QString &subject, const QString &body);
}
