#include "ui/rich_text_converter.h"

#include "core/adf_document.h"
#include "ui/painting.h"
#include "ui/rich_text_objects.h"

#include <QAbstractTextDocumentLayout>
#include <QJsonDocument>
#include <QSet>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextList>
#include <QTextTable>

using namespace Qt::StringLiterals;

namespace
{
enum Property {
    PathProperty = QTextFormat::UserProperty + 1,
    LeafProperty,
    FillerProperty,
    MarksProperty,
    ObjectProperty,
    ListProperty,
    TableProperty,
    RowProperty,
    CellProperty,
};

const QSet<QString> containers{u"bulletList"_s, u"orderedList"_s, u"listItem"_s,    u"blockquote"_s,
                               u"panel"_s,      u"taskList"_s,    u"decisionList"_s};
const QSet<QString> lists{u"bulletList"_s, u"orderedList"_s, u"taskList"_s, u"decisionList"_s};
const QSet<QString> inlineLeaves{u"paragraph"_s, u"heading"_s, u"taskItem"_s, u"decisionItem"_s};
const QJsonObject emptyParagraph{{u"type"_s, u"paragraph"_s}};

bool isPlainText(const QJsonObject& node)
{
    for (const QString& key : node.keys()) {
        if (key != u"type" && key != u"text" && key != u"marks")
            return false;
    }
    return adf::type(node) == u"text";
}

// Qt gives these characters a meaning of their own, so they cannot be shown as text.
bool hasReservedCharacter(const QString& words, bool allowNewLines)
{
    for (const QChar c : words) {
        const char16_t code = c.unicode();
        if ((code == u'\n' && !allowNewLines) || code == u'\r' || code == 0 || code == 0x2028 ||
            code == 0x2029 || code == 0xfffc || (code >= 0xfdd0 && code <= 0xfdef))
            return true;
    }
    return false;
}

int span(const QJsonObject& cell, QLatin1StringView name)
{
    return cell["attrs"_L1].toObject()[name].toInt(1);
}

void setCellPadding(QTextTableCellFormat& format, bool isFirstRow)
{
    format.setLeftPadding(theme::page::cellPaddingX);
    format.setRightPadding(theme::page::cellPaddingX);
    // Every row but the first has a line above it.
    format.setTopPadding(theme::page::cellPaddingY + (isFirstRow ? 0 : 1));
    format.setBottomPadding(theme::page::cellPaddingY);
}

QJsonObject normalisedNode(const QJsonObject& node)
{
    const QString kind = adf::type(node);
    if (inlineLeaves.contains(kind) || kind == u"codeBlock")
        return adf::withContent(node, adf::joinedText(adf::content(node)));
    if (!node.contains("content"_L1))
        return node;
    QJsonArray children;
    for (const QJsonValue& child : adf::content(node))
        children.append(normalisedNode(child.toObject()));
    QJsonObject result = node;
    result["content"_L1] = children;
    return result;
}
} // namespace

RichTextDocument::RichTextDocument(QObject* parent) : QTextDocument(parent)
{
    // Number 0 means "a new paragraph", so real records start at 1.
    m_nodes.append(emptyParagraph);
    setDefaultFont(theme::font(m_style));
    setDocumentMargin(0);
    setIndentWidth(theme::page::listIndent);
    auto* objects = new RichTextObjects(this);
    documentLayout()->registerHandler(InlineObject, objects);
    documentLayout()->registerHandler(LockedObject, objects);
}

void RichTextDocument::setLook(const theme::TextStyle& style, qreal margin)
{
    m_style = style;
    m_margin = margin;
    setDefaultFont(theme::font(style));
}

void RichTextDocument::setForReading()
{
    m_isForReading = true;
}

bool RichTextDocument::hasTextLines(const QTextBlock& block) const
{
    if (!block.isValid() || isFiller(block) || isLocked(block) || place(block) != Place::Text)
        return false;
    const QString kind = adf::type(leaf(block));
    return kind != u"heading" && kind != u"codeBlock";
}

qreal RichTextDocument::lineShift() const
{
    // Qt puts the words so that four fifths of the line are above their base line.
    const QFontMetricsF metrics(theme::font(m_style));
    const qreal height = m_style.size * theme::paragraphLine;
    return height * 0.8 - metrics.ascent() - (height - metrics.height()) / 2;
}

qreal RichTextDocument::spaceAbove() const
{
    // Qt leaves out the space above the first block.
    return begin().blockFormat().topMargin();
}

qreal RichTextDocument::contentHeight() const
{
    const QAbstractTextDocumentLayout* layout = documentLayout();
    const QTextBlock last = lastBlock();
    // Qt lays out text in steps. Asking where the last block is makes it finish first.
    const qreal bottom = layout->blockBoundingRect(last).bottom();
    qreal height = bottom - rootFrame()->frameFormat().topMargin();
    if (isFiller(last) && m_isForReading) {
        const QTextTable* table = QTextCursor(last.previous()).currentTable();
        if (!table)
            return height;
        return tableBottom(*table) - rootFrame()->frameFormat().topMargin();
    }
    if (hasTextLines(last)) {
        const QTextLayout* words = last.layout();
        const qreal line = words->lineAt(words->lineCount() - 1).height();
        height += m_style.size * theme::paragraphLine - line + lineShift();
    }
    return height;
}

