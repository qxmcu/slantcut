#include "ui/rich_text_editor.h"

#include "core/adf_document.h"
#include "ui/theme.h"

#include <QAbstractTextDocumentLayout>
#include <QInputMethodEvent>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QMimeData>
#include <QPainter>
#include <QScrollBar>
#include <QTextBlock>
#include <QTextTable>

using namespace Qt::StringLiterals;

namespace
{
const QString clipboardType = u"application/x-slantcut-adf+json"_s;

bool isItemLeaf(const QString& type)
{
    return type == u"taskItem" || type == u"decisionItem";
}

QJsonObject paragraph()
{
    return {{u"type"_s, u"paragraph"_s}};
}
} // namespace

RichTextEditor::RichTextEditor(QWidget* parent)
    : QTextEdit(parent), m_document(new RichTextDocument(this))
{
    setDocument(m_document);
    setFrameShape(QFrame::NoFrame);
    setAccessibleName(tr("Rich text"));
    // Tab belongs to lists and tables here. Ctrl+Tab still leaves the editor.
    setTabChangesFocus(false);
    QPalette colors = palette();
    colors.setColor(QPalette::Base, theme::colors().pane);
    colors.setColor(QPalette::Text, theme::colors().text);
    setPalette(colors);
}

bool RichTextEditor::setContent(const QJsonObject& document)
{
    m_original = document;
    const bool safe = m_document->load(document);
    m_safe = safe;
    setReadOnly(!safe);
    moveCursor(QTextCursor::Start);
    return safe;
}

QJsonObject RichTextEditor::content() const
{
    // When the text could not be shown safely, the original is the only correct answer.
    return m_safe ? m_document->save() : m_original;
}

bool RichTextEditor::isEdited() const
{
    return content() != m_original;
}

template <typename Change> void RichTextEditor::edit(Change change)
{
    if (isReadOnly())
        return;
    QTextCursor cursor = textCursor();
    cursor.beginEditBlock();
    change(cursor);
    cursor.endEditBlock();
    m_document->refreshLooks();
    setTextCursor(cursor);
    ensureCursorVisible();
}

int RichTextEditor::copyOf(int nodeId)
{
    QJsonObject node = m_document->node(nodeId);
    node.remove("content"_L1);
    return m_document->addNode(adf::asNewNode(node));
}

// The place of the closest list item in a block's path, or -1.
qsizetype RichTextEditor::itemDepth(const QTextBlock& block) const
{
    const RichTextDocument::Path path = m_document->path(block);
    for (qsizetype i = path.size() - 1; i >= 0; --i) {
        if (adf::type(m_document->node(path[i])) == u"listItem")
            return i;
    }
    return -1;
}

bool RichTextEditor::startsItem(const QTextBlock& block) const
{
    const qsizetype depth = itemDepth(block);
    if (depth < 0)
        return false;
    const RichTextDocument::Path before = m_document->path(block.previous());
    return before.value(depth) != m_document->path(block)[depth];
}

QList<QTextBlock> RichTextEditor::selectedBlocks() const
{
    const QTextCursor cursor = textCursor();
    QList<QTextBlock> blocks;
    const QTextBlock last = m_document->findBlock(cursor.selectionEnd());
    for (QTextBlock b = m_document->findBlock(cursor.selectionStart()); b.isValid(); b = b.next()) {
        if (!m_document->isLocked(b) && !(m_document->isFiller(b) && b != last))
            blocks.append(b);
        if (b == last)
            break;
    }
    return blocks;
}

void RichTextEditor::replaceInPaths(const QTextBlock& from, qsizetype depth, int oldId, int newId)
{
    for (QTextBlock b = from; b.isValid(); b = b.next()) {
        RichTextDocument::Path path = m_document->path(b);
        if (path.value(depth) != oldId)
            break;
        path[depth] = newId;
        m_document->setBlock(b, path, m_document->leafId(b));
    }
}

// Typing

void RichTextEditor::prepareToType()
{
    QTextCursor cursor = textCursor();
    if (cursor.hasSelection())
        edit([this](QTextCursor& c) { removeSelection(c); });
    cursor = textCursor();
    const QTextBlock block = cursor.block();

    if (m_document->isLocked(block)) {
        // Typing next to a locked block starts a new paragraph instead of changing the block.
        edit([this](QTextCursor& c) { splitBlock(c); });
        cursor = textCursor();
        if (m_document->isLocked(cursor.block()))
            cursor.movePosition(QTextCursor::PreviousBlock);
        setTextCursor(cursor);
    }

    QTextCharFormat format = cursor.charFormat();
    QJsonArray marks = m_document->marks(format);
    const bool afterObject = !m_document->object(format).isEmpty();
    if (afterObject)
        marks = {};
    // Text typed after a link is not part of the link, the same as in Jira.
    QTextCursor next(cursor);
    const bool atEnd = !next.movePosition(QTextCursor::NextCharacter) || cursor.atBlockEnd();
    const bool linkContinues =
        !atEnd && next.charFormat().anchorHref() == format.anchorHref() && !cursor.atBlockStart();
    if (format.isAnchor() && !linkContinues) {
        for (qsizetype i = marks.size() - 1; i >= 0; --i) {
            if (adf::type(marks[i].toObject()) == u"link")
                marks.removeAt(i);
        }
    }
    setCurrentCharFormat(m_document->textFormat(marks, m_document->leaf(cursor.block())));
}

