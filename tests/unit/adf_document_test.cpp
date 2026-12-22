#include "core/adf_document.h"

#include <QJsonDocument>
#include <QTest>

using namespace Qt::StringLiterals;

class AdfDocumentTest : public QObject
{
    Q_OBJECT

private slots:
    void refusesWhatIsNotADocument_data();
    void refusesWhatIsNotADocument();
    void joinsTextWithTheSameMarks();
    void givesCopiesNewIds();
    void readsPlainText();
    void knowsWhatJiraAllowsInside();
};

void AdfDocumentTest::refusesWhatIsNotADocument_data()
{
    QTest::addColumn<QByteArray>("json");
    QTest::newRow("empty") << QByteArray();
    QTest::newRow("cut off") << QByteArray(R"({"type":"doc","version":1,"content":[)");
    QTest::newRow("other type") << QByteArray(R"({"type":"page","version":1,"content":[]})");
    QTest::newRow("newer version") << QByteArray(R"({"type":"doc","version":2,"content":[]})");
    QTest::newRow("no content") << QByteArray(R"({"type":"doc","version":1})");
}

void AdfDocumentTest::refusesWhatIsNotADocument()
{
    QFETCH(QByteArray, json);
    QVERIFY(!adf::parse(json));
}

void AdfDocumentTest::joinsTextWithTheSameMarks()
{
    const QJsonArray bold{QJsonObject{{u"type"_s, u"strong"_s}}};
    const QJsonArray joined = adf::joinedText(
        {adf::text(u"a"_s), adf::text(u"b"_s), adf::text(QString()), adf::text(u"c"_s, bold)});
    QCOMPARE(joined, QJsonArray({adf::text(u"ab"_s), adf::text(u"c"_s, bold)}));
}

void AdfDocumentTest::givesCopiesNewIds()
{
    const QJsonObject task{
        {u"type"_s, u"taskItem"_s},
        {u"attrs"_s, QJsonObject{{u"localId"_s, u"1"_s}, {u"state"_s, u"TODO"_s}}}};
    const QJsonObject copy = adf::asNewNode(task);
    QVERIFY(copy["attrs"_L1].toObject()["localId"_L1].toString().size() == 36);
    QCOMPARE(copy["attrs"_L1].toObject()["state"_L1].toString(), u"TODO"_s);

    const QJsonObject paragraph{{u"type"_s, u"paragraph"_s},
                                {u"attrs"_s, QJsonObject{{u"localId"_s, u"1"_s}}}};
    const QJsonObject bare{{u"type"_s, u"paragraph"_s}};
    QCOMPARE(adf::asNewNode(paragraph), bare);
    QCOMPARE(adf::asNewNode(bare), bare);
}

void AdfDocumentTest::readsPlainText()
{
    const auto document = adf::parse(
        R"({"type":"doc","version":1,"content":[
            {"type":"paragraph","content":[{"type":"text","text":"Hi "},
                {"type":"mention","attrs":{"id":"1","text":"@Sample Person"}},
                {"type":"hardBreak"},
                {"type":"date","attrs":{"timestamp":"1799107200000"}}]},
            {"type":"codeBlock","content":[{"type":"text","text":"a\nb"}]}]})");
    QVERIFY(document);
    QCOMPARE(adf::plainText(*document), u"Hi @Sample Person\n2027-01-05\na\nb"_s);
}

void AdfDocumentTest::knowsWhatJiraAllowsInside()
{
    QVERIFY(adf::fits(u"listItem"_s, u"bulletList"_s));
    QVERIFY(!adf::fits(u"listItem"_s, u"heading"_s));
    QVERIFY(!adf::fits(u"blockquote"_s, u"panel"_s));
    QVERIFY(!adf::fits(u"tableCell"_s, u"table"_s));
    QVERIFY(adf::fits(u"doc"_s, u"somethingNew"_s));
    QVERIFY(!adf::fits(u"doc"_s, u"text"_s));
}

QTEST_GUILESS_MAIN(AdfDocumentTest)
#include "adf_document_test.moc"
