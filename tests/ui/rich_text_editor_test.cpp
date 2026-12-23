#include "core/adf_document.h"
#include "ui/rich_text_editor.h"

#include <QClipboard>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QMimeData>
#include <QRandomGenerator>
#include <QSignalSpy>
#include <QTest>
#include <QTextBlock>
#include <QTextTable>

using namespace Qt::StringLiterals;

class RichTextEditorTest : public QObject
{
    Q_OBJECT

private slots:
    void editsOneBlockAndNothingElse_data();
    void editsOneBlockAndNothingElse();
    void structureKeysKeepADocumentJiraAccepts_data();
    void structureKeysKeepADocumentJiraAccepts();
    void deletingAnySelectionIsSafe_data();
    void deletingAnySelectionIsSafe();
    void randomEditsStayValidAndUndo_data();
    void randomEditsStayValidAndUndo();
    void copyAndPasteOfEverything_data();
    void copyAndPasteOfEverything();

    void typesNextToAnUnknownBlock();
    void deletesAnUnknownBlockOnlyWhenAskedTwice();
    void typesAfterAMentionAndALink();
    void enterMakesAndLeavesListItems();
    void checklistLeavesAListInAQuote();
    void deletingATableKeepsTheFilesBelowApart();
    void enterKeepsNestedItemsBelow();
    void indentsAndOutdentsItems();
    void enterInHeadingQuoteAndCode();
    void joinsTextIntoCode();
    void addsATableRow();
    void tabMovesThroughATable();
    void pastesLinesIntoAListAndCode();
    void pastesIntoTheMiddleOfAParagraph();
    void pastesPlainTextWhereJiraWouldRefuseTheBlock();
    void changesFormatting();
    void changesBlockTypes();
    void insertsAMentionAndATable();
    void tasksGetTheirOwnIds();
    void readOnlyTextIsNeverChanged();

private:
    static QStringList names();
    static QJsonObject sample(const QString& name);
    static QJsonObject parse(const QByteArray& blocks);
    static QString problem(const QJsonObject& node);
    static int changedLeaves(const QJsonValue& a, const QJsonValue& b);
    static QByteArray blocks(const RichTextEditor& editor);
    static void moveTo(RichTextEditor& editor, const QString& words, bool after = true);
    static void press(RichTextEditor& editor, Qt::Key key, Qt::KeyboardModifiers held = {});
};

QStringList RichTextEditorTest::names()
{
    QStringList list =
        QDir(QStringLiteral(SLANTCUT_FIXTURES "/adf")).entryList({u"*.json"_s}, QDir::Files);
    return list;
}

QJsonObject RichTextEditorTest::sample(const QString& name)
{
    QFile file(QStringLiteral(SLANTCUT_FIXTURES "/adf/") + name);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return adf::parse(file.readAll()).value_or(QJsonObject());
}

QJsonObject RichTextEditorTest::parse(const QByteArray& blocks)
{
    return adf::parse(R"({"type":"doc","version":1,"content":[)" + blocks + "]}").value();
}

QByteArray RichTextEditorTest::blocks(const RichTextEditor& editor)
{
    return QJsonDocument(adf::content(editor.content())).toJson(QJsonDocument::Compact);
}

// Says what Jira would refuse in a document, or nothing when it is fine.
QString RichTextEditorTest::problem(const QJsonObject& node)
{
    const QString kind = adf::type(node);
    static const QStringList needContent{u"bulletList"_s,   u"orderedList"_s, u"listItem"_s,
                                         u"blockquote"_s,   u"panel"_s,       u"taskList"_s,
                                         u"decisionList"_s, u"table"_s,       u"tableRow"_s,
                                         u"tableCell"_s,    u"tableHeader"_s};
    static const QStringList checked{
        u"doc"_s,   u"bulletList"_s, u"orderedList"_s,  u"listItem"_s,  u"blockquote"_s,
        u"panel"_s, u"taskList"_s,   u"decisionList"_s, u"tableCell"_s, u"tableHeader"_s};
    const QJsonArray children = adf::content(node);
    if (needContent.contains(kind) && children.isEmpty())
        return kind + u" is empty"_s;
    if (kind == u"listItem" && adf::type(children[0].toObject()).endsWith(u"List"))
        return u"A list item starts with a list"_s;
    if (kind == u"text" && node["text"_L1].toString().isEmpty())
        return u"Empty text"_s;
    if (kind == u"taskItem" && node["attrs"_L1].toObject()["localId"_L1].toString().isEmpty())
        return u"A task has no ID"_s;
    static const QStringList opaque{u"expand"_s, u"layoutSection"_s, u"nestedExpand"_s};
    if (opaque.contains(kind))
        return {};
    for (const QJsonValue& value : children) {
        const QJsonObject child = value.toObject();
        if (checked.contains(kind) && !adf::fits(kind, adf::type(child)))
            return adf::type(child) + u" is not allowed in "_s + kind;
        static const QStringList plainInside{u"listItem"_s, u"blockquote"_s, u"panel"_s};
        if (plainInside.contains(kind) && adf::withoutLayoutMarks(child) != child)
            return u"Centred or indented text is not allowed in "_s + kind;
        if (const QString inside = problem(child); !inside.isEmpty())
            return inside;
    }
    return {};
}