void RichTextEditor::keyPressEvent(QKeyEvent* event)
{
    if (isReadOnly()) {
        QTextEdit::keyPressEvent(event);
        return;
    }
    const auto is = [event](QKeySequence::StandardKey key) { return event->matches(key); };
    const bool enter = event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter;
    const bool plainTab = event->key() == Qt::Key_Tab && event->modifiers() == Qt::NoModifier;
    const bool backTab = event->key() == Qt::Key_Backtab;
    QTextTable* table = textCursor().currentTable();
    const bool inItem = itemDepth(textCursor().block()) >= 0;

    if (is(QKeySequence::Bold)) {
        toggleMark(u"strong"_s);
    } else if (is(QKeySequence::Italic)) {
        toggleMark(u"em"_s);
    } else if (is(QKeySequence::Underline)) {
        toggleMark(u"underline"_s);
    } else if (is(QKeySequence::Cut)) {
        copy();
        edit([this](QTextCursor& c) { removeSelection(c); });
    } else if (is(QKeySequence::InsertLineSeparator)) {
        prepareToType();
        edit([this](QTextCursor& c) {
            c.insertText(QString(QChar::LineSeparator),
                         m_document->textFormat({}, m_document->leaf(c.block())));
        });
    } else if (enter && !(event->modifiers() & (Qt::ControlModifier | Qt::MetaModifier))) {
        edit([this](QTextCursor& c) {
            removeSelection(c);
            splitBlock(c);
        });
    } else if (plainTab && inItem) {
        indentItem();
    } else if (backTab && inItem) {
        outdentItem();
    } else if ((plainTab || backTab) && table) {
        QTextCursor cursor = textCursor();
        cursor.clearSelection();
        if (plainTab && !cursor.movePosition(QTextCursor::NextCell)) {
            addRowBelow();
            return;
        }
        if (backTab)
            cursor.movePosition(QTextCursor::PreviousCell);
        setTextCursor(cursor);
    } else if (event->key() == Qt::Key_Backspace || is(QKeySequence::DeleteStartOfWord)) {
        bool done = false;
        if (textCursor().hasSelection() || textCursor().atBlockStart() ||
            m_document->isLocked(textCursor().block()))
            edit([&](QTextCursor& c) { done = eraseBackward(c); });
        if (!done)
            QTextEdit::keyPressEvent(event);
    } else if (event->key() == Qt::Key_Delete || is(QKeySequence::DeleteEndOfWord)) {
        bool done = false;
        if (textCursor().hasSelection() || textCursor().atBlockEnd() ||
            m_document->isLocked(textCursor().block()))
            edit([&](QTextCursor& c) { done = eraseForward(c); });
        if (!done)
            QTextEdit::keyPressEvent(event);
    } else {
        const QString text = event->text();
        const bool command = event->modifiers() & (Qt::ControlModifier | Qt::MetaModifier) &&
                             !(event->modifiers() & Qt::AltModifier);
        if (!text.isEmpty() && (text[0].isPrint() || text[0] == u'\t') && !command)
            prepareToType();
        QTextEdit::keyPressEvent(event);
    }
}

void RichTextEditor::inputMethodEvent(QInputMethodEvent* event)
{
    if (!isReadOnly() && (!event->commitString().isEmpty() || !event->preeditString().isEmpty()))
        prepareToType();
    QTextEdit::inputMethodEvent(event);
}

void RichTextEditor::mousePressEvent(QMouseEvent* event)
{
    // Only a click on the tick box itself changes a task.
    const QTextBlock block = cursorForPosition(event->position().toPoint()).block();
    const QJsonObject leaf = m_document->leaf(block);
    if (!isReadOnly() && event->button() == Qt::LeftButton && adf::type(leaf) == u"taskItem") {
        const qreal left = cursorRect(QTextCursor(block)).left();
        const qreal x = event->position().x();
        if (x < left && x > left - theme::space24) {
            QJsonObject changed = leaf;
            QJsonObject attrs = leaf["attrs"_L1].toObject();
            attrs["state"_L1] = attrs["state"_L1] == u"DONE"_s ? u"TODO"_s : u"DONE"_s;
            changed["attrs"_L1] = attrs;
            edit([&](QTextCursor&) { changeLeaf(block, changed); });
            return;
        }
    }
    QTextEdit::mousePressEvent(event);
}

// Deleting