qreal RichTextDocument::tableBottom(const QTextTable& table) const
{
    // Qt's own size for a table is up to two pixels too large.
    qreal bottom = 0;
    for (int c = 0; c < table.columns(); ++c) {
        const QTextBlock end = table.cellAt(table.rows() - 1, c).lastCursorPosition().block();
        bottom = std::max(bottom, documentLayout()->blockBoundingRect(end).bottom());
    }
    return bottom + theme::page::cellPaddingY;
}

void RichTextDocument::setTopInset(qreal inset)
{
    QTextFrameFormat format = rootFrame()->frameFormat();
    if (qFuzzyCompare(format.topMargin() + 1, inset + 1))
        return;
    format.setTopMargin(inset);
    rootFrame()->setFrameFormat(format);
}

bool RichTextDocument::load(const QJsonObject& document)
{
    setUndoRedoEnabled(false);
    clear();
    m_nodes.resize(1);
    m_locked.clear();

    QTextCursor cursor(this);
    QTextBlockFormat filler;
    filler.setProperty(FillerProperty, true);
    cursor.setBlockFormat(filler);
    bool fresh = true;
    build(cursor, adf::content(document), {}, fresh);
    refreshLooks();

    setUndoRedoEnabled(true);
    setModified(false);
    return save() == document && rebuild() == normalised(document);
}

QJsonObject RichTextDocument::save() const
{
    return write(Source::KeepOriginal);
}

QJsonObject RichTextDocument::rebuild() const
{
    return write(Source::Rebuild);
}

QJsonObject RichTextDocument::normalised(const QJsonObject& document)
{
    // Locked blocks are never rebuilt, so only the parts that are editable are normalised.
    RichTextDocument rules;
    const auto walk = [&rules](const auto& self, const QJsonObject& node) -> QJsonObject {
        const QString kind = adf::type(node);
        if (kind != u"doc" && kind != u"tableRow" && kind != u"tableCell" &&
            kind != u"tableHeader" && !rules.lockReason(node).isEmpty())
            return node;
        if (inlineLeaves.contains(kind) || kind == u"codeBlock")
            return normalisedNode(node);
        QJsonArray children;
        for (const QJsonValue& child : adf::content(node))
            children.append(self(self, child.toObject()));
        QJsonObject result = node;
        result["content"_L1] = children;
        return result;
    };
    return walk(walk, document);
}

QJsonObject RichTextDocument::write(Source source) const
{
    const QJsonArray blocks = tree(entries(rootFrame()->begin(), rootFrame()->end(), source), 0);
    return adf::document(blocks);
}

int RichTextDocument::addNode(const QJsonObject& node)
{
    m_nodes.append(node);
    return int(m_nodes.size()) - 1;
}

QJsonObject RichTextDocument::node(int id) const
{
    return m_nodes.value(id, emptyParagraph);
}

RichTextDocument::Path RichTextDocument::path(const QTextBlock& block) const
{
    return block.blockFormat().property(PathProperty).value<Path>();
}

int RichTextDocument::leafId(const QTextBlock& block) const
{
    return block.blockFormat().intProperty(LeafProperty);
}

QJsonObject RichTextDocument::leaf(const QTextBlock& block) const
{
    return node(leafId(block));
}

bool RichTextDocument::isFiller(const QTextBlock& block) const
{
    return block.length() == 1 && block.blockFormat().boolProperty(FillerProperty);
}

bool RichTextDocument::isLocked(const QTextBlock& block) const
{
    const QTextBlock::iterator first = block.begin();
    return !first.atEnd() && first.fragment().charFormat().objectType() == LockedObject;
}

QString RichTextDocument::container(const QTextBlock& block) const
{
    const Path ids = path(block);
    if (!ids.isEmpty())
        return adf::type(node(ids.last()));
    return QTextCursor(block).currentTable() ? u"tableCell"_s : u"doc"_s;
}

void RichTextDocument::setBlock(const QTextBlock& block, const Path& path, int leafId)
{
    QTextBlockFormat format;
    format.setProperty(PathProperty, QVariant::fromValue(path));
    format.setProperty(LeafProperty, leafId);
    QTextCursor(block).setBlockFormat(format);
}