// Counts the paragraphs, headings and other text blocks that differ. A change anywhere else
// counts as 1000.
int RichTextEditorTest::changedLeaves(const QJsonValue& a, const QJsonValue& b)
{
    if (a == b)
        return 0;
    const QJsonObject left = a.toObject(), right = b.toObject();
    const QString kind = adf::type(left);
    static const QStringList leaves{u"paragraph"_s, u"heading"_s, u"codeBlock"_s, u"taskItem"_s,
                                    u"decisionItem"_s};
    QJsonObject leftShell = left, rightShell = right;
    leftShell.remove("content"_L1);
    rightShell.remove("content"_L1);
    if (leftShell != rightShell)
        return 1000;
    if (leaves.contains(kind))
        return 1;
    const QJsonArray leftParts = adf::content(left), rightParts = adf::content(right);
    if (leftParts.size() != rightParts.size())
        return 1000;
    int total = 0;
    for (qsizetype i = 0; i < leftParts.size(); ++i)
        total += changedLeaves(leftParts[i], rightParts[i]);
    return total;
}

void RichTextEditorTest::moveTo(RichTextEditor& editor, const QString& words, bool after)
{
    QTextCursor found = editor.document()->find(words, 0, QTextDocument::FindCaseSensitively);
    if (found.isNull())
        qFatal("Text not found: %s", qPrintable(words));
    found.setPosition(after ? found.selectionEnd() : found.selectionStart());
    editor.setTextCursor(found);
}

void RichTextEditorTest::press(RichTextEditor& editor, Qt::Key key, Qt::KeyboardModifiers held)
{
    QTest::keyClick(&editor, key, held);
}

// Every sample, every place

void RichTextEditorTest::editsOneBlockAndNothingElse_data()
{
    QTest::addColumn<QString>("name");
    for (const QString& name : names())
        QTest::newRow(qPrintable(name)) << name;
}

void RichTextEditorTest::editsOneBlockAndNothingElse()
{
    QFETCH(QString, name);
    const QJsonObject original = sample(name);
    RichTextEditor editor;
    QVERIFY(editor.setContent(original));
    const int count = editor.document()->blockCount();
    for (int n = 0; n < count; ++n) {
        const QTextBlock block = editor.document()->findBlockByNumber(n);
        if (editor.richText()->isLocked(block) || editor.richText()->isFiller(block))
            continue;
        QTextCursor cursor(block);
        cursor.setPosition(block.position() + (block.length() - 1) / 2);
        editor.setTextCursor(cursor);
        QTest::keyClicks(&editor, u"xy"_s);
        QCOMPARE(changedLeaves(original, editor.content()), 1);
        press(editor, Qt::Key_Backspace);
        QCOMPARE(changedLeaves(original, editor.content()), 1);
        press(editor, Qt::Key_Backspace);
        QCOMPARE(editor.content(), original);

        QTest::keyClicks(&editor, u"z"_s);
        QVERIFY(editor.isEdited());
        while (editor.document()->isUndoAvailable())
            editor.undo();
        QCOMPARE(editor.content(), original);
    }
}

void RichTextEditorTest::structureKeysKeepADocumentJiraAccepts_data()
{
    editsOneBlockAndNothingElse_data();
}

void RichTextEditorTest::structureKeysKeepADocumentJiraAccepts()
{
    QFETCH(QString, name);
    const QJsonObject original = sample(name);
    RichTextEditor editor;
    QVERIFY(editor.setContent(original));
    const int count = editor.document()->blockCount();
    const QList<Qt::Key> keys{Qt::Key_Return, Qt::Key_Backspace, Qt::Key_Delete, Qt::Key_Tab,
                              Qt::Key_Backtab};
    for (int n = 0; n < count; ++n) {
        for (const Qt::Key key : keys) {
            for (const int place : {0, 1, 2}) {
                const QTextBlock block = editor.document()->findBlockByNumber(n);
                QTextCursor cursor(block);
                cursor.setPosition(block.position() + (block.length() - 1) * place / 2);
                editor.setTextCursor(cursor);
                for (int presses = 1; presses <= 3; ++presses) {
                    press(editor, key);
                    const QString wrong = problem(editor.content());
                    QVERIFY2(wrong.isEmpty(),
                             qPrintable(u"%1 after key %2 in block %3 at %4: %5"_s.arg(wrong)
                                            .arg(key, 0, 16)
                                            .arg(n)
                                            .arg(place)
                                            .arg(QString::fromUtf8(blocks(editor)))));
                }
                while (editor.document()->isUndoAvailable())
                    editor.undo();
                QCOMPARE(editor.content(), original);
            }
        }
    }
}