void RichTextEditor::makePlain(const QTextBlock& block, int from)
{
    QTextCursor cursor(block);
    cursor.setPosition(from);
    cursor.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
    QString words;
    for (auto it = block.begin(); !it.atEnd(); ++it) {
        const QTextFragment fragment = it.fragment();
        const QJsonObject object = m_document->object(fragment.charFormat());
        for (qsizetype i = 0; i < fragment.text().size(); ++i) {
            if (fragment.position() + i < from)
                continue;
            const QChar c = fragment.text()[i];
            words += c == QChar::ObjectReplacementCharacter ? adf::plainText(object) : QString(c);
        }
    }
    cursor.insertText(words, m_document->textFormat({}, m_document->leaf(block)));
}

void RichTextEditor::removeSelection(QTextCursor& cursor)
{
    if (!cursor.hasSelection())
        return;
    int from = cursor.selectionStart();
    int to = cursor.selectionEnd();
    const QTextBlock first = m_document->findBlock(from);
    const QTextBlock last = m_document->findBlock(to);
    if (cursor.hasComplexSelection() || first == last) {
        cursor.removeSelectedText();
        return;
    }

    // Keep the break beside a locked block that is not selected, so text never joins it.
    if (m_document->isLocked(last) && to == last.position())
        --to;
    if (m_document->isLocked(first) && from > first.position())
        ++from;
    if (from >= to) {
        cursor.setPosition(from);
        return;
    }
    const bool firstGoes =
        (m_document->isLocked(first) || m_document->isFiller(first)) && from == first.position();
    const QTextBlock keep = firstGoes ? last : first;
    const RichTextDocument::Path path = m_document->path(keep);
    const int leafId = m_document->leafId(keep);
    const bool keepIsFiller = m_document->isFiller(keep);
    const bool toCode = adf::type(m_document->node(leafId)) == u"codeBlock" &&
                        adf::type(m_document->leaf(last)) != u"codeBlock";
    const bool lastStaysLocked = m_document->isLocked(last) && to > last.position();

    cursor.setPosition(from);
    cursor.setPosition(to, QTextCursor::KeepAnchor);
    cursor.removeSelectedText();
    const QTextBlock joined = cursor.block();
    if (!keepIsFiller && !m_document->isLocked(joined)) {
        m_document->setBlock(joined, path, lastStaysLocked && firstGoes ? 0 : leafId);
        const int position = cursor.position();
        if (toCode)
            makePlain(joined, position);
        else
            setTextFormats(joined, m_document->leaf(joined));
        cursor.setPosition(position);
    }
}

void RichTextEditor::joinWithNext(QTextCursor& cursor, const QTextBlock& block)
{
    const int end = block.position() + block.length() - 1;
    cursor.setPosition(end);
    cursor.setPosition(end + 1, QTextCursor::KeepAnchor);
    removeSelection(cursor);
}

bool RichTextEditor::eraseBackward(QTextCursor& cursor)
{
    if (cursor.hasSelection()) {
        removeSelection(cursor);
        return true;
    }
    const QTextBlock block = cursor.block();
    if (m_document->isLocked(block)) {
        if (cursor.atBlockStart())
            return true;
        // The first press selects the block, so it is never deleted by surprise.
        cursor.setPosition(block.position());
        cursor.setPosition(block.position() + 1, QTextCursor::KeepAnchor);
        return true;
    }
    if (!cursor.atBlockStart())
        return false;

    const RichTextDocument::Path path = m_document->path(block);
    const QString leafType = adf::type(m_document->leaf(block));
    if (startsItem(block) || (isItemLeaf(leafType) && !path.isEmpty())) {
        if (liftItem(block))
            return true;
    } else if (!path.isEmpty() && itemDepth(block) < 0 &&
               !m_document->path(block.previous()).contains(path.last())) {
        // The start of a quote or panel.
        m_document->setBlock(block, path.first(path.size() - 1), m_document->leafId(block));
        return true;
    }

    const QTextBlock previous = block.previous();
    if (!previous.isValid() || QTextCursor(previous).currentTable() != cursor.currentTable() ||
        (cursor.currentTable() && cursor.currentTable()->cellAt(previous.position()) !=
                                      cursor.currentTable()->cellAt(block.position())))
        return true;
    if (m_document->isLocked(previous)) {
        if (block.length() == 1) {
            joinWithNext(cursor, previous);
            return true;
        }
        cursor.setPosition(previous.position());
        cursor.setPosition(previous.position() + 1, QTextCursor::KeepAnchor);
        return true;
    }
    joinWithNext(cursor, previous);
    return true;
}