void RichTextDocument::setStartFormat(const QTextBlock& block, const QJsonObject& leaf)
{
    // Qt keeps the formats of tables and cells on the marks around them, which count as the start
    // of the next block. Those must not be replaced. The marks are checked directly because Qt
    // does not update currentTable() until an edit has ended.
    const char16_t before = characterAt(block.position() - 1).unicode();
    if (block.position() == 0 || before == 0xfdd0 || before == 0xfdd1)
        return;
    QTextCharFormat ending = textFormat({}, leaf, place(block));
    const QList<int> parents = path(block);
    if (std::ranges::any_of(parents,
                            [&](int id) { return adf::type(node(id)) == u"orderedList"; })) {
        // List numbers have equal widths, so they line up.
        QFont number = ending.font();
        number.setFeature("tnum", 1);
        ending.setFont(number, QTextCharFormat::FontPropertiesSpecifiedOnly);
    }
    QTextCursor(block).setBlockCharFormat(ending);
}

QJsonArray RichTextDocument::marks(const QTextCharFormat& format) const
{
    return QJsonDocument::fromJson(format.stringProperty(MarksProperty).toUtf8()).array();
}

RichTextDocument::Place RichTextDocument::place(const QTextBlock& block) const
{
    if (m_buildPlace)
        return *m_buildPlace;
    const QTextTable* table = QTextCursor(block).currentTable();
    if (!table)
        return Place::Text;
    const QTextFormat cell = table->cellAt(block.position()).format();
    return adf::type(node(cell.intProperty(CellProperty))) == u"tableHeader" ? Place::HeadingCell
                                                                             : Place::Cell;
}

QTextCharFormat RichTextDocument::textFormat(const QJsonArray& marks, const QJsonObject& leaf,
                                             Place place) const
{
    if (m_buildPlace)
        place = *m_buildPlace;
    const QString kind = adf::type(leaf);
    theme::TextStyle style = place == Place::Cell          ? theme::text::tableCell
                             : place == Place::HeadingCell ? theme::text::tableHeading
                                                           : m_style;
    if (kind == u"heading") {
        const int level = leaf["attrs"_L1].toObject()["level"_L1].toInt();
        style = level == 1   ? theme::text::listTitle
                : level == 2 ? theme::text::section
                             : theme::text::subsection;
    }
    bool isCode = kind == u"codeBlock";
    for (const QJsonValue& mark : marks) {
        const QString name = adf::type(mark.toObject());
        if (name == u"strong")
            style.weight = theme::boldWeight;
        isCode |= name == u"code";
    }
    QTextCharFormat format;
    format.setFont(isCode ? theme::codeFont() : theme::font(style));
    if (marks.isEmpty())
        return format;

    format.setProperty(MarksProperty,
                       QString::fromUtf8(QJsonDocument(marks).toJson(QJsonDocument::Compact)));
    for (const QJsonValue& value : marks) {
        const QJsonObject mark = value.toObject();
        const QJsonObject attrs = mark["attrs"_L1].toObject();
        const QString name = adf::type(mark);
        if (name == u"em") {
            format.setFontItalic(true);
        } else if (name == u"underline") {
            format.setFontUnderline(true);
        } else if (name == u"strike") {
            format.setFontStrikeOut(true);
        } else if (name == u"subsup") {
            format.setVerticalAlignment(attrs["type"_L1] == u"sub"_s
                                            ? QTextCharFormat::AlignSubScript
                                            : QTextCharFormat::AlignSuperScript);
        } else if (name == u"link") {
            format.setAnchor(true);
            format.setAnchorHref(attrs["href"_L1].toString());
            format.setFontUnderline(true);
        }
    }
    return format;
}

QTextCharFormat RichTextDocument::colors(const QTextCharFormat& format,
                                         const QTextBlock& block) const
{
    const theme::Colors& now = theme::colors();
    QTextCharFormat look;
    const QJsonObject original = leaf(block);
    if (adf::type(original) == u"heading") {
        const int level = original["attrs"_L1].toObject()["level"_L1].toInt();
        look.setForeground(level > 4 ? now.muted : now.text);
    } else if (place(block) == Place::HeadingCell) {
        look.setForeground(now.muted);
    }
    if (!format.hasProperty(MarksProperty))
        return look;
    for (const QJsonValue& value : marks(format)) {
        const QJsonObject mark = value.toObject();
        const QString name = adf::type(mark);
        const QColor chosen(mark["attrs"_L1].toObject()["color"_L1].toString());
        if (name == u"strong" && !look.hasProperty(QTextFormat::ForegroundBrush)) {
            look.setForeground(now.text);
        } else if (name == u"code") {
            look.setBackground(now.hover);
        } else if (name == u"textColor") {
            look.setForeground(theme::closest(chosen));
        } else if (name == u"backgroundColor") {
            look.setBackground(chosen);
            // Jira's highlight colours are light, so the text on them must stay dark.
            look.setForeground(theme::highlightedText());
        } else if (name == u"link") {
            look.setForeground(now.blue);
        }
    }
    return look;
}

