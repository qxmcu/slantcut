#pragma once

#include "ui/theme.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QTextDocument>
#include <QTextFormat>
#include <QTextFrame>
#include <optional>

class QTextBlock;
class QTextCursor;
class QTextTable;

// A part that is shown but cannot be edited, and the reason in plain words.
struct LockedPart {
    QString name;
    QString reason;
};

// Shows a Jira document in a Qt text document and turns it back.
//
// Every Qt block remembers which Jira blocks it sits in (its path) and which Jira block it is
// (its leaf). Both are numbers that point to the original JSON kept in this class, so details
// the app does not understand are written back exactly as they came.
class RichTextDocument : public QTextDocument
{
    Q_OBJECT

public:
    using Path = QList<int>;

    enum ObjectType {
        InlineObject = QTextFormat::UserObject + 1,
        LockedObject,
    };

    // Decides the size of the text.
    enum class Place { Text, Cell, HeadingCell };

    explicit RichTextDocument(QObject* parent = nullptr);

    // The size of ordinary text and the space between paragraphs. Call it before loading.
    void setLook(const theme::TextStyle& style, qreal margin);
    // Removes the empty lines around tables, which are only needed to type there.
    void setForReading();
    // Where the text starts and ends without the space Qt leaves around it.
    qreal spaceAbove() const;
    qreal contentHeight() const;
    qreal tableBottom(const QTextTable& table) const;
    // Moves everything down by part of a pixel.
    void setTopInset(qreal inset);

    // False when the text could not be shown without risking a change. It is then read-only.
    bool load(const QJsonObject& document);
    // Blocks the user did not touch come back exactly as they were loaded.
    QJsonObject save() const;
    // Builds every block again from what is on screen. Used to prove that nothing was lost.
    QJsonObject rebuild() const;
    // The original in the form that rebuild() produces.
    static QJsonObject normalised(const QJsonObject& document);
    const QList<LockedPart>& lockedParts() const
    {
        return m_locked;
    }

    int addNode(const QJsonObject& node);
    QJsonObject node(int id) const;

    Path path(const QTextBlock& block) const;
    // The Jira block this is, such as a heading. A block with no record is a new paragraph.
    QJsonObject leaf(const QTextBlock& block) const;
    void setBlock(const QTextBlock& block, const Path& path, int leafId);
    int leafId(const QTextBlock& block) const;
    // Sets the font an empty block starts with.
    void setStartFormat(const QTextBlock& block, const QJsonObject& leaf);
    bool isLocked(const QTextBlock& block) const;
    // Empty space Qt needs around a table. It is not part of the Jira document.
    bool isFiller(const QTextBlock& block) const;
    // The type of the closest Jira container: "doc", "tableCell", "listItem" and so on.
    QString container(const QTextBlock& block) const;

    QJsonArray marks(const QTextCharFormat& format) const;
    Place place(const QTextBlock& block) const;
    // Formats hold no colours. The colours follow the theme and are added while drawing, because
    // changing a format makes Qt arrange the text again.
    QTextCharFormat textFormat(const QJsonArray& marks, const QJsonObject& leaf,
                               Place place = Place::Text) const;
    QTextCharFormat textFormat(const QJsonArray& marks, const QTextBlock& block) const
    {
        return textFormat(marks, leaf(block), place(block));
    }
    // The colours of some text, where they differ from the ordinary ones.
    QTextCharFormat colors(const QTextCharFormat& format, const QTextBlock& block) const;
    QTextCharFormat objectFormat(const QJsonObject& node, ObjectType type);
    QJsonObject object(const QTextCharFormat& format) const;

    // Inserts Jira blocks after the cursor's block, or in its place when it is empty.
    void insertBlocks(QTextCursor& cursor, const QJsonArray& blocks);
    void insertInline(QTextCursor& cursor, const QJsonArray& nodes, const QJsonObject& leaf);
    // The selected part of the document, for the clipboard.
    QJsonArray selectedBlocks(const QTextCursor& cursor) const;
    bool addRow(QTextTable* table, int after);

    // Matches indents, list markers and fonts to the structure. Call it after changing structure.
    void refreshLooks();

private:
    struct Entry {
        Path path;
        QJsonObject node;
    };
    struct Range {
        int from;
        int to;
    };
    enum class Source { KeepOriginal, Rebuild };

    void build(QTextCursor& cursor, const QJsonArray& blocks, const Path& path, bool& fresh);
    void buildTable(QTextCursor& cursor, const QJsonObject& table, const Path& path, bool& fresh);
    void startBlock(QTextCursor& cursor, const Path& path, int leafId, bool& fresh);
    QString lockReason(const QJsonObject& node) const;

    QList<Entry> entries(QTextFrame::iterator from, const QTextFrame::iterator& to, Source source,
                         const Range* range = nullptr) const;
    void appendBlock(QList<Entry>& list, const QTextBlock& block, Source source,
                     const Range* range) const;
    QJsonObject tableNode(QTextTable* table, Source source, const QRect& cells) const;
    QJsonArray tree(const QList<Entry>& list, qsizetype depth) const;
    QJsonObject write(Source source) const;

    QTextBlockFormat blockFormat(const QTextBlock& block) const;
    // An ordinary line of text, with the line height of the design.
    bool hasTextLines(const QTextBlock& block) const;
    // Qt puts words lower in a line than browsers do. This much is taken from the space above.
    qreal lineShift() const;
    // The widths a table needs for its words, as shares of the whole.
    QList<QTextLength> columnWidths(const QJsonArray& rows, int columns) const;

    QList<QJsonObject> m_nodes;
    QList<LockedPart> m_locked;
    theme::TextStyle m_style = theme::text::paragraph;
    qreal m_margin = theme::page::textMargin;
    bool m_isForReading = false;
    // Set while a table is built, when Qt does not know yet which cell a block is in.
    std::optional<Place> m_buildPlace;
};