bool RichTextEditor::eraseForward(QTextCursor& cursor)
{
    if (cursor.hasSelection()) {
        removeSelection(cursor);
        return true;
    }
    const QTextBlock block = cursor.block();
    if (m_document->isLocked(block)) {
        if (cursor.atBlockStart()) {
            cursor.setPosition(block.position());
            cursor.setPosition(block.position() + 1, QTextCursor::KeepAnchor);
        }
        return true;
    }
    if (!cursor.atBlockEnd())
        return false;
    const QTextBlock next = block.next();
    if (!next.isValid() || QTextCursor(next).currentTable() != cursor.currentTable() ||
        (cursor.currentTable() && cursor.currentTable()->cellAt(next.position()) !=
                                      cursor.currentTable()->cellAt(block.position())))
        return true;
    if (m_document->isLocked(next) && block.length() > 1) {
        cursor.setPosition(next.position());
        cursor.setPosition(next.position() + 1, QTextCursor::KeepAnchor);
        return true;
    }
    if (m_document->isLocked(next)) {
        cursor.setPosition(block.position());
        cursor.setPosition(next.position(), QTextCursor::KeepAnchor);
        const RichTextDocument::Path path = m_document->path(next);
        cursor.removeSelectedText();
        m_document->setBlock(cursor.block(), path, 0);
        return true;
    }
    joinWithNext(cursor, block);
    return true;
}

// New blocks and lists

void RichTextEditor::splitBlock(QTextCursor& cursor)
{
    QTextBlock block = cursor.block();
    const RichTextDocument::Path path = m_document->path(block);
    const int leafId = m_document->leafId(block);
    const QJsonObject leaf = m_document->leaf(block);
    const QString kind = adf::type(leaf);
    const bool empty = block.length() == 1;

    if (m_document->isLocked(block)) {
        const bool before = cursor.atBlockStart();
        cursor.insertBlock();
        if (before)
            cursor.movePosition(QTextCursor::PreviousBlock);
        // Inside a list item a loose paragraph is allowed, so the path can stay.
        m_document->setBlock(cursor.block(), path, 0);
        m_document->setStartFormat(cursor.block(), paragraph());
        return;
    }

    if (kind == u"codeBlock") {
        const QString words = block.text();
        if (cursor.atBlockEnd() && words.endsWith(QChar::LineSeparator)) {
            // Enter on an empty last line leaves the code block.
            cursor.deletePreviousChar();
            cursor.insertBlock();
            m_document->setBlock(cursor.block(), path, 0);
            setTextFormats(cursor.block(), paragraph());
        } else {
            cursor.insertText(QString(QChar::LineSeparator), m_document->textFormat({}, leaf));
        }
        return;
    }

    const qsizetype item = itemDepth(block);
    if (empty && isItemLeaf(kind) && !path.isEmpty()) {
        m_document->setBlock(block, path.first(path.size() - 1), 0);
        setTextFormats(block, paragraph());
        return;
    }
    if (empty && startsItem(block) && liftItem(block))
        return;
    if (empty && item < 0 && !path.isEmpty()) {
        // A second Enter leaves a quote or panel. What follows inside it becomes its own quote.
        m_document->setBlock(block, path.first(path.size() - 1), 0);
        return;
    }

    const bool atEnd = cursor.atBlockEnd();
    cursor.insertBlock();
    block = cursor.block();
    const int newLeaf = kind == u"heading" && atEnd ? 0 : leafId ? copyOf(leafId) : 0;
    m_document->setBlock(block, path, newLeaf);
    if (item >= 0) {
        // Everything after the split moves to the new item, including nested lists.
        replaceInPaths(block, item, path[item], copyOf(path[item]));
    }
    setTextFormats(block, m_document->leaf(block));
    cursor.setPosition(block.position());
}

// Moves a list item one level out. Returns false when it is not in a list.
bool RichTextEditor::liftItem(const QTextBlock& block)
{
    RichTextDocument::Path path = m_document->path(block);
    const QString leafType = adf::type(m_document->leaf(block));
    if (isItemLeaf(leafType)) {
        if (path.isEmpty())
            return false;
        path.removeLast();
        const bool nested =
            !path.isEmpty() && adf::type(m_document->node(path.last())) == u"taskList";
        m_document->setBlock(block, path, nested ? m_document->leafId(block) : 0);
        setTextFormats(block, m_document->leaf(block));
        return true;
    }

    const qsizetype item = itemDepth(block);
    if (item < 1)
        return false;
    const int listId = path[item - 1];
    const int itemId = path[item];
    const bool nested = item >= 3 && adf::type(m_document->node(path[item - 2])) == u"listItem";
    const int parentItem = nested ? path[item - 2] : 0;

    // The item and everything inside it move out together.
    QTextBlock b = block;
    for (; b.isValid() && m_document->path(b).value(item) == itemId; b = b.next()) {
        RichTextDocument::Path moved = m_document->path(b);
        if (nested) {
            moved.remove(item - 2, 2);
        } else {
            moved.remove(item - 1, 2);
        }
        m_document->setBlock(b, moved, m_document->leafId(b));
    }
    // Later items of the same list stay nested, now under the item that moved out.
    if (nested && b.isValid() && m_document->path(b).value(item - 1) == listId)
        replaceInPaths(b, item - 2, parentItem, itemId);
    return true;
}