QTextCharFormat RichTextDocument::objectFormat(const QJsonObject& node, ObjectType type)
{
    QTextCharFormat format;
    format.setFont(theme::font(m_style));
    format.setObjectType(type);
    if (type == InlineObject)
        format.setVerticalAlignment(QTextCharFormat::AlignMiddle);
    format.setProperty(ObjectProperty, addNode(node));
    format.setProperty(RichTextObjects::NodeProperty, node);
    format.setToolTip(type == LockedObject ? tr("Open in Jira to edit this") : QString());
    return format;
}

QJsonObject RichTextDocument::object(const QTextCharFormat& format) const
{
    const int id = format.intProperty(ObjectProperty);
    return id ? node(id) : QJsonObject();
}

// Reading a Jira document

QString RichTextDocument::lockReason(const QJsonObject& node) const
{
    const QString kind = adf::type(node);
    const QJsonArray children = adf::content(node);
    if (inlineLeaves.contains(kind) || kind == u"codeBlock") {
        const bool code = kind == u"codeBlock";
        for (const QJsonValue& value : children) {
            const QJsonObject child = value.toObject();
            if (code && (!isPlainText(child) || !child["marks"_L1].toArray().isEmpty()))
                return tr("The code block contains formatting");
            if (isPlainText(child) && hasReservedCharacter(child["text"_L1].toString(), code))
                return tr("It contains a character the editor cannot show");
        }
        return {};
    }
    if (kind == u"table") {
        qsizetype columns = -1;
        for (const QJsonValue& rowValue : children) {
            const QJsonArray cells = adf::content(rowValue.toObject());
            if (columns < 0)
                columns = cells.size();
            for (const QJsonValue& cellValue : cells) {
                const QJsonObject cell = cellValue.toObject();
                if (span(cell, "colspan"_L1) != 1 || span(cell, "rowspan"_L1) != 1)
                    return tr("The table has merged cells");
                if (adf::content(cell).isEmpty())
                    return tr("The table has a cell with no content");
                for (const QJsonValue& block : adf::content(cell)) {
                    if (adf::type(block.toObject()) == u"table")
                        return tr("The table has another table inside it");
                }
            }
            if (cells.size() != columns)
                return tr("The table rows have different lengths");
        }
        return columns > 0 ? QString() : tr("The table is empty");
    }
    if (containers.contains(kind))
        return children.isEmpty() ? tr("It has no content") : QString();
    if (kind == u"rule")
        return tr("A line has no text to edit");
    if (kind.startsWith(u"media"))
        return tr("Images and files are managed in Jira");
    return tr("The app does not edit this type yet");
}

void RichTextDocument::startBlock(QTextCursor& cursor, const Path& path, int leafId, bool& fresh)
{
    if (!fresh)
        cursor.insertBlock();
    fresh = false;
    setBlock(cursor.block(), path, leafId);
    setStartFormat(cursor.block(), node(leafId));
}

void RichTextDocument::build(QTextCursor& cursor, const QJsonArray& blocks, const Path& path,
                             bool& fresh)
{
    for (const QJsonValue& value : blocks) {
        const QJsonObject block = value.toObject();
        const QString kind = adf::type(block);
        const QString reason = lockReason(block);
        if (!reason.isEmpty()) {
            m_locked.append({adf::describe(block), reason});
            startBlock(cursor, path, 0, fresh);
            cursor.insertText(QString(QChar::ObjectReplacementCharacter),
                              objectFormat(block, LockedObject));
        } else if (kind == u"table") {
            buildTable(cursor, block, path, fresh);
        } else if (containers.contains(kind)) {
            build(cursor, adf::content(block), path + Path{addNode(block)}, fresh);
        } else {
            startBlock(cursor, path, addNode(block), fresh);
            insertInline(cursor, adf::content(block), block);
        }
    }
}

void RichTextDocument::insertInline(QTextCursor& cursor, const QJsonArray& nodes,
                                    const QJsonObject& leaf)
{
    const bool code = adf::type(leaf) == u"codeBlock";
    for (const QJsonValue& value : nodes) {
        const QJsonObject child = value.toObject();
        if (code) {
            QString words = adf::plainText(child);
            cursor.insertText(words.replace(u'\n', QChar::LineSeparator), textFormat({}, leaf));
        } else if (isPlainText(child)) {
            cursor.insertText(child["text"_L1].toString(),
                              textFormat(child["marks"_L1].toArray(), leaf));
        } else if (adf::type(child) == u"hardBreak") {
            QTextCharFormat format = textFormat({}, leaf);
            format.setProperty(ObjectProperty, addNode(child));
            cursor.insertText(QString(QChar::LineSeparator), format);
        } else {
            cursor.insertText(QString(QChar::ObjectReplacementCharacter),
                              objectFormat(child, InlineObject));
        }
    }
}

