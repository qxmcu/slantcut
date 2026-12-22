#include "core/adf_document.h"
#include "ui/rich_text_converter.h"

#include <QDir>
#include <QFile>
#include <QMap>
#include <QTest>

using namespace Qt::StringLiterals;

class RichTextConverterTest : public QObject
{
    Q_OBJECT

private slots:
    void hasEnoughSamples();
    void returnsTheSameDocument_data();
    void returnsTheSameDocument();
    void keepsPromisedTypesEditable();
    void locksOnlyTheUnsupportedBlock();
    void keepsUnknownContent_data();
    void keepsUnknownContent();
    void reportsWhatIsEditable();

private:
    static QStringList names();
    static QJsonObject sample(const QString& name);
};

QStringList RichTextConverterTest::names()
{
    return QDir(QStringLiteral(SLANTCUT_FIXTURES "/adf")).entryList({u"*.json"_s}, QDir::Files);
}

QJsonObject RichTextConverterTest::sample(const QString& name)
{
    QFile file(QStringLiteral(SLANTCUT_FIXTURES "/adf/") + name);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return adf::parse(file.readAll()).value_or(QJsonObject());
}

void RichTextConverterTest::hasEnoughSamples()
{
    QCOMPARE_GE(names().size(), 30);
}

void RichTextConverterTest::returnsTheSameDocument_data()
{
    QTest::addColumn<QString>("name");
    for (const QString& name : names())
        QTest::newRow(qPrintable(name)) << name;
}

void RichTextConverterTest::returnsTheSameDocument()
{
    QFETCH(QString, name);
    const QJsonObject original = sample(name);
    QVERIFY(!original.isEmpty());
    RichTextDocument document;
    QVERIFY2(document.load(original), "The sample opened read-only");
    QCOMPARE(document.save(), original);
    // Built again from the screen, without using the saved originals.
    QCOMPARE(document.rebuild(), RichTextDocument::normalised(original));
}

void RichTextConverterTest::keepsPromisedTypesEditable()
{
    const QStringList promised{
        u"plain-paragraphs-with-spaces-at-the-edges"_s,
        u"every-heading-level"_s,
        u"headings-with-formatting-and-links"_s,
        u"bold-italic-and-other-text-styles"_s,
        u"links-in-text-bold-links-and-cards"_s,
        u"bullet-list"_s,
        u"numbered-list-that-starts-at-five"_s,
        u"nested-bullet-and-numbered-lists"_s,
        u"code-inside-a-list"_s,
        u"mentions-at-the-start-middle-and-end"_s,
        u"code-blocks-with-and-without-a-language"_s,
        u"quote-with-two-paragraphs"_s,
        u"quote-with-a-list-inside"_s,
        u"table-with-text-styles-links-and-a-mention"_s,
        u"task-list-with-done-and-open-items"_s,
        u"refund-fails-when-an-order-has-two-shipping-addresses"_s,
        u"refund-fails-when-an-order-has-two-shipping-addresses-comment-1"_s};
    for (const QString& name : promised) {
        RichTextDocument document;
        QVERIFY2(document.load(sample(name + u".json")), qPrintable(name));
        QVERIFY2(document.lockedParts().isEmpty(), qPrintable(name));
    }
}

void RichTextConverterTest::locksOnlyTheUnsupportedBlock()
{
    RichTextDocument document;
    QVERIFY(document.load(sample(u"expand-section.json"_s)));
    QCOMPARE(document.lockedParts().size(), 1);
    QCOMPARE(document.lockedParts().first().name, u"Expand section: More detail"_s);
    QCOMPARE(document.blockCount(), 3);
}

void RichTextConverterTest::keepsUnknownContent_data()
{
    QTest::addColumn<QByteArray>("block");
    QTest::newRow("new block") << QByteArray(
        R"({"type":"hologram","attrs":{"depth":3.5,"big":9007199254740993},"content":[{"type":"x"}]})");
    QTest::newRow("new inline node") << QByteArray(
        R"({"type":"paragraph","content":[{"type":"text","text":"a"},{"type":"spark","attrs":{"n":null}}]})");
    QTest::newRow("new mark and attribute") << QByteArray(
        R"({"type":"paragraph","attrs":{"mood":"calm"},"content":[{"type":"text","text":"a","marks":[{"type":"glow","attrs":{"r":1}},{"type":"strong"}]}]})");
    QTest::newRow("extra text field") << QByteArray(
        R"({"type":"paragraph","content":[{"type":"text","text":"a","voice":"low"}]})");
    QTest::newRow("unknown block in a list item") << QByteArray(
        R"({"type":"bulletList","content":[{"type":"listItem","content":[{"type":"paragraph"},{"type":"hologram"}]}]})");
    QTest::newRow("unknown block in a table cell") << QByteArray(
        R"({"type":"table","content":[{"type":"tableRow","content":[{"type":"tableCell","attrs":{},"content":[{"type":"hologram"}]}]}]})");
    QTest::newRow("empty list") << QByteArray(R"({"type":"bulletList","content":[]})");
    QTest::newRow("text the editor cannot show") << QByteArray(
        "{\"type\":\"paragraph\",\"content\":[{\"type\":\"text\",\"text\":\"a\\nb\\u2029c\"}]}");
    QTest::newRow("split text") << QByteArray(
        R"({"type":"paragraph","content":[{"type":"text","text":"a"},{"type":"text","text":"b"}]})");
    QTest::newRow("empty text") << QByteArray(
        R"({"type":"paragraph","content":[{"type":"text","text":""}]})");
    QTest::newRow("list item that starts with a list") << QByteArray(
        R"({"type":"bulletList","content":[{"type":"listItem","content":[{"type":"bulletList","content":[{"type":"listItem","content":[{"type":"paragraph"}]}]}]}]})");
}

void RichTextConverterTest::keepsUnknownContent()
{
    QFETCH(QByteArray, block);
    const auto original =
        adf::parse(R"({"type":"doc","version":1,"content":[{"type":"paragraph"},)" + block +
                   R"(,{"type":"paragraph","content":[{"type":"text","text":"end"}]}]})");
    QVERIFY(original);
    RichTextDocument document;
    QVERIFY(document.load(*original));
    QCOMPARE(document.save(), *original);
}

void RichTextConverterTest::reportsWhatIsEditable()
{
    for (const QString& name : names()) {
        RichTextDocument document;
        const bool safe = document.load(sample(name));
        QStringList locked;
        for (const LockedPart& part : document.lockedParts())
            locked.append(part.name + u" ("_s + part.reason + u')');
        qInfo().noquote() << "SAMPLE |" << name.chopped(5) << '|' << (safe ? "opens" : "READ-ONLY")
                          << '|' << (locked.isEmpty() ? u"all editable"_s : locked.join(u"; "_s));
    }
}

QTEST_MAIN(RichTextConverterTest)
#include "rich_text_converter_test.moc"