void RichTextEditor::indentItem()
{
    edit([this](QTextCursor& cursor) {
        const QTextBlock block = cursor.block();
        const RichTextDocument::Path path = m_document->path(block);
        const qsizetype item = itemDepth(block);
        if (item < 1)
            return;
        const int itemId = path[item];

        // The item above becomes the parent. The first item of a list has none.
        QTextBlock above = block.previous();
        while (above.isValid() && m_document->path(above).value(item) == itemId)
            above = above.previous();
        const RichTextDocument::Path abovePath = m_document->path(above);
        if (!above.isValid() || abovePath.value(item - 1) != path[item - 1] ||
            abovePath.size() <= item)
            return;
        const int parent = abovePath[item];
        const QString listType = adf::type(m_document->node(path[item - 1]));
        int nestedList = abovePath.value(item + 1);
        if (!nestedList || adf::type(m_document->node(nestedList)) != listType)
            nestedList = m_document->addNode({{u"type"_s, listType}});

        QTextBlock first = block;
        while (m_document->path(first.previous()).value(item) == itemId)
            first = first.previous();
        for (QTextBlock b = first; b.isValid() && m_document->path(b).value(item) == itemId;
             b = b.next()) {
            RichTextDocument::Path moved = m_document->path(b);
            moved.insert(item, nestedList);
            moved.insert(item, parent);
            m_document->setBlock(b, moved, m_document->leafId(b));
        }
    });
}

void RichTextEditor::outdentItem()
{
    edit([this](QTextCursor& cursor) {
        QTextBlock block = cursor.block();
        while (itemDepth(block) >= 0 && !startsItem(block))
            block = block.previous();
        if (itemDepth(block) >= 3)
            liftItem(block);
    });
}

void RichTextEditor::toggleList(const QString& type)
{
    const QList<QTextBlock> blocks = selectedBlocks();
    edit([&](QTextCursor&) {
        bool allInList = !blocks.isEmpty();
        for (const QTextBlock& b : blocks) {
            const qsizetype item = itemDepth(b);
            allInList &=
                item >= 1 && adf::type(m_document->node(m_document->path(b)[item - 1])) == type;
        }
        int newList = 0;
        QHash<int, int> changedLists;
        for (const QTextBlock& b : blocks) {
            RichTextDocument::Path path = m_document->path(b);
            const qsizetype item = itemDepth(b);
            const QString kind = adf::type(m_document->leaf(b));
            if (allInList) {
                if (startsItem(b))
                    liftItem(b);
            } else if (item >= 1) {
                const int old = path[item - 1];
                if (adf::type(m_document->node(old)) == type || changedLists.contains(old))
                    continue;
                changedLists[old] = m_document->addNode({{u"type"_s, type}});
                QTextBlock start = b;
                while (m_document->path(start.previous()).value(item - 1) == old)
                    start = start.previous();
                replaceInPaths(start, item - 1, old, changedLists[old]);
            } else if ((kind == u"paragraph" || kind == u"heading") &&
                       adf::fits(m_document->container(b), type)) {
                if (!newList)
                    newList = m_document->addNode({{u"type"_s, type}});
                path += {newList, m_document->addNode({{u"type"_s, u"listItem"_s}})};
                moveInto(b, path, kind == u"paragraph" ? m_document->leafId(b) : 0);
                setTextFormats(b, m_document->leaf(b));
            }
        }
    });
}

void RichTextEditor::toggleQuote()
{
    const QList<QTextBlock> blocks = selectedBlocks();
    edit([&](QTextCursor&) {
        int quote = 0;
        for (const QTextBlock& b : blocks) {
            RichTextDocument::Path path = m_document->path(b);
            qsizetype existing = -1;
            for (qsizetype i = 0; i < path.size(); ++i) {
                if (adf::type(m_document->node(path[i])) == u"blockquote")
                    existing = i;
            }
            if (existing >= 0) {
                path.removeAt(existing);
                m_document->setBlock(b, path, m_document->leafId(b));
            } else if (path.isEmpty() && adf::fits(m_document->container(b), u"blockquote"_s)) {
                if (!quote)
                    quote = m_document->addNode({{u"type"_s, u"blockquote"_s}});
                const bool allowed = adf::fits(u"blockquote"_s, adf::type(m_document->leaf(b)));
                moveInto(b, {quote}, allowed ? m_document->leafId(b) : 0);
                setTextFormats(b, m_document->leaf(b));
            }
        }
    });
}

void RichTextEditor::toggleCodeBlock()
{
    edit([this](QTextCursor& cursor) {
        const QTextBlock block = cursor.block();
        if (m_document->isLocked(block))
            return;
        const int offset = cursor.positionInBlock();
        const QString kind = adf::type(m_document->leaf(block));
        if (kind == u"codeBlock") {
            changeLeaf(block, paragraph());
        } else if (kind == u"paragraph" || kind == u"heading") {
            m_document->setBlock(block, m_document->path(block),
                                 m_document->addNode({{u"type"_s, u"codeBlock"_s}}));
            makePlain(block, block.position());
        }
        cursor.setPosition(block.position() + std::min(offset, block.length() - 1));
    });
}

// Formatting