void RichTextEditorTest::deletingAnySelectionIsSafe_data()
{
    editsOneBlockAndNothingElse_data();
}

void RichTextEditorTest::deletingAnySelectionIsSafe()
{
    QFETCH(QString, name);
    const QJsonObject original = sample(name);
    RichTextEditor editor;
    QVERIFY(editor.setContent(original));
    const int count = editor.document()->blockCount();
    for (int first = 0; first < count; ++first) {
        for (int last = first; last < std::min(count, first + 6); ++last) {
            for (const bool whole : {true, false}) {
                const QTextBlock a = editor.document()->findBlockByNumber(first);
                const QTextBlock b = editor.document()->findBlockByNumber(last);
                QTextCursor cursor(a);
                cursor.setPosition(a.position() + (whole ? 0 : (a.length() - 1) / 2));
                cursor.setPosition(b.position() + (b.length() - 1) / (whole ? 1 : 2),
                                   QTextCursor::KeepAnchor);
                editor.setTextCursor(cursor);
                press(editor, Qt::Key_Delete);
                QTest::keyClicks(&editor, u"n"_s);
                const QString wrong = problem(editor.content());
                QVERIFY2(wrong.isEmpty(), qPrintable(wrong + QString::fromUtf8(blocks(editor))));
                while (editor.document()->isUndoAvailable())
                    editor.undo();
                QCOMPARE(editor.content(), original);
            }
        }
    }
}

// The same three rounds of edits on every run, and one that no run had before. A failure prints its
// round, and SLANTCUT_EDIT_ROUND=<round> repeats only that one.
void RichTextEditorTest::randomEditsStayValidAndUndo_data()
{
    QTest::addColumn<QString>("name");
    QTest::addColumn<int>("round");
    bool isGiven = false;
    const int given = qEnvironmentVariableIntValue("SLANTCUT_EDIT_ROUND", &isGiven);
    const int fresh = QRandomGenerator::global()->bounded(3, 65536);
    if (!isGiven)
        qInfo("The new round of random edits is SLANTCUT_EDIT_ROUND=%d", fresh);
    for (const int round : isGiven ? QList<int>{given} : QList<int>{0, 1, 2, fresh}) {
        for (const QString& name : names())
            QTest::addRow("%s SLANTCUT_EDIT_ROUND=%d", qPrintable(name), round) << name << round;
    }
}

void RichTextEditorTest::randomEditsStayValidAndUndo()
{
    QFETCH(QString, name);
    QFETCH(int, round);
    const QJsonObject original = sample(name);
    RichTextEditor editor;
    QVERIFY(editor.setContent(original));
    QGuiApplication::clipboard()->setText(u"pasted\ntext"_s);
    QRandomGenerator random(qChecksum(name.toUtf8()) + (quint32(round) << 16));
    QStringList steps;
    for (int step = 0; step < 120; ++step) {
        QTextCursor cursor = editor.textCursor();
        const int end = editor.document()->characterCount() - 1;
        cursor.setPosition(random.bounded(end + 1));
        if (random.bounded(3) == 0)
            cursor.setPosition(std::min(end, cursor.position() + random.bounded(30)),
                               QTextCursor::KeepAnchor);
        editor.setTextCursor(cursor);
        const int action = random.bounded(16);
        steps.append(QString::number(action));
        switch (action) {
        case 0:
            press(editor, Qt::Key_Return);
            break;
        case 1:
            press(editor, Qt::Key_Backspace);
            break;
        case 2:
            press(editor, Qt::Key_Delete);
            break;
        case 3:
            press(editor, Qt::Key_Tab);
            break;
        case 4:
            press(editor, Qt::Key_Backtab);
            break;
        case 5:
            editor.toggleList(u"bulletList"_s);
            break;
        case 6:
            editor.toggleList(u"orderedList"_s);
            break;
        case 7:
            editor.toggleQuote();
            break;
        case 8:
            editor.toggleCodeBlock();
            break;
        case 9:
            editor.setHeading(random.bounded(4));
            break;
        case 10:
            editor.toggleMark(u"strong"_s);
            break;
        case 11:
            editor.addRowBelow();
            break;
        case 12:
            editor.copy();
            break;
        case 13:
            editor.paste();
            break;
        case 14:
            press(editor, Qt::Key_Return, Qt::ShiftModifier);
            break;
        default:
            QTest::keyClicks(&editor, u"ab"_s);
            break;
        }
        const QJsonObject now = editor.content();
        const QString wrong = problem(now);
        QVERIFY2(wrong.isEmpty(), qPrintable(wrong + u" after "_s + steps.join(u' ') +
                                             QString::fromUtf8(blocks(editor))));
        // What was saved must open again as the same document.
        RichTextDocument again;
        QVERIFY2(again.load(now), qPrintable(steps.join(u' ')));
    }
    while (editor.document()->isUndoAvailable())
        editor.undo();
    QCOMPARE(editor.content(), original);
}

