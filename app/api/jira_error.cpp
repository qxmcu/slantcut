#include "api/jira_error.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

using namespace Qt::StringLiterals;

namespace
{
QString reasonFrom(const QByteArray& body)
{
    const QJsonObject reply = QJsonDocument::fromJson(body).object();
    QStringList reasons;
    for (const QJsonValue& message : reply["errorMessages"_L1].toArray())
        reasons.append(message.toString());
    for (const QJsonValue& message : reply["errors"_L1].toObject())
        reasons.append(message.toString());
    return reasons.join(u' ');
}
} // namespace

JiraError JiraError::fromStatus(int status, const QByteArray& body, int retryAfterSeconds)
{
    switch (status) {
    case 400: {
        const QString reason = reasonFrom(body);
        return {Kind::Refused,
                reason.isEmpty()
                    ? tr("Jira did not accept this change. Check the text and try again.")
                    : tr("Jira did not accept this change: %1").arg(reason)};
    }
    case 401:
        return {Kind::SignedOut, tr("You are signed out of Jira. Sign in again to continue.")};
    case 403:
        return {Kind::NotAllowed,
                tr("You do not have permission to do this. Ask a Jira admin for access.")};
    case 404:
        return {Kind::NotFound, tr("This was deleted or you can no longer see it. Open it in Jira "
                                   "to check.")};
    case 409:
        return {Kind::Conflict,
                tr("Jira was changing this at the same time. Wait a moment and try again.")};
    case 429:
        return {Kind::Busy,
                retryAfterSeconds > 0
                    ? tr("Jira is limiting requests. Try again in %n second(s).", nullptr,
                         retryAfterSeconds)
                    : tr("Jira is limiting requests. Wait a minute and try again."),
                retryAfterSeconds};
    default:
        if (status >= 500)
            return {Kind::JiraDown,
                    tr("Jira has a problem right now. Try again in a few minutes.")};
        return badReply();
    }
}

JiraError JiraError::offline()
{
    return {Kind::Offline, tr("No connection to Jira. Check your internet and try again.")};
}

JiraError JiraError::timeout()
{
    return {Kind::Timeout, tr("Jira took too long to answer. Try again.")};
}

JiraError JiraError::badReply()
{
    return {Kind::BadReply, tr("Jira sent a reply the app did not understand. Open it in Jira "
                               "instead.")};
}