void RichTextEditor::setTextFormats(const QTextBlock& block, const QJsonObject& leaf)
{
    struct Run {
        int from;
        int length;
        QTextCharFormat format;
    };
    QList<Run> runs;
    for (auto it = block.begin(); !it.atEnd(); ++it) {
        const QTextFragment fragment = it.fragment();
        // Mentions, line breaks and other objects keep their own format.
        if (m_document->object(fragment.charFormat()).isEmpty())
            runs.append({fragment.position(), fragment.length(),
                         m_document->textFormat(m_document->marks(fragment.charFormat()), leaf)});
    }
    QTextCursor cursor(block);
    for (const Run& run : std::as_const(runs)) {
        cursor.setPosition(run.from);
        cursor.setPosition(run.from + run.length, QTextCursor::KeepAnchor);
        cursor.setCharFormat(run.format);
    }
    m_document->setStartFormat(block, leaf);
}

void RichTextEditor::moveInto(const QTextBlock& block, const RichTextDocument::Path& path,
                              int leafId)
{
    const QJsonObject leaf = m_document->node(leafId);
    const QJsonObject allowed = adf::withoutLayoutMarks(leaf);
    m_document->setBlock(block, path, allowed == leaf ? leafId : m_document->addNode(allowed));
}

void RichTextEditor::changeLeaf(const QTextBlock& block, const QJsonObject& leaf)
{
    m_document->setBlock(block, m_document->path(block), m_document->addNode(leaf));
    setTextFormats(block, leaf);
}

void RichTextEditor::toggleMark(const QString& type)
{
    if (isReadOnly())
        return;
    const QJsonObject mark{{u"type"_s, type}};
    const auto without = [](QJsonArray marks, const QString& name) {
        for (qsizetype i = marks.size() - 1; i >= 0; --i) {
            if (adf::type(marks[i].toObject()) == name)
                marks.removeAt(i);
        }
        return marks;
    };
    const auto has = [&](const QTextCharFormat& format) {
        const QJsonArray marks = m_document->marks(format);
        return without(marks, type) != marks;
    };
    const auto changed = [&](const QTextCharFormat& format, bool add, const QTextBlock& block) {
        QJsonArray marks = without(m_document->marks(format), type);
        if (add)
            marks.append(mark);
        return m_document->textFormat(marks, m_document->leaf(block));
    };

    const QTextCursor selection = textCursor();
    if (!selection.hasSelection()) {
        if (adf::type(m_document->leaf(selection.block())) != u"codeBlock")
            setCurrentCharFormat(
                changed(selection.charFormat(), !has(selection.charFormat()), selection.block()));
        return;
    }

    struct Run {
        int from;
        int to;
        QTextCharFormat format;
        QTextBlock block;
    };
    QList<Run> runs;
    bool all = true;
    for (const QTextBlock& block : selectedBlocks()) {
        if (adf::type(m_document->leaf(block)) == u"codeBlock")
            continue;
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const QTextFragment fragment = it.fragment();
            const int from = std::max(fragment.position(), selection.selectionStart());
            const int to =
                std::min(fragment.position() + fragment.length(), selection.selectionEnd());
            if (from >= to || !m_document->object(fragment.charFormat()).isEmpty())
                continue;
            runs.append({from, to, fragment.charFormat(), block});
            all &= has(fragment.charFormat());
        }
    }
    edit([&](QTextCursor&) {
        QTextCursor part(m_document);
        for (const Run& run : std::as_const(runs)) {
            part.setPosition(run.from);
            part.setPosition(run.to, QTextCursor::KeepAnchor);
            part.setCharFormat(changed(run.format, !all, run.block));
        }
    });
}

void RichTextEditor::setLink(const QString& address)
{
    QTextCursor selection = textCursor();
    if (!selection.hasSelection())
        return;
    const QList<QTextBlock> blocks = selectedBlocks();
    edit([&](QTextCursor&) {
        struct Run {
            int from;
            int to;
            QTextCharFormat format;
        };
        QList<Run> runs;
        for (const QTextBlock& block : blocks) {
            if (adf::type(m_document->leaf(block)) == u"codeBlock")
                continue;
            for (auto it = block.begin(); !it.atEnd(); ++it) {
                const QTextFragment fragment = it.fragment();
                const int from = std::max(fragment.position(), selection.selectionStart());
                const int to =
                    std::min(fragment.position() + fragment.length(), selection.selectionEnd());
                if (from >= to || !m_document->object(fragment.charFormat()).isEmpty())
                    continue;
                QJsonArray marks;
                for (const QJsonValue& mark : m_document->marks(fragment.charFormat())) {
                    if (adf::type(mark.toObject()) != u"link")
                        marks.append(mark);
                }
                if (!address.isEmpty())
                    marks.append(QJsonObject{{u"type"_s, u"link"_s},
                                             {u"attrs"_s, QJsonObject{{u"href"_s, address}}}});
                runs.append({from, to, m_document->textFormat(marks, m_document->leaf(block))});
            }
        }
        QTextCursor part(m_document);
        for (const Run& run : std::as_const(runs)) {
            part.setPosition(run.from);
            part.setPosition(run.to, QTextCursor::KeepAnchor);
            part.setCharFormat(run.format);
        }
    });
}