void RichTextDocument::buildTable(QTextCursor& cursor, const QJsonObject& table, const Path& path,
                                  bool& fresh)
{
    const QJsonArray rows = adf::content(table);
    const int columns = int(adf::content(rows.first().toObject()).size());

    QTextTableFormat format;
    format.setProperty(PathProperty, QVariant::fromValue(path));
    format.setProperty(TableProperty, addNode(table));
    // The editor draws the lines and the rounded corners, because Qt has no rounded tables.
    format.setBorder(0);
    format.setPadding(1);
    format.setCellSpacing(0);
    format.setTopMargin(theme::page::tableMargin +
                        (!fresh && hasTextLines(cursor.block()) ? lineShift() : 0));
    format.setWidth(QTextLength(QTextLength::PercentageLength, 100));
    format.setColumnWidthConstraints(columnWidths(rows, columns));

    QTextBlockFormat filler;
    filler.setProperty(FillerProperty, true);
    filler.setProperty(PathProperty, QVariant::fromValue(path));
    if (fresh)
        cursor.setBlockFormat(filler);
    QTextTable* made = cursor.insertTable(int(rows.size()), columns, format);
    for (int r = 0; r < rows.size(); ++r) {
        const QJsonObject row = rows[r].toObject();
        const int rowId = addNode(row);
        for (int c = 0; c < columns; ++c) {
            const QJsonObject cell = adf::content(row)[c].toObject();
            QTextTableCell place = made->cellAt(r, c);
            QTextTableCellFormat cellFormat;
            cellFormat.setProperty(RowProperty, rowId);
            cellFormat.setProperty(CellProperty, addNode(cell));
            setCellPadding(cellFormat, r == 0);
            place.setFormat(cellFormat);
            QTextCursor inside = place.firstCursorPosition();
            bool cellFresh = true;
            m_buildPlace = adf::type(cell) == u"tableHeader" ? Place::HeadingCell : Place::Cell;
            build(inside, adf::content(cell), {}, cellFresh);
            m_buildPlace.reset();
        }
    }

    cursor.setPosition(made->lastPosition() + 1);
    cursor.setBlockFormat(filler);
    fresh = true;
}

QList<QTextLength> RichTextDocument::columnWidths(const QJsonArray& rows, int columns) const
{
    // A long text can break into lines, so it does not need all of its width.
    constexpr qreal widest = 400;
    QList<qreal> needed(columns, 0);
    for (const QJsonValue& row : rows) {
        const QJsonArray cells = adf::content(row.toObject());
        for (int c = 0; c < columns; ++c) {
            const QJsonObject cell = cells[c].toObject();
            const theme::TextStyle& style = adf::type(cell) == u"tableHeader"
                                                ? theme::text::tableHeading
                                                : theme::text::tableCell;
            for (const QString& line : adf::plainText(cell).split(u'\n'))
                needed[c] = std::max(needed[c], std::min(widest, paint::width(line, style)));
        }
    }
    qreal all = 0;
    for (qreal& width : needed)
        all += width += 2 * theme::page::cellPaddingX;
    QList<QTextLength> shares;
    for (const qreal width : std::as_const(needed))
        shares.append(QTextLength(QTextLength::PercentageLength, 100 * width / all));
    return shares;
}

void RichTextDocument::insertBlocks(QTextCursor& cursor, const QJsonArray& blocks)
{
    const QTextBlock block = cursor.block();
    bool fresh = block.length() == 1;
    if (!fresh)
        cursor.movePosition(QTextCursor::EndOfBlock);
    const qsizetype alreadyLocked = m_locked.size();
    build(cursor, blocks, path(block), fresh);
    m_locked.resize(alreadyLocked);
}

bool RichTextDocument::addRow(QTextTable* table, int after)
{
    if (!table || after < 0 || after >= table->rows())
        return false;
    // A row of headings is usually alone, so a row added below it holds ordinary cells.
    bool allHeadings = true;
    for (int c = 0; c < table->columns(); ++c)
        allHeadings &=
            adf::type(node(table->cellAt(after, c).format().intProperty(CellProperty))) ==
            u"tableHeader";

    table->insertRows(after + 1, 1);
    const int rowId = addNode({{u"type"_s, u"tableRow"_s}});
    for (int c = 0; c < table->columns(); ++c) {
        QJsonObject cell = node(table->cellAt(after, c).format().intProperty(CellProperty));
        cell.remove("content"_L1);
        cell = adf::asNewNode(cell);
        if (allHeadings)
            cell["type"_L1] = u"tableCell"_s;
        QJsonObject attrs = cell.value("attrs"_L1).toObject();
        attrs.remove("background"_L1);
        if (cell.contains("attrs"_L1))
            cell["attrs"_L1] = attrs;

        QTextTableCellFormat format;
        format.setProperty(RowProperty, rowId);
        format.setProperty(CellProperty, addNode(cell));
        setCellPadding(format, false);
        QTextTableCell place = table->cellAt(after + 1, c);
        place.setFormat(format);
        QTextCursor inside = place.firstCursorPosition();
        setBlock(inside.block(), {}, 0);
    }
    refreshLooks();
    return true;
}

