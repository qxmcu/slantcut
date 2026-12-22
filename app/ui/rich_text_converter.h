#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QTextDocument>
#include <QTextFormat>
#include <QTextFrame>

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

    explicit RichTextDocument(QObject* parent = nullptr);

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
    QTextCharFormat textFormat(const QJsonArray& marks, const QJsonObject& leaf) const;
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

    QList<QJsonObject> m_nodes;
    QList<LockedPart> m_locked;
};
