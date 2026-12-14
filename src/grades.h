#pragma once
#include <QVariant>
#include <optional>

// What the gradebook says, in one shape whichever API it came from, and the arithmetic on it. No I/O.
// gradebook: {period, periods: [{index, name}], courses: [course]}
// course: {id, title, teacher, letter, percent?, categories: [{name, weight, points, possible}], assignments: [assignment]}
// assignment: {id, name, category, date, text, points?, possible?, counts}
namespace Grades {
QVariantMap fromJson(const QVariantMap &traditionalGradebook);
QVariantMap fromXml(const QByteArray &xml); // Empty when it is not a gradebook

// classes: [{id, name, teacher, data, items}], as the website loads them
QVariantMap fromPortal(const QString &period, const QVariantList &classes);

// The letter's share of the grade is settled by what is already known; null when nothing can change it.
// earlier: grade and weight of e.g. the first quarter. The current grade has the weight the others leave.
std::optional<double> neededByWeight(double current, double target, double finalWeight, double earlier = 0, double earlierWeight = 0);
// The score needed on a final of `worth` points that counts in a category. In percent of those points.
std::optional<double> neededByPoints(const QVariantMap &course, const QString &category, double worth, double target);
// The same for assignments already in the gradebook, such as a final in two parts. One with a score stays as it is.
std::optional<double> neededOn(const QVariantMap &course, const QStringList &ids, double target);
bool open(const QVariantMap &assignment); // Not graded yet. A 0 counts as that, as teachers put it in to hold the place
QStringList finals(const QVariantMap &course); // The ones that look like the final and are open
// The grade with some scores replaced: [{id, points}], and new ones: [{category, points, possible}]. Null when there is none.
std::optional<double> projected(const QVariantMap &course, const QVariantList &replaced, const QVariantList &added);
// The same, kept in step with the school's own percentage, which may know of drops and rounding.
std::optional<double> whatIf(const QVariantMap &course, const QVariantList &replaced, const QVariantList &added);
// Where the middle half of past test scores is: {low, high, count}, from tests in the final's category when there are
// three, else from all tests. Empty with fewer than three.
QVariantMap likely(const QVariantMap &course, const QString &category);
// What the final counts for, when the gradebook has a category for it that holds no scores yet. 0 when unknown.
double finalWeight(const QVariantMap &course);

// Scores in order of their dates, as the grade after each day: [{date, percent}]. An estimate, since
// the gradebook only tells when work was due.
QVariantList history(const QVariantMap &course);
// Where a grade stands in its class, from how many got each letter (spread: [{letter, count}]) and where the percentage
// sits in its letter's range of `scale` ([{letter, from}], best first; F below the last). An estimate, as the school
// gives letters, not percentages. {percentile, top: the top share it is in, shares: [{letter, share, mine}]}, empty
// when the letter is not among them.
QVariantMap standing(const QVariantList &spread, const QString &letter, std::optional<double> percent, const QVariantList &scale);
// marks: [{letter, level}], level 0 regular, 1 honors or AP (a point more for a C or better), 2 left out
std::optional<double> gpa(const QVariantList &marks, bool weighted, bool plusMinus);
// What studying can still decide. needs: [{letter, from, need}] from the top. Returns {letter, need, swing}: the best
// letter in reach and what 10% more on the final does to the grade. letter is "" when none is, need <= 0 when it is safe.
QVariantMap study(const QVariantList &needs);

// One line per news since `before`: scores that appeared or changed, and class grades that changed.
QStringList changes(const QVariantMap &before, const QVariantMap &now);
}