void RichTextEditor::setHeading(int level)
{
    const QList<QTextBlock> blocks = selectedBlocks();
    edit([&](QTextCursor&) {
        for (const QTextBlock& block : blocks) {
            const QString kind = adf::type(m_document->leaf(block));
            if (kind != u"paragraph" && kind != u"heading")
                continue;
            if (level > 0 && !adf::fits(m_document->container(block), u"heading"_s))
                continue;
            changeLeaf(block, level == 0
                                  ? paragraph()
                                  : QJsonObject{{u"type"_s, u"heading"_s},
                                                {u"attrs"_s, QJsonObject{{u"level"_s, level}}}});
        }
    });
}

void RichTextEditor::insertMention(const QString& accountId, const QString& name)
{
    prepareToType();
    edit([&](QTextCursor& cursor) {
        const QJsonObject leaf = m_document->leaf(cursor.block());
        const QString words = u'@' + name;
        if (adf::type(leaf) == u"codeBlock") {
            cursor.insertText(words, m_document->textFormat({}, leaf));
            return;
        }
        const QJsonObject mention{
            {u"type"_s, u"mention"_s},
            {u"attrs"_s, QJsonObject{{u"id"_s, accountId}, {u"text"_s, words}}}};
        m_document->insertInline(cursor, {mention, adf::text(u" "_s)}, leaf);
    });
}

// Tables

void RichTextEditor::insertTable(int rows, int columns)
{
    edit([&](QTextCursor& cursor) {
        const QTextBlock block = cursor.block();
        if (cursor.currentTable() || !m_document->path(block).isEmpty() || rows < 1 || columns < 1)
            return;
        QJsonArray made;
        for (int r = 0; r < rows; ++r) {
            QJsonArray cells;
            for (int c = 0; c < columns; ++c)
                cells.append(QJsonObject{{u"type"_s, r == 0 ? u"tableHeader"_s : u"tableCell"_s},
                                         {u"attrs"_s, QJsonObject()},
                                         {u"content"_s, QJsonArray{paragraph()}}});
            made.append(QJsonObject{{u"type"_s, u"tableRow"_s}, {u"content"_s, cells}});
        }
        // The first cell starts right after the end of this block.
        const int start = block.position() + block.length();
        m_document->insertBlocks(cursor,
                                 {QJsonObject{{u"type"_s, u"table"_s}, {u"content"_s, made}}});
        cursor.setPosition(start);
    });
}

void RichTextEditor::addRowBelow()
{
    edit([this](QTextCursor& cursor) {
        QTextTable* table = cursor.currentTable();
        if (!table)
            return;
        const int row = table->cellAt(cursor).row();
        if (m_document->addRow(table, row))
            cursor = table->cellAt(row + 1, 0).firstCursorPosition();
    });
}

void RichTextEditor::removeRow()
{
    edit([](QTextCursor& cursor) {
        if (QTextTable* table = cursor.currentTable())
            table->removeRows(table->cellAt(cursor).row(), 1);
    });
}

// Clipboard

QMimeData* RichTextEditor::createMimeDataFromSelection() const
{
    const QJsonArray blocks = m_document->selectedBlocks(textCursor());
    auto* copied = new QMimeData;
    copied->setData(clipboardType, QJsonDocument(blocks).toJson(QJsonDocument::Compact));
    copied->setText(adf::plainText(adf::document(blocks)));
    return copied;
}

bool RichTextEditor::canInsertFromMimeData(const QMimeData* source) const
{
    return source->hasFormat(clipboardType) || source->hasText();
}

void RichTextEditor::insertFromMimeData(const QMimeData* source)
{
    if (isReadOnly())
        return;
    const QJsonArray nodes = QJsonDocument::fromJson(source->data(clipboardType)).array();
    const QString text = source->text();
    prepareToType();
    edit([&](QTextCursor& cursor) {
        if (nodes.isEmpty())
            insertLines(cursor, text);
        else
            insertNodes(cursor, nodes);
    });
}

void RichTextEditor::insertLines(QTextCursor& cursor, const QString& text)
{
    QString clean = text;
    clean.replace(u"\r\n"_s, u"\n"_s)
        .replace(u'\r', u'\n')
        .replace(QChar::ParagraphSeparator, u'\n');
    clean.remove(QChar::Null).remove(QChar::ObjectReplacementCharacter);
    const QJsonObject leaf = m_document->leaf(cursor.block());
    if (adf::type(leaf) == u"codeBlock") {
        cursor.insertText(clean.replace(u'\n', QChar::LineSeparator),
                          m_document->textFormat({}, leaf));
        return;
    }
    if (clean.endsWith(u'\n'))
        clean.chop(1);
    const QStringList lines = clean.split(u'\n');
    for (qsizetype i = 0; i < lines.size(); ++i) {
        if (i > 0) {
            // Unlike the Enter key, an empty line in pasted text must not leave the list.
            if (cursor.block().length() == 1 && !m_document->path(cursor.block()).isEmpty())
                continue;
            splitBlock(cursor);
        }
        cursor.insertText(lines[i],
                          i == 0 ? currentCharFormat()
                                 : m_document->textFormat({}, m_document->leaf(cursor.block())));
    }
}