// Writing a Jira document

void RichTextDocument::appendBlock(QList<Entry>& list, const QTextBlock& block, Source source,
                                   const Range* range) const
{
    if (isFiller(block))
        return;
    // An empty last block has no characters, but the selection still reaches into it.
    const bool emptyEnd = range && block.length() == 1 && block.position() == range->to;
    if (range && !emptyEnd &&
        (block.position() + block.length() <= range->from || block.position() >= range->to))
        return;

    const Path ids = path(block);
    const QJsonObject original = leaf(block);
    const bool code = adf::type(original) == u"codeBlock";
    QJsonArray nodes;
    QString codeWords;
    bool hasLocked = false;
    bool clipped = false;

    for (auto it = block.begin(); !it.atEnd(); ++it) {
        const QTextFragment fragment = it.fragment();
        const QTextCharFormat format = fragment.charFormat();
        const QString words = fragment.text();
        QString run;
        const auto endRun = [&] {
            if (!run.isEmpty())
                nodes.append(adf::text(run, marks(format)));
            run.clear();
        };
        for (qsizetype i = 0; i < words.size(); ++i) {
            const int position = fragment.position() + int(i);
            if (range && (position < range->from || position >= range->to)) {
                clipped = true;
                continue;
            }
            const QChar c = words[i];
            const bool isObject = c == QChar::ObjectReplacementCharacter;
            if (isObject && format.objectType() == LockedObject) {
                endRun();
                if (!nodes.isEmpty())
                    list.append({ids, adf::withContent(emptyParagraph, nodes)});
                nodes = {};
                list.append({ids, object(format)});
                hasLocked = true;
            } else if (code) {
                codeWords += c == QChar::LineSeparator ? QString(u'\n')
                             : isObject                ? adf::plainText(object(format))
                                                       : QString(c);
            } else if (c == QChar::LineSeparator) {
                endRun();
                const QJsonObject line = object(format);
                nodes.append(adf::type(line) == u"hardBreak"
                                 ? line
                                 : QJsonObject{{u"type"_s, u"hardBreak"_s}});
            } else if (isObject) {
                endRun();
                if (const QJsonObject inside = object(format); !inside.isEmpty())
                    nodes.append(inside);
            } else {
                run += c;
            }
        }
        endRun();
    }

    if (hasLocked) {
        if (!nodes.isEmpty())
            list.append({ids, adf::withContent(emptyParagraph, nodes)});
        return;
    }
    if (code && !codeWords.isEmpty())
        nodes.append(adf::text(codeWords));
    nodes = adf::joinedText(nodes);
    const bool same = !clipped && nodes == adf::joinedText(adf::content(original));
    list.append({ids, same && source == Source::KeepOriginal ? original
                                                             : adf::withContent(original, nodes)});
}

QList<RichTextDocument::Entry> RichTextDocument::entries(QTextFrame::iterator from,
                                                         const QTextFrame::iterator& to,
                                                         Source source, const Range* range) const
{
    QList<Entry> list;
    for (; from != to; ++from) {
        if (auto* table = qobject_cast<QTextTable*>(from.currentFrame())) {
            if (range &&
                (table->lastPosition() < range->from || table->firstPosition() > range->to))
                continue;
            list.append({table->format().property(PathProperty).value<Path>(),
                         tableNode(table, source, QRect(0, 0, table->columns(), table->rows()))});
        } else if (from.currentBlock().isValid()) {
            appendBlock(list, from.currentBlock(), source, range);
        }
    }
    return list;
}

QJsonObject RichTextDocument::tableNode(QTextTable* table, Source source, const QRect& cells) const
{
    QJsonArray rows;
    QSet<int> usedRows;
    for (int r = cells.top(); r <= cells.bottom(); ++r) {
        QJsonArray rowCells;
        for (int c = cells.left(); c <= cells.right(); ++c) {
            const QTextTableCell place = table->cellAt(r, c);
            QJsonArray inside = tree(entries(place.begin(), place.end(), source), 0);
            if (inside.isEmpty())
                inside.append(emptyParagraph);
            rowCells.append(
                adf::withContent(node(place.format().intProperty(CellProperty)), inside));
        }
        const int rowId = table->cellAt(r, cells.left()).format().intProperty(RowProperty);
        rows.append(adf::withContent(node(rowId), rowCells));
    }
    return adf::withContent(node(table->format().intProperty(TableProperty)), rows);
}

