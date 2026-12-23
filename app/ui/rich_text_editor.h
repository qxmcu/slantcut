#pragma once

#include "ui/rich_text_converter.h"

#include <QTextEdit>

// Edits Jira rich text. Structure changes go through this class so that every edit leaves a
// document Jira accepts, and nothing outside the edit changes.
class RichTextEditor : public QTextEdit
{
    Q_OBJECT

public:
    explicit RichTextEditor(QWidget* parent = nullptr);

    // False when the text is shown read-only because editing it could change something.
    bool setContent(const QJsonObject& document);
    QJsonObject content() const;
    bool isEdited() const;
    const QList<LockedPart>& lockedParts() const
    {
        return m_document->lockedParts();
    }
    // Applies the colours of the theme without arranging the text again.
    void updateColors();
    RichTextDocument* richText() const
    {
        return m_document;
    }

    // The address of the link in the selected text, if any.
    QString linkAtSelection() const;

public slots:
    void toggleMark(const QString& type);
    // An empty address removes the link.
    void setLink(const QString& address);
    // Level 0 is an ordinary paragraph.
    void setHeading(int level);
    void toggleList(const QString& type);
    void toggleQuote();
    void toggleCodeBlock();
    void insertMention(const QString& accountId, const QString& name);
    void insertTable(int rows, int columns);
    void addRowBelow();
    void removeRow();
    void indentItem();
    void outdentItem();

protected:
    void keyPressEvent(QKeyEvent* event) override;
    void inputMethodEvent(QInputMethodEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void paintEvent(QPaintEvent* event) override;
    QMimeData* createMimeDataFromSelection() const override;
    bool canInsertFromMimeData(const QMimeData* source) const override;
    void insertFromMimeData(const QMimeData* source) override;

private:
    // Runs a change as one undo step and keeps the cursor where the change left it.
    template <typename Change> void edit(Change change);
    void prepareToType();
    void removeSelection(QTextCursor& cursor);
    void splitBlock(QTextCursor& cursor);
    bool eraseBackward(QTextCursor& cursor);
    bool eraseForward(QTextCursor& cursor);
    void joinWithNext(QTextCursor& cursor, const QTextBlock& block);
    void insertLines(QTextCursor& cursor, const QString& text);
    void insertNodes(QTextCursor& cursor, const QJsonArray& nodes);
    // Puts a block into other containers, without the alignment Jira refuses there.
    void moveInto(const QTextBlock& block, const RichTextDocument::Path& path, int leafId);
    void changeLeaf(const QTextBlock& block, const QJsonObject& leaf);
    void setTextFormats(const QTextBlock& block, const QJsonObject& leaf);
    void makePlain(const QTextBlock& block, int from);
    bool liftItem(const QTextBlock& block);
    void replaceInPaths(const QTextBlock& from, qsizetype depth, int oldId, int newId);
    int copyOf(int nodeId);
    qsizetype itemDepth(const QTextBlock& block) const;
    bool startsItem(const QTextBlock& block) const;
    QList<QTextBlock> selectedBlocks() const;

    // The first block that can be seen in this part, or something around it.
    QTextBlock firstPainted(const QRectF& visible) const;
    // The quote or panel around the block, or 0.
    int boxAround(const QTextBlock& block) const;
    void paintTable(QPainter& painter, const QTextTable& table) const;
    void paintHighlights(QPainter& painter, const QTextBlock& block) const;

    RichTextDocument* m_document;
    QJsonObject m_original;
    bool m_safe = true;
    bool m_isColoring = false;
};
