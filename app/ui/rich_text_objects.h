#pragma once

#include <QObject>
#include <QTextFormat>
#include <QTextObjectInterface>

// Draws the parts of a rich text document that are not plain text: mentions, dates, emoji,
// status labels, link cards, and grey blocks for content that only Jira can edit.
class RichTextObjects : public QObject, public QTextObjectInterface
{
    Q_OBJECT
    Q_INTERFACES(QTextObjectInterface)

public:
    enum { NodeProperty = QTextFormat::UserProperty + 100 };

    using QObject::QObject;

    QSizeF intrinsicSize(QTextDocument* document, int position, const QTextFormat& format) override;
    void drawObject(QPainter* painter, const QRectF& rect, QTextDocument* document, int position,
                    const QTextFormat& format) override;
};
