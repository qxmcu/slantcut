#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <optional>

// Helpers for Atlassian Document Format, the JSON tree Jira uses for rich text.
namespace adf
{

// Empty when the bytes are not a document this app understands.
std::optional<QJsonObject> parse(const QByteArray& json);

QString type(const QJsonObject& node);
QJsonArray content(const QJsonObject& node);
QJsonObject withContent(QJsonObject node, const QJsonArray& content);
// A copy with new IDs all the way down, because Jira expects each ID to be used once.
QJsonObject asNewNode(QJsonObject node);

QJsonObject document(const QJsonArray& blocks);
QJsonObject text(const QString& words, const QJsonArray& marks = {});

// Joins neighbouring text with the same marks and drops empty text. Jira shows both the same way.
QJsonArray joinedText(const QJsonArray& inlineNodes);

// Everything a reader would see as words, without formatting.
QString plainText(const QJsonObject& node);
// The name to show for content the app cannot edit, such as "Expand section".
QString describe(const QJsonObject& node);

bool isInline(const QString& type);
// Whether Jira allows this block directly inside that container.
bool fits(const QString& container, const QString& block);

// Jira allows centred and indented text only outside lists, quotes and panels.
QJsonObject withoutLayoutMarks(QJsonObject node);

// Whether two versions say the same. Jira fills in the current name of a mentioned person, so a
// different name for the same account is not a change.
bool sameContent(const QJsonObject& a, const QJsonObject& b);

} // namespace adf