void RichTextEditorTest::copyAndPasteOfEverything_data()
{
    editsOneBlockAndNothingElse_data();
}

void RichTextEditorTest::copyAndPasteOfEverything()
{
    QFETCH(QString, name);
    const QJsonObject original = sample(name);
    RichTextEditor from;
    QVERIFY(from.setContent(original));
    from.selectAll();
    from.copy();
    RichTextEditor to;
    const bool done1 = to.setContent(parse(R"({"type":"paragraph"})"));
    QVERIFY(done1);
    to.paste();

    // IDs must be new, so they are left out of the comparison.
    const auto withoutIds = [](const auto& self, QJsonObject node) -> QJsonObject {
        QJsonObject attrs = node["attrs"_L1].toObject();
        attrs.remove("localId"_L1);
        node.remove("attrs"_L1);
        if (!attrs.isEmpty())
            node["attrs"_L1] = attrs;
        QJsonArray children;
        for (const QJsonValue& child : adf::joinedText(adf::content(node)))
            children.append(self(self, child.toObject()));
        return adf::withContent(node, children);
    };
    QCOMPARE(withoutIds(withoutIds, to.content()), withoutIds(withoutIds, original));
}

// One behaviour each

void RichTextEditorTest::typesNextToAnUnknownBlock()
{
    const QByteArray unknown =
        R"({"attrs":{"depth":3},"content":[{"type":"x"}],"type":"hologram"})";
    RichTextEditor editor;
    const bool done2 = editor.setContent(
        parse(R"({"type":"paragraph","content":[{"type":"text","text":"Above"}]},)" + unknown +
              R"(,{"type":"paragraph","content":[{"type":"text","text":"Below"}]})"));
    QVERIFY(done2);
    moveTo(editor, u"Above"_s);
    QTest::keyClicks(&editor, u" it"_s);
    moveTo(editor, u"Below"_s, false);
    QTest::keyClicks(&editor, u"Just "_s);
    const QByteArray expected3 =
        R"([{"content":[{"text":"Above it","type":"text"}],"type":"paragraph"},)" + unknown +
        R"(,{"content":[{"text":"Just Below","type":"text"}],"type":"paragraph"}])";
    QCOMPARE(blocks(editor), expected3);

    // With the cursor on the unknown block itself, typing makes a new paragraph.
    QTextCursor cursor(editor.document()->findBlockByNumber(1));
    cursor.movePosition(QTextCursor::EndOfBlock);
    editor.setTextCursor(cursor);
    QTest::keyClicks(&editor, u"New"_s);
    QCOMPARE(adf::content(editor.content()).size(), 4);
    QCOMPARE(adf::plainText(adf::content(editor.content())[2].toObject()), u"New"_s);
}

void RichTextEditorTest::deletesAnUnknownBlockOnlyWhenAskedTwice()
{
    const QJsonObject original = parse(
        R"({"type":"paragraph"},{"type":"hologram"},{"type":"paragraph","content":[{"type":"text","text":"Below"}]})");
    RichTextEditor editor;
    QVERIFY(editor.setContent(original));
    moveTo(editor, u"Below"_s, false);
    press(editor, Qt::Key_Backspace);
    QCOMPARE(editor.content(), original);
    QVERIFY(editor.textCursor().hasSelection());
    press(editor, Qt::Key_Backspace);
    QVERIFY(!blocks(editor).contains("hologram"));
    editor.undo();
    QCOMPARE(editor.content(), original);
}

