#include "saved_tickets.h"

#include "api/saved_source.h"
#include "core/ticket_store.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRandomGenerator>
#include <QSettings>
#include <QTimeZone>

using namespace Qt::StringLiterals;

namespace
{
const QStringList verbs{u"Fix"_s,    u"Move"_s,  u"Check"_s, u"Explain"_s,
                        u"Remove"_s, u"Speed up"_s, u"Test"_s,  u"Show"_s};
const QStringList things{u"refunds"_s,        u"the invoice total"_s, u"split shipments"_s,
                         u"saved addresses"_s, u"the VAT rate"_s,      u"payout emails"_s,
                         u"expired cards"_s,   u"the export"_s,        u"currency rounding"_s};
const QStringList places{u"on the checkout page"_s, u"for customers in Ireland"_s,
                         u"after a failed payment"_s, u"in the monthly report"_s,
                         u"when an order has two addresses"_s, u"on small screens"_s,
                         u"before the price change"_s};
constexpr int people = 40;
constexpr int spaces = 12;

template <typename List> auto pick(QRandomGenerator& random, const List& list)
{
    return list[random.bounded(int(list.size()))];
}

QJsonObject person(int number)
{
    return {{u"accountId"_s, u"person-%1"_s.arg(number)},
            {u"displayName"_s, number == 0 ? u"Mara Roth"_s : u"Person Number%1"_s.arg(number)}};
}

QJsonObject named(const QString& name)
{
    return {{u"name"_s, name}};
}
} // namespace

bool makeSavedTickets(const QString& folder, int count)
{
    QFile samples(u":/sample-tickets.json"_s);
    if (!QDir().mkpath(folder) || !samples.open(QIODevice::ReadOnly))
        return false;
    const QJsonObject json = QJsonDocument::fromJson(samples.readAll()).object();
    const QJsonArray models = json["issues"_L1].toArray();

    TicketStore store(SavedSource::fileIn(folder));
    if (!store.isOpen() || !store.savePerson(person(0)))
        return false;
    QRandomGenerator random(1);
    const QDateTime now = QDateTime::currentDateTimeUtc();
    const auto moment = [&](int number) {
        return now.addSecs(-qint64(number) * 300)
            .toTimeZone(QTimeZone::UTC)
            .toString(Qt::ISODateWithMs);
    };
    QList<QJsonObject> issues;
    for (int i = 0; i < count; ++i) {
        // The texts, comments and history come from the sample tickets, so they are as long and as
        // varied as those.
        QJsonObject issue = models[i % models.size()].toObject();
        QJsonObject fields = issue["fields"_L1].toObject();
        const int space = random.bounded(spaces);
        issue["key"_L1] = u"TEAM%1-%2"_s.arg(space).arg(count - i);
        issue["names"_L1] = json["names"_L1];
        issue["schema"_L1] = json["schema"_L1];
        fields["summary"_L1] =
            u"%1 %2 %3"_s.arg(pick(random, verbs), pick(random, things), pick(random, places));
        fields["project"_L1] =
            QJsonObject{{u"key"_s, u"TEAM%1"_s.arg(space)}, {u"name"_s, u"Team %1"_s.arg(space)}};
        const bool isStarted = random.bounded(2) == 1;
        fields["status"_L1] = QJsonObject{
            {u"id"_s, isStarted ? u"2"_s : u"1"_s},
            {u"name"_s, isStarted ? u"In progress"_s : u"To do"_s},
            {u"statusCategory"_s,
             QJsonObject{{u"key"_s, isStarted ? u"indeterminate"_s : u"new"_s}}}};
        // All of them are in the Inbox, which is the longest list the app can have to show.
        fields["reporter"_L1] = person(0);
        fields["assignee"_L1] = person(random.bounded(people));
        fields["priority"_L1] = named(pick(random, QStringList{u"High"_s, u"Medium"_s, u"Low"_s}));
        fields["issuetype"_L1] = named(random.bounded(4) == 0 ? u"Bug"_s : u"Task"_s);
        fields["created"_L1] = moment(i + 10000);
        fields["updated"_L1] = moment(i);
        issue["fields"_L1] = fields;
        issues.append(issue);
    }
    if (!store.save(issues))
        return false;

    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, folder);
    QSettings settings(QSettings::IniFormat, QSettings::UserScope, u"Slantcut"_s, u"Slantcut"_s);
    settings.setValue("site"_L1, u"https://example.atlassian.net"_s);
    settings.sync();
    return settings.status() == QSettings::NoError;
}
