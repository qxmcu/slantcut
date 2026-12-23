#include "core/adf_document.h"

#include <QDateTime>
#include <QHash>
#include <QJsonDocument>
#include <QSet>
#include <QTimeZone>
#include <QUuid>

using namespace Qt::StringLiterals;

namespace adf
{

namespace
{
QJsonObject withoutMentionNames(QJsonObject node)
{
    if (type(node) == u"mention") {
        QJsonObject attrs = node.value("attrs"_L1).toObject();
        attrs.remove("text"_L1);
        node["attrs"_L1] = attrs;
    }
    if (node.contains("content"_L1)) {
        QJsonArray children;
        for (const QJsonValue& child : content(node))
            children.append(withoutMentionNames(child.toObject()));
        node["content"_L1] = children;
    }
    return node;
}
} // namespace

std::optional<QJsonObject> parse(const QByteArray& json)
{
    const QJsonObject root = QJsonDocument::fromJson(json).object();
    if (type(root) != u"doc" || root["version"_L1].toInt() != 1 || !root["content"_L1].isArray())
        return std::nullopt;
    return root;
}

QString type(const QJsonObject& node)
{
    return node["type"_L1].toString();
}

QJsonArray content(const QJsonObject& node)
{
    return node["content"_L1].toArray();
}

QJsonObject withContent(QJsonObject node, const QJsonArray& content)
{
    if (content.isEmpty())
        node.remove("content"_L1);
    else
        node["content"_L1] = content;
    return node;
}

QJsonObject asNewNode(QJsonObject node)
{
    static const QSet<QString> needId{u"taskList"_s, u"taskItem"_s, u"blockTaskItem"_s,
                                      u"decisionList"_s, u"decisionItem"_s};
    // value() is used because [] on an object that can change adds the missing key.
    QJsonObject attrs = node.value("attrs"_L1).toObject();
    const bool hadId = attrs.contains("localId"_L1);
    if (needId.contains(type(node))) {
        attrs["localId"_L1] = QUuid::createUuid().toString(QUuid::WithoutBraces);
        node["attrs"_L1] = attrs;
    } else if (hadId) {
        attrs.remove("localId"_L1);
        if (attrs.isEmpty())
            node.remove("attrs"_L1);
        else
            node["attrs"_L1] = attrs;
    }
    if (node.contains("content"_L1)) {
        QJsonArray children;
        for (const QJsonValue& child : content(node))
            children.append(asNewNode(child.toObject()));
        node["content"_L1] = children;
    }
    return node;
}

QJsonObject document(const QJsonArray& blocks)
{
    return {{u"type"_s, u"doc"_s}, {u"version"_s, 1}, {u"content"_s, blocks}};
}

QJsonObject text(const QString& words, const QJsonArray& marks)
{
    QJsonObject node{{u"type"_s, u"text"_s}, {u"text"_s, words}};
    if (!marks.isEmpty())
        node["marks"_L1] = marks;
    return node;
}

QJsonArray joinedText(const QJsonArray& inlineNodes)
{
    QJsonArray joined;
    for (const QJsonValue& value : inlineNodes) {
        QJsonObject node = value.toObject();
        if (type(node) == u"text" && node.value("text"_L1).toString().isEmpty())
            continue;
        if (type(node) == u"text" && node.value("marks"_L1).toArray().isEmpty())
            node.remove("marks"_L1);
        if (type(node) == u"text" && !joined.isEmpty()) {
            QJsonObject previous = joined.last().toObject();
            const QString words =
                previous.value("text"_L1).toString() + node.value("text"_L1).toString();
            previous["text"_L1] = node.value("text"_L1);
            if (previous == node) {
                previous["text"_L1] = words;
                joined.replace(joined.size() - 1, previous);
                continue;
            }
        }
        joined.append(node);
    }
    return joined;
}

QString plainText(const QJsonObject& node)
{
    const QString kind = type(node);
    const QJsonObject attrs = node["attrs"_L1].toObject();
    if (kind == u"text")
        return node["text"_L1].toString();
    if (kind == u"hardBreak")
        return u"\n"_s;
    if (kind == u"date")
        return QDateTime::fromMSecsSinceEpoch(attrs["timestamp"_L1].toString().toLongLong(),
                                              QTimeZone::UTC)
            .date()
            .toString(Qt::ISODate);
    if (kind == u"emoji" && attrs["text"_L1].toString().isEmpty())
        return attrs["shortName"_L1].toString();
    if (attrs.contains("text"_L1))
        return attrs["text"_L1].toString();
    if (attrs.contains("url"_L1))
        return attrs["url"_L1].toString();

    QString words;
    for (const QJsonValue& child : content(node)) {
        const QJsonObject childNode = child.toObject();
        if (!words.isEmpty() && !isInline(type(childNode)))
            words += u'\n';
        words += plainText(childNode);
    }
    return words;
}

QString describe(const QJsonObject& node)
{
    static const QHash<QString, QString> names{
        {u"expand"_s, u"Expand section"_s},      {u"nestedExpand"_s, u"Expand section"_s},
        {u"mediaSingle"_s, u"Image"_s},          {u"mediaGroup"_s, u"Files"_s},
        {u"mediaInline"_s, u"File"_s},           {u"rule"_s, u"Line"_s},
        {u"layoutSection"_s, u"Columns"_s},      {u"blockCard"_s, u"Link card"_s},
        {u"embedCard"_s, u"Embedded page"_s},    {u"table"_s, u"Table"_s},
        {u"extension"_s, u"App content"_s},      {u"bodiedExtension"_s, u"App content"_s},
        {u"inlineExtension"_s, u"App content"_s}};
    QString name = names.value(type(node), u"Unsupported content"_s);

    const QJsonObject attrs = node["attrs"_L1].toObject();
    QString detail = attrs["title"_L1].toString();
    if (detail.isEmpty())
        detail = attrs["url"_L1].toString();
    if (detail.isEmpty() && type(node) == u"mediaSingle")
        detail = content(node).first().toObject()["attrs"_L1].toObject()["alt"_L1].toString();
    return detail.isEmpty() ? name : name + u": "_s + detail;
}

bool isInline(const QString& type)
{
    static const QSet<QString> types{
        u"text"_s,   u"hardBreak"_s,  u"mention"_s,     u"emoji"_s,           u"date"_s,
        u"status"_s, u"inlineCard"_s, u"mediaInline"_s, u"inlineExtension"_s, u"placeholder"_s};
    return types.contains(type);
}

bool fits(const QString& container, const QString& block)
{
    static const QSet<QString> lists{u"bulletList"_s, u"orderedList"_s};
    static const QSet<QString> simple =
        lists + QSet<QString>{u"paragraph"_s, u"codeBlock"_s, u"mediaSingle"_s};
    static const QSet<QString> media{u"mediaGroup"_s};
    static const QSet<QString> tasks{u"taskList"_s, u"decisionList"_s, u"rule"_s, u"heading"_s};
    static const QSet<QString> cell =
        simple + media + tasks + QSet<QString>{u"blockquote"_s, u"panel"_s,     u"nestedExpand"_s,
                                               u"blockCard"_s,  u"embedCard"_s, u"extension"_s};
    static const QHash<QString, QSet<QString>> allowed{
        {u"bulletList"_s, {u"listItem"_s}},
        {u"orderedList"_s, {u"listItem"_s}},
        {u"taskList"_s, {u"taskItem"_s, u"taskList"_s, u"blockTaskItem"_s}},
        {u"decisionList"_s, {u"decisionItem"_s}},
        {u"listItem"_s, simple + QSet<QString>{u"taskList"_s}},
        {u"blockquote"_s, simple + media},
        {u"panel"_s, simple + media + tasks + QSet<QString>{u"blockCard"_s}},
        {u"tableCell"_s, cell},
        {u"tableHeader"_s, cell}};
    if (container == u"doc") {
        static const QSet<QString> parts{u"listItem"_s, u"taskItem"_s, u"decisionItem"_s,
                                         u"blockTaskItem"_s, u"nestedExpand"_s};
        return !isInline(block) && !parts.contains(block);
    }
    return allowed.value(container).contains(block);
}

QJsonObject withoutLayoutMarks(QJsonObject node)
{
    if (!node.contains("marks"_L1))
        return node;
    QJsonArray kept;
    for (const QJsonValue& mark : node.value("marks"_L1).toArray()) {
        const QString name = type(mark.toObject());
        if (name != u"alignment" && name != u"indentation")
            kept.append(mark);
    }
    if (kept.isEmpty())
        node.remove("marks"_L1);
    else
        node["marks"_L1] = kept;
    return node;
}

bool sameContent(const QJsonObject& a, const QJsonObject& b)
{
    return a == b || withoutMentionNames(a) == withoutMentionNames(b);
}

} // namespace adf