QJsonArray RichTextDocument::tree(const QList<Entry>& list, qsizetype depth) const
{
    QJsonArray result;
    QSet<int> used;
    for (qsizetype i = 0; i < list.size();) {
        if (list[i].path.size() <= depth) {
            result.append(list[i++].node);
            continue;
        }
        const int id = list[i].path[depth];
        QList<Entry> inside;
        for (; i < list.size() && list[i].path.size() > depth && list[i].path[depth] == id; ++i)
            inside.append(list[i]);
        QJsonArray children = tree(inside, depth + 1);

        QJsonObject original = node(id);
        const QString childType = adf::type(children.first().toObject());
        const bool startsWithList = lists.contains(childType);
        const bool alwaysDid = lists.contains(adf::type(adf::content(original).first().toObject()));
        if (adf::type(original) == u"listItem" && startsWithList && !alwaysDid) {
            // The item's own text was deleted. Jira needs text before a nested list.
            if (!result.isEmpty() && adf::type(result.last().toObject()) == u"listItem") {
                QJsonObject previous = result.last().toObject();
                QJsonArray joined = adf::content(previous);
                for (const QJsonValue& child : std::as_const(children))
                    joined.append(child);
                result.replace(result.size() - 1, adf::withContent(previous, joined));
                continue;
            }
            children.prepend(emptyParagraph);
        }
        if (used.contains(id)) {
            original.remove("content"_L1);
            original = adf::asNewNode(original);
        }
        used.insert(id);
        result.append(adf::withContent(original, children));
    }
    return result;
}

QJsonArray RichTextDocument::selectedBlocks(const QTextCursor& cursor) const
{
    if (!cursor.hasSelection())
        return {};
    if (cursor.hasComplexSelection()) {
        int row = 0, rows = 0, column = 0, columns = 0;
        cursor.selectedTableCells(&row, &rows, &column, &columns);
        return {tableNode(cursor.currentTable(), Source::KeepOriginal,
                          QRect(column, row, columns, rows))};
    }

    const Range range{cursor.selectionStart(), cursor.selectionEnd()};
    QTextCursor start(cursor);
    start.setPosition(range.from);
    QTextCursor end(cursor);
    end.setPosition(range.to);
    QList<Entry> list;
    if (QTextTable* table = start.currentTable(); table && end.currentTable() == table) {
        const QTextTableCell cell = table->cellAt(start);
        list = entries(cell.begin(), cell.end(), Source::KeepOriginal, &range);
    } else {
        list = entries(rootFrame()->begin(), rootFrame()->end(), Source::KeepOriginal, &range);
    }
    if (list.isEmpty())
        return {};

    // Leave out containers that hold the whole selection, but keep a list around its items.
    qsizetype shared = list.first().path.size();
    for (const Entry& entry : std::as_const(list)) {
        qsizetype same = 0;
        while (same < std::min(shared, entry.path.size()) &&
               entry.path[same] == list.first().path[same])
            ++same;
        shared = same;
    }
    const QTextBlock first = findBlock(range.from);
    const QTextBlock last = findBlock(range.to);
    const bool wholeBlocks =
        range.from == first.position() && range.to == last.position() + last.length() - 1;
    const QString leafType = adf::type(list.first().node);
    const bool itemLeaf = leafType == u"taskItem" || leafType == u"decisionItem";
    if (list.size() == 1 && itemLeaf && !wholeBlocks)
        list.first().node = adf::withContent(emptyParagraph, adf::content(list.first().node));
    if (list.size() > 1 || (itemLeaf && wholeBlocks)) {
        const auto around = [this](int id) { return lists.contains(adf::type(node(id))); };
        if (shared > 0 && around(list.first().path[shared - 1]))
            --shared;
        // Keep a quote or panel when all of it is selected.
        while (wholeBlocks && shared > 0) {
            const int id = list.first().path[shared - 1];
            if (path(first.previous()).contains(id) || path(last.next()).contains(id))
                break;
            --shared;
        }
    }
    for (Entry& entry : list)
        entry.path = entry.path.sliced(shared);
    return tree(list, 0);
}

// Looks