void RichTextEditor::insertNodes(QTextCursor& cursor, const QJsonArray& nodes)
{
    QJsonArray fresh;
    const QTextBlock block = cursor.block();
    const bool inside = !m_document->path(block).isEmpty();
    for (const QJsonValue& node : nodes) {
        const QJsonObject copy = adf::asNewNode(node.toObject());
        fresh.append(inside ? adf::withoutLayoutMarks(copy) : copy);
    }

    const QJsonObject leaf = m_document->leaf(block);
    const QJsonObject only = fresh.first().toObject();
    const bool toCode = adf::type(leaf) == u"codeBlock";
    if (fresh.size() == 1 && adf::type(only) == u"paragraph" && !toCode) {
        m_document->insertInline(cursor, adf::content(only), leaf);
        return;
    }
    bool allowed = !toCode && !isItemLeaf(adf::type(leaf));
    const QString place = m_document->container(block);
    for (const QJsonValue& node : std::as_const(fresh))
        allowed &= adf::fits(place, adf::type(node.toObject()));
    if (!allowed) {
        insertLines(cursor, adf::plainText(adf::document(fresh)));
        return;
    }

    if (block.length() > 1 && !cursor.atBlockEnd()) {
        // Open a gap at the cursor. The second half keeps the same kind of block.
        const RichTextDocument::Path path = m_document->path(block);
        const bool atStart = cursor.atBlockStart();
        const int oldLeaf = m_document->leafId(block);
        cursor.insertBlock();
        m_document->setBlock(cursor.block(), path, atStart || !oldLeaf ? oldLeaf : copyOf(oldLeaf));
        cursor.movePosition(QTextCursor::PreviousBlock);
        if (atStart)
            m_document->setBlock(cursor.block(), path, 0);
        cursor.movePosition(QTextCursor::EndOfBlock);
    }
    m_document->insertBlocks(cursor, fresh);
}

// Boxes behind quotes, panels and code

void RichTextEditor::paintEvent(QPaintEvent* event)
{
    const theme::Colors& colors = theme::colors();
    QPainter painter(viewport());
    painter.setRenderHint(QPainter::Antialiasing);
    painter.translate(-horizontalScrollBar()->value(), -verticalScrollBar()->value());
    const QRectF visible =
        QRectF(event->rect())
            .translated(horizontalScrollBar()->value(), verticalScrollBar()->value());

    int boxId = 0;
    QRectF box;
    const auto drawBox = [&] {
        if (!boxId || !box.intersects(visible)) {
            boxId = 0;
            return;
        }
        const QJsonObject node = m_document->node(boxId);
        const QString panel = node["attrs"_L1].toObject()["panelType"_L1].toString();
        if (adf::type(node) == u"panel") {
            painter.setPen(Qt::NoPen);
            painter.setBrush(colors.raised);
            painter.drawRoundedRect(box, theme::corner, theme::corner);
        }
        const QColor bar = adf::type(node) != u"panel" ? colors.line
                           : panel == u"success"       ? colors.statusGreen
                           : panel == u"warning"       ? colors.statusYellow
                           : panel == u"error"         ? colors.statusRed
                           : panel == u"note"          ? colors.statusPurple
                                                       : colors.statusBlue;
        painter.fillRect(QRectF(box.left(), box.top(), 3, box.height()), bar);
        boxId = 0;
    };

    QAbstractTextDocumentLayout* layout = m_document->documentLayout();
    for (QTextBlock block = m_document->begin(); block.isValid(); block = block.next()) {
        int wanted = 0;
        for (const int id : m_document->path(block)) {
            const QString kind = adf::type(m_document->node(id));
            if (!wanted && (kind == u"blockquote" || kind == u"panel"))
                wanted = id;
        }
        const QRectF area = layout->blockBoundingRect(block);
        if (wanted != boxId)
            drawBox();
        if (wanted) {
            const QRectF part = area.adjusted(0, -theme::space4, 0, theme::space4);
            box = boxId ? box.united(part) : part;
            boxId = wanted;
        }
        if (adf::type(m_document->leaf(block)) == u"codeBlock" && !m_document->isLocked(block)) {
            painter.setPen(Qt::NoPen);
            painter.setBrush(colors.raised);
            const qreal indent = block.blockFormat().indent() * m_document->indentWidth() +
                                 block.blockFormat().leftMargin() - theme::space16;
            painter.drawRoundedRect(area.adjusted(indent, -theme::space8, 0, theme::space8),
                                    theme::corner, theme::corner);
        }
    }
    drawBox();
    painter.end();
    QTextEdit::paintEvent(event);
}