void RichTextEditorTest::typesAfterAMentionAndALink()
{
    RichTextEditor editor;
    const bool done4 = editor.setContent(parse(
        R"({"type":"paragraph","content":[{"type":"mention","attrs":{"id":"1","text":"@A"}}]},
           {"type":"paragraph","content":[{"type":"text","text":"link","marks":[{"type":"link","attrs":{"href":"https://example.com"}}]}]})"));
    QVERIFY(done4);
    QTextCursor cursor(editor.document()->begin());
    cursor.movePosition(QTextCursor::EndOfBlock);
    editor.setTextCursor(cursor);
    QTest::keyClicks(&editor, u"hi"_s);
    moveTo(editor, u"link"_s);
    QTest::keyClicks(&editor, u" on"_s);
    moveTo(editor, u"li"_s);
    QTest::keyClicks(&editor, u"i"_s);
    const QByteArray expected5 =
        R"([{"content":[{"attrs":{"id":"1","text":"@A"},"type":"mention"},{"text":"hi","type":"text"}],"type":"paragraph"},)"
        R"({"content":[{"marks":[{"attrs":{"href":"https://example.com"},"type":"link"}],"text":"liink","type":"text"},{"text":" on","type":"text"}],"type":"paragraph"}])";
    QCOMPARE(blocks(editor), expected5);
}

namespace
{
const QByteArray twoItems =
    R"({"type":"bulletList","content":[
        {"type":"listItem","content":[{"type":"paragraph","content":[{"type":"text","text":"One"}]}]},
        {"type":"listItem","content":[{"type":"paragraph","content":[{"type":"text","text":"Two"}]}]}]})";

// Shows structure without the noise: "bulletList(listItem(One))".
QString outline(const QJsonObject& node)
{
    const QString kind = adf::type(node);
    if (kind == u"paragraph")
        return adf::plainText(node);
    if (kind == u"heading" || kind == u"codeBlock" || kind == u"taskItem")
        return kind + u'(' + adf::plainText(node) + u')';
    QStringList parts;
    for (const QJsonValue& child : adf::content(node))
        parts.append(outline(child.toObject()));
    return kind == u"doc" ? parts.join(u" | "_s) : kind + u'(' + parts.join(u", "_s) + u')';
}
} // namespace

void RichTextEditorTest::enterMakesAndLeavesListItems()
{
    RichTextEditor editor;
    QVERIFY(editor.setContent(parse(twoItems)));
    moveTo(editor, u"Two"_s);
    press(editor, Qt::Key_Return);
    QTest::keyClicks(&editor, u"Three"_s);
    QCOMPARE(outline(editor.content()),
             u"bulletList(listItem(One), listItem(Two), listItem(Three))"_s);
    press(editor, Qt::Key_Return);
    press(editor, Qt::Key_Return);
    QTest::keyClicks(&editor, u"After"_s);
    QCOMPARE(outline(editor.content()),
             u"bulletList(listItem(One), listItem(Two), listItem(Three)) | After"_s);
    moveTo(editor, u"Two"_s, false);
    press(editor, Qt::Key_Backspace);
    QCOMPARE(outline(editor.content()),
             u"bulletList(listItem(One)) | Two | bulletList(listItem(Three)) | After"_s);
}

void RichTextEditorTest::checklistLeavesAListInAQuote()
{
    // Jira allows a checklist in a list in a quote, but not straight in the quote.
    const QJsonObject original = parse(R"({"type":"blockquote","content":[{"type":"bulletList",
        "content":[{"type":"listItem","content":[
            {"type":"paragraph","content":[{"type":"text","text":"first"}]},
            {"type":"taskList","attrs":{"localId":"a"},"content":[
                {"type":"taskItem","attrs":{"localId":"b","state":"DONE"},
                 "content":[{"type":"text","text":"task"}]}]}]}]}]})");
    const QByteArray wanted = R"([{"content":[{"content":[{"text":"first","type":"text"}],)"
                              R"("type":"paragraph"},{"content":[{"text":"task","type":"text"}],)"
                              R"("type":"paragraph"}],"type":"blockquote"}])";
    for (const bool withKey : {true, false}) {
        RichTextEditor editor;
        QVERIFY(editor.setContent(original));
        moveTo(editor, u"first"_s, false);
        if (withKey)
            press(editor, Qt::Key_Backspace);
        else
            editor.toggleList(u"bulletList"_s);
        QCOMPARE(problem(editor.content()), QString());
        QCOMPARE(blocks(editor), wanted);
        editor.undo();
        QCOMPARE(editor.content(), original);
    }
}