QTextBlockFormat RichTextDocument::blockFormat(const QTextBlock& block) const
{
    const QTextBlockFormat now = block.blockFormat();
    QTextBlockFormat format;
    for (const int property : {int(PathProperty), int(LeafProperty), int(FillerProperty)}) {
        if (now.hasProperty(property))
            format.setProperty(property, now.property(property));
    }
    if (isFiller(block)) {
        if (m_isForReading)
            format.setLineHeight(0.01, QTextBlockFormat::FixedHeight);
        return format;
    }
    const bool isInCell = place(block) != Place::Text;
    if (!isInCell && !isLocked(block))
        format.setLineHeight(m_style.size * theme::paragraphLine, QTextBlockFormat::FixedHeight);
    const auto sameCell = [&](const QTextBlock& other) {
        const QTextTable* table = QTextCursor(block).currentTable();
        return table && other.isValid() && QTextCursor(other).currentTable() == table &&
               table->cellAt(other.position()) == table->cellAt(block.position());
    };
    format.setTopMargin(isInCell && !sameCell(block.previous()) ? 0 : m_margin);
    format.setBottomMargin(isInCell && !sameCell(block.next()) ? 0 : m_margin);

    int boxes = 0;
    int listDepth = 0;
    for (const int id : path(block)) {
        const QString kind = adf::type(node(id));
        boxes += kind == u"blockquote" || kind == u"panel";
        listDepth += lists.contains(kind);
        if (listDepth == 1 && lists.contains(kind)) {
            // A list has space around it, but not between its items.
            if (path(block.previous()).contains(id))
                format.setTopMargin(0);
            if (path(block.next()).contains(id))
                format.setBottomMargin(0);
        }
    }
    const QJsonObject original = leaf(block);
    const QString kind = adf::type(original);
    const bool code = kind == u"codeBlock";
    if (kind == u"heading") {
        format.setLineHeight(0, QTextBlockFormat::SingleHeight);
        format.setTopMargin(theme::page::headingMargin);
        format.setBottomMargin(0);
    }
    if (code) {
        format.setLineHeight(0, QTextBlockFormat::SingleHeight);
        format.setTopMargin(theme::page::boxPadding);
        format.setBottomMargin(theme::page::boxPadding);
        format.setNonBreakableLines(false);
    }
    format.setLeftMargin((boxes + code) * theme::page::boxPadding);
    format.setRightMargin((boxes + code) * theme::page::boxPadding);
    format.setIndent(listDepth);

    if (!isInCell) {
        const qreal shift = lineShift();
        const bool here = hasTextLines(block);
        if (here && !hasTextLines(block.previous()))
            format.setTopMargin(format.topMargin() - shift);
        else if (!here && hasTextLines(block.previous()))
            format.setTopMargin(format.topMargin() + shift);
        if (!here && format.bottomMargin() > shift && hasTextLines(block.next()))
            format.setBottomMargin(format.bottomMargin() - shift);
    }

    for (const QJsonValue& value : original["marks"_L1].toArray()) {
        const QJsonObject mark = value.toObject();
        const QJsonObject attrs = mark["attrs"_L1].toObject();
        if (adf::type(mark) == u"alignment")
            format.setAlignment(attrs["align"_L1] == u"center"_s ? Qt::AlignHCenter
                                                                 : Qt::AlignRight);
        else if (adf::type(mark) == u"indentation")
            format.setIndent(listDepth + attrs["level"_L1].toInt());
    }
    if (kind == u"taskItem")
        format.setMarker(original["attrs"_L1].toObject()["state"_L1] == u"DONE"_s
                             ? QTextBlockFormat::MarkerType::Checked
                             : QTextBlockFormat::MarkerType::Unchecked);
    return format;
}

void RichTextDocument::refreshLooks()
{
    QTextCursor edit(this);
    bool changing = false;
    const auto change = [&] {
        if (!changing)
            edit.joinPreviousEditBlock();
        changing = true;
    };

    QHash<int, QTextList*> known;
    QSet<int> seenItems;
    for (QTextBlock block = begin(); block.isValid(); block = block.next()) {
        QTextBlockFormat wanted = blockFormat(block);

        // The first block of an item carries its marker. Later ones are only indented.
        int listId = 0;
        bool first = false;
        for (const int id : path(block)) {
            const QString kind = adf::type(node(id));
            if (lists.contains(kind)) {
                listId = id;
                first = kind == u"taskList" || kind == u"decisionList";
            } else if (kind == u"listItem") {
                first = !seenItems.contains(id);
                seenItems.insert(id);
            }
        }
        const bool marked = listId && first && !isFiller(block);
        if (marked)
            wanted.setIndent(0);

        QTextList* list = block.textList();
        const int listNow = list ? list->format().intProperty(ListProperty) : 0;
        QTextBlockFormat now = block.blockFormat();
        now.clearProperty(QTextFormat::ObjectIndex);
        const bool wrongList =
            marked ? listNow != listId || (known.contains(listId) && known[listId] != list)
                   : list != nullptr;
        if (now != wanted || wrongList) {
            change();
            edit.setPosition(block.position());
            if (list && !wrongList)
                wanted.setObjectIndex(block.blockFormat().objectIndex());
            edit.setBlockFormat(wanted);
            if (marked && wrongList) {
                if (known.contains(listId)) {
                    known[listId]->add(block);
                } else {
                    const QJsonObject original = node(listId);
                    int depth = 0;
                    for (const int id : path(block))
                        depth += lists.contains(adf::type(node(id)));
                    QTextListFormat format;
                    format.setProperty(ListProperty, listId);
                    format.setIndent(depth);
                    format.setStyle(adf::type(original) == u"orderedList"
                                        ? QTextListFormat::ListDecimal
                                    : depth == 1 ? QTextListFormat::ListDisc
                                                 : QTextListFormat::ListCircle);
                    // The space moves the number away from the text, to where browsers put it.
                    format.setNumberSuffix(u". "_s);
                    format.setStart(original["attrs"_L1].toObject()["order"_L1].toInt(1));
                    known[listId] = edit.createList(format);
                }
            }
        }
        if (marked)
            known[listId] = block.textList();
    }
    if (changing)
        edit.endEditBlock();
}
