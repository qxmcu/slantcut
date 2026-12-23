#include "api/jira_error.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QSslCertificate>
#include <QSslError>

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
        return signedOut();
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

JiraError JiraError::wrongClock()
{
    return {Kind::WrongClock,
            tr("The date or time of this computer looks wrong, so no secure connection is "
               "possible. Correct it in the system settings and try again.")};
}

JiraError JiraError::signInDown()
{
    return {Kind::SignInDown, tr("Slantcut could not renew your sign-in. You are still signed in. "
                                 "Try again in a few minutes.")};
}

JiraError JiraError::signInLocked()
{
    return {Kind::SignInLocked, tr("Your system did not let Slantcut read the saved sign-in. "
                                   "Allow it when the system asks, then try again.")};
}

JiraError JiraError::signedOut()
{
    return {Kind::SignedOut, tr("You are signed out of Jira. Sign in again to continue.")};
}

JiraError JiraError::accessRefused()
{
    return {Kind::NotAllowed, tr("Jira did not let Slantcut do this. Ask a Jira admin whether the "
                                 "app is allowed on your site.")};
}

std::shared_ptr<bool> JiraError::watchClock(QNetworkReply* reply)
{
    auto isWrong = std::make_shared<bool>(false);
    QObject::connect(
        reply, &QNetworkReply::sslErrors, reply, [isWrong](const QList<QSslError>& errors) {
            const QDateTime now = QDateTime::currentDateTimeUtc();
            for (const QSslError& error : errors) {
                const QSslCertificate certificate = error.certificate();
                // Not every system says that the date is the reason.
                *isWrong |= error.error() == QSslError::CertificateExpired ||
                            error.error() == QSslError::CertificateNotYetValid ||
                            (!certificate.isNull() &&
                             (now < certificate.effectiveDate() || now > certificate.expiryDate()));
            }
        });
    return isWrong;
}

QString JiraError::userAgent()
{
    return u"Slantcut/"_s + QCoreApplication::applicationVersion();
}