void RichTextEditorTest::deletingATableKeepsTheFilesBelowApart()
{
    const QByteArray files = R"({"content":[{"attrs":{"collection":"","id":"a","type":"file"},)"
                             R"("type":"media"}],"type":"mediaGroup"})";
    const QJsonObject original = parse(R"({"type":"bulletList","content":[{"type":"listItem",
        "content":[{"type":"paragraph","content":[{"type":"text","text":"first"}]}]}]},
        {"type":"table","content":[{"type":"tableRow","content":[{"type":"tableCell",
        "content":[{"type":"paragraph","content":[{"type":"text","text":"cell"}]}]}]}]},)" +
                                       files);
    RichTextEditor editor;
    QVERIFY(editor.setContent(original));
    QTextCursor cursor = editor.textCursor();
    cursor.setPosition(2);
    cursor.setPosition(editor.document()->lastBlock().position(), QTextCursor::KeepAnchor);
    editor.setTextCursor(cursor);
    press(editor, Qt::Key_Delete);
    QCOMPARE(blocks(editor), R"([{"content":[{"content":[{"content":[{"text":"fi","type":"text"}],)"
                             R"("type":"paragraph"}],"type":"listItem"}],"type":"bulletList"},)" +
                                 files + "]");
    editor.undo();
    QCOMPARE(editor.content(), original);
}

void RichTextEditorTest::enterKeepsNestedItemsBelow()
{
    RichTextEditor editor;
    QVERIFY(editor.setContent(sample(u"nested-bullet-and-numbered-lists.json"_s)));
    moveTo(editor, u"Fru"_s);
    press(editor, Qt::Key_Return);
    QCOMPARE(
        outline(editor.content()),
        u"bulletList(listItem(Fru), listItem(it, bulletList(listItem(Apple, "
        u"bulletList(listItem(Bramley), listItem(Gala))), listItem(Pear))), listItem(Steps, "
        u"orderedList(listItem(First), listItem(Second, bulletList(listItem(Detail))))), listItem(End))"_s);
}

void RichTextEditorTest::indentsAndOutdentsItems()
{
    RichTextEditor editor;
    const QJsonObject original = parse(twoItems);
    QVERIFY(editor.setContent(original));
    moveTo(editor, u"One"_s);
    press(editor, Qt::Key_Tab);
    QCOMPARE(editor.content(), original);
    moveTo(editor, u"Two"_s);
    press(editor, Qt::Key_Tab);
    QCOMPARE(outline(editor.content()), u"bulletList(listItem(One, bulletList(listItem(Two))))"_s);
    press(editor, Qt::Key_Backtab);
    QCOMPARE(editor.content(), original);
}

void RichTextEditorTest::enterInHeadingQuoteAndCode()
{
    RichTextEditor editor;
    const bool done6 = editor.setContent(parse(
        R"({"type":"heading","attrs":{"level":2},"content":[{"type":"text","text":"Title"}]},
           {"type":"blockquote","content":[{"type":"paragraph","content":[{"type":"text","text":"Quote"}]}]},
           {"type":"codeBlock","attrs":{"language":"cpp"},"content":[{"type":"text","text":"a;"}]})"));
    QVERIFY(done6);
    moveTo(editor, u"Title"_s);
    press(editor, Qt::Key_Return);
    QTest::keyClicks(&editor, u"Text"_s);
    moveTo(editor, u"Quote"_s);
    press(editor, Qt::Key_Return);
    QTest::keyClicks(&editor, u"More"_s);
    press(editor, Qt::Key_Return);
    press(editor, Qt::Key_Return);
    QTest::keyClicks(&editor, u"Out"_s);
    moveTo(editor, u"a;"_s);
    press(editor, Qt::Key_Return);
    QTest::keyClicks(&editor, u"b;"_s);
    press(editor, Qt::Key_Return);
    press(editor, Qt::Key_Return);
    QTest::keyClicks(&editor, u"End"_s);
    QCOMPARE(outline(editor.content()),
             u"heading(Title) | Text | blockquote(Quote, More) | Out | codeBlock(a;\nb;) | End"_s);
    const bool done7 = blocks(editor).contains(R"("language":"cpp")");
    QVERIFY(done7);
}

void RichTextEditorTest::joinsTextIntoCode()
{
    RichTextEditor editor;
    const bool done8 = editor.setContent(parse(
        R"({"type":"codeBlock","content":[{"type":"text","text":"a"}]},
           {"type":"paragraph","content":[{"type":"text","text":"b","marks":[{"type":"strong"}]},{"type":"mention","attrs":{"id":"1","text":"@A"}}]})"));
    QVERIFY(done8);
    moveTo(editor, u"a"_s);
    press(editor, Qt::Key_Delete);
    const QByteArray expected9 =
        R"([{"content":[{"text":"ab@A","type":"text"}],"type":"codeBlock"}])";
    QCOMPARE(blocks(editor), expected9);
}

void RichTextEditorTest::addsATableRow()
{
    const QJsonObject original =
        sample(u"refund-fails-when-an-order-has-two-shipping-addresses.json"_s);
    RichTextEditor editor;
    QVERIFY(editor.setContent(original));
    moveTo(editor, u"Leeds"_s);
    editor.addRowBelow();
    QTest::keyClicks(&editor, u"Galway"_s);

    const QJsonArray before = adf::content(original), after = adf::content(editor.content());
    QCOMPARE(after.size(), before.size());
    QJsonArray rows;
    for (qsizetype i = 0; i < before.size(); ++i) {
        if (adf::type(before[i].toObject()) == u"table") {
            rows = adf::content(after[i].toObject());
            QJsonArray others = rows;
            others.removeAt(2);
            QCOMPARE(others, adf::content(before[i].toObject()));
        } else {
            QCOMPARE(after[i], before[i]);
        }
    }
    QCOMPARE(outline(rows[2].toObject()),
             u"tableRow(tableCell(Galway), tableCell(), tableCell())"_s);

    // A row added under the headings is an ordinary row.
    moveTo(editor, u"Expected"_s);
    editor.addRowBelow();
    QCOMPARE(problem(editor.content()), QString());
    QVERIFY(outline(editor.content())
                .contains(
                    u"tableRow(tableCell(), tableCell(), tableCell()), tableRow(tableCell(Leeds)"));
    editor.removeRow();
    while (editor.document()->isUndoAvailable())
        editor.undo();
    QCOMPARE(editor.content(), original);
}

void RichTextEditorTest::tabMovesThroughATable()
{
    RichTextEditor editor;
    QVERIFY(
        editor.setContent(sample(u"refund-fails-when-an-order-has-two-shipping-addresses.json"_s)));
    moveTo(editor, u"Cork"_s);
    press(editor, Qt::Key_Tab);
    press(editor, Qt::Key_Tab);
    press(editor, Qt::Key_Tab);
    QTest::keyClicks(&editor, u"New"_s);
    QVERIFY(
        outline(editor.content()).contains(u"tableRow(tableCell(New), tableCell(), tableCell())"));
}

void RichTextEditorTest::pastesLinesIntoAListAndCode()
{
    QGuiApplication::clipboard()->setText(u"x\r\ny\n"_s);
    RichTextEditor editor;
    const bool done10 = editor.setContent(
        parse(twoItems + R"(,{"type":"codeBlock","content":[{"type":"text","text":"c"}]})"));
    QVERIFY(done10);
    moveTo(editor, u"One"_s);
    editor.paste();
    moveTo(editor, u"c"_s);
    editor.paste();
    QCOMPARE(outline(editor.content()),
             u"bulletList(listItem(Onex), listItem(y), listItem(Two)) | codeBlock(cx\ny\n)"_s);
}

void RichTextEditorTest::pastesIntoTheMiddleOfAParagraph()
{
    RichTextEditor from;
    QVERIFY(from.setContent(parse(twoItems)));
    from.selectAll();
    from.copy();
    RichTextEditor editor;
    const QJsonObject original = parse(
        R"({"type":"paragraph","content":[{"type":"text","text":"Left"},{"type":"text","text":"Right","marks":[{"type":"strong"}]}]})");
    QVERIFY(editor.setContent(original));
    moveTo(editor, u"Left"_s);
    editor.paste();
    QCOMPARE(outline(editor.content()),
             u"Left | bulletList(listItem(One), listItem(Two)) | Right"_s);
    const bool done11 = blocks(editor).contains(R"("marks":[{"type":"strong"}],"text":"Right")");
    QVERIFY(done11);
    editor.undo();
    QCOMPARE(editor.content(), original);
}

void RichTextEditorTest::pastesPlainTextWhereJiraWouldRefuseTheBlock()
{
    RichTextEditor from;
    QVERIFY(from.setContent(sample(u"every-heading-level.json"_s)));
    from.selectAll();
    from.copy();
    RichTextEditor editor;
    QVERIFY(editor.setContent(parse(twoItems)));
    moveTo(editor, u"One"_s);
    editor.paste();
    QCOMPARE(problem(editor.content()), QString());
    QVERIFY(outline(editor.content()).contains(u"listItem(Heading 2)"));
}

void RichTextEditorTest::changesFormatting()
{
    RichTextEditor editor;
    const QJsonObject original = parse(
        R"({"type":"paragraph","content":[{"type":"text","text":"Some words "},{"type":"mention","attrs":{"id":"1","text":"@A"}},{"type":"text","text":" here"}]})");
    QVERIFY(editor.setContent(original));
    editor.selectAll();
    press(editor, Qt::Key_B, Qt::ControlModifier);
    press(editor, Qt::Key_I, Qt::ControlModifier);
    const qsizetype found12 = blocks(editor).count(R"("marks":[{"type":"strong"},{"type":"em"}])");
    QCOMPARE(found12, 2);
    const bool done13 =
        blocks(editor).contains(R"({"attrs":{"id":"1","text":"@A"},"type":"mention"})");
    QVERIFY(done13);
    press(editor, Qt::Key_B, Qt::ControlModifier);
    press(editor, Qt::Key_I, Qt::ControlModifier);
    QCOMPARE(editor.content(), original);

    QTextCursor words = editor.document()->find(u"words"_s);
    editor.setTextCursor(words);
    editor.setLink(u"https://example.com/a"_s);
    const bool done14 = blocks(editor).contains(
        R"({"marks":[{"attrs":{"href":"https://example.com/a"},"type":"link"}],"text":"words","type":"text"})");
    QVERIFY(done14);
    editor.setLink(QString());
    QCOMPARE(editor.content(), original);

    moveTo(editor, u"here"_s);
    press(editor, Qt::Key_B, Qt::ControlModifier);
    QTest::keyClicks(&editor, u"!"_s);
    const bool done15 =
        blocks(editor).contains(R"({"marks":[{"type":"strong"}],"text":"!","type":"text"})");
    QVERIFY(done15);
}

void RichTextEditorTest::changesBlockTypes()
{
    RichTextEditor editor;
    const QJsonObject original = parse(
        R"({"type":"paragraph","content":[{"type":"text","text":"One"}]},{"type":"paragraph","content":[{"type":"text","text":"Two"}]})");
    QVERIFY(editor.setContent(original));
    editor.selectAll();
    editor.toggleList(u"orderedList"_s);
    QCOMPARE(outline(editor.content()), u"orderedList(listItem(One), listItem(Two))"_s);
    editor.selectAll();
    editor.toggleList(u"bulletList"_s);
    QCOMPARE(outline(editor.content()), u"bulletList(listItem(One), listItem(Two))"_s);
    editor.selectAll();
    editor.toggleList(u"bulletList"_s);
    QCOMPARE(editor.content(), original);
    editor.selectAll();
    editor.toggleQuote();
    QCOMPARE(outline(editor.content()), u"blockquote(One, Two)"_s);
    editor.selectAll();
    editor.toggleQuote();
    QCOMPARE(editor.content(), original);
    moveTo(editor, u"One"_s);
    editor.setHeading(3);
    moveTo(editor, u"Two"_s);
    editor.toggleCodeBlock();
    QCOMPARE(outline(editor.content()), u"heading(One) | codeBlock(Two)"_s);
    editor.toggleCodeBlock();
    moveTo(editor, u"One"_s);
    editor.setHeading(0);
    QCOMPARE(editor.content(), original);
}

void RichTextEditorTest::insertsAMentionAndATable()
{
    RichTextEditor editor;
    const bool done16 = editor.setContent(
        parse(R"({"type":"paragraph","content":[{"type":"text","text":"Hi "}]})"));
    QVERIFY(done16);
    editor.moveCursor(QTextCursor::End);
    editor.insertMention(u"sample-account-1"_s, u"Sample Person"_s);
    editor.insertTable(2, 2);
    QTest::keyClicks(&editor, u"Head"_s);
    QCOMPARE(
        outline(editor.content()),
        u"Hi @Sample Person  | table(tableRow(tableHeader(Head), tableHeader()), tableRow(tableCell(), tableCell()))"_s);
    QCOMPARE(problem(editor.content()), QString());
}

void RichTextEditorTest::tasksGetTheirOwnIds()
{
    RichTextEditor editor;
    QVERIFY(editor.setContent(sample(u"task-list-with-done-and-open-items.json"_s)));
    moveTo(editor, u"Write the notes"_s);
    press(editor, Qt::Key_Return);
    QTest::keyClicks(&editor, u"New task"_s);
    const QJsonArray tasks = adf::content(adf::content(editor.content())[1].toObject());
    QCOMPARE(tasks.size(), 3);
    QSet<QString> ids;
    for (const QJsonValue& task : tasks)
        ids.insert(task["attrs"_L1]["localId"_L1].toString());
    QCOMPARE(ids.size(), 3);
}

void RichTextEditorTest::readOnlyTextIsNeverChanged()
{
    RichTextEditor editor;
    const QJsonObject original =
        parse(R"({"type":"paragraph","content":[{"type":"text","text":"Fixed"}]})");
    QVERIFY(editor.setContent(original));
    editor.setReadOnly(true);
    editor.selectAll();
    QTest::keyClicks(&editor, u"x"_s);
    press(editor, Qt::Key_Delete);
    editor.paste();
    editor.toggleQuote();
    QCOMPARE(editor.content(), original);
    QCOMPARE(editor.document()->toPlainText(), u"Fixed"_s);
}

QTEST_MAIN(RichTextEditorTest)
#include "rich_text_editor_test.moc"
