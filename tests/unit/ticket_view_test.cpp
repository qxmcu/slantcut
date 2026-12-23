#include "api/jira_client.h"
#include "core/adf_document.h"
#include "fake_jira.h"
#include "ui/rich_text_editor.h"
#include "ui/ticket_view.h"

#include <QPushButton>
#include <QSignalSpy>
#include <QTest>

using namespace Qt::StringLiterals;

namespace
{
QJsonObject body(const QString& words)
{
    return adf::document(
        {QJsonObject{{u"type"_s, u"paragraph"_s}, {u"content"_s, QJsonArray{adf::text(words)}}}});
}

QJsonObject comment(const QString& words)
{
    return {{u"id"_s, u"10001"_s},
            {u"author"_s, QJsonObject{{u"displayName"_s, u"Sample Person"_s}}},
            {u"body"_s, body(words)}};
}
} // namespace

class TicketViewTest : public QObject
{
    Q_OBJECT

private slots:
    void init();
    void savesAnEdit();
    void sendsNothingWithoutAnEdit();
    void showsBothVersionsWhenTheCommentChanged();
    void canKeepJirasVersion();
    void keepsTheTextWhenSavingFails();

private:
    QPushButton* button(const QString& text) const;
    bool isShown(const QString& text) const;
    QJsonObject inJira() const
    {
        return m_jira->comment(u"SLT-1"_s, u"10001"_s);
    }

    std::unique_ptr<FakeJira> m_jira;
    std::unique_ptr<JiraClient> m_client;
    std::unique_ptr<CommentEditor> m_view;
};

void TicketViewTest::init()
{
    m_view.reset();
    m_client.reset();
    m_jira = std::make_unique<FakeJira>();
    QVERIFY(m_jira->listen(QHostAddress::LocalHost));
    m_jira->setComment(u"SLT-1"_s, comment(u"First"_s));
    m_client = std::make_unique<JiraClient>(m_jira->address(), "Basic dGVzdA==");
    m_view = std::make_unique<CommentEditor>(*m_client, u"SLT-1"_s,
                                             Comment{u"10001"_s, {}, {}, body(u"First"_s)});
    m_view->show();
    m_view->editor()->moveCursor(QTextCursor::End);
}

QPushButton* TicketViewTest::button(const QString& text) const
{
    for (QPushButton* candidate : m_view->findChildren<QPushButton*>()) {
        if (candidate->accessibleName() == text && candidate->isVisible())
            return candidate;
    }
    return nullptr;
}

bool TicketViewTest::isShown(const QString& text) const
{
    for (const Label* label : m_view->findChildren<Label*>()) {
        if (label->isVisible() && label->text().contains(text))
            return true;
    }
    return false;
}

void TicketViewTest::savesAnEdit()
{
    QSignalSpy saved(m_view.get(), &CommentEditor::saved);
    QTest::keyClicks(m_view->editor(), u" and more"_s);
    button(u"Save"_s)->click();
    QVERIFY(saved.wait());
    QCOMPARE(inJira()["body"_L1].toObject(), body(u"First and more"_s));
}

void TicketViewTest::sendsNothingWithoutAnEdit()
{
    QSignalSpy closed(m_view.get(), &CommentEditor::closed);
    button(u"Save"_s)->click();
    QCOMPARE(closed.size(), 1);
    QVERIFY(m_jira->requests().isEmpty());
}

void TicketViewTest::showsBothVersionsWhenTheCommentChanged()
{
    QTest::keyClicks(m_view->editor(), u" mine"_s);
    m_jira->setComment(u"SLT-1"_s, comment(u"Theirs"_s));
    button(u"Save"_s)->click();
    QVERIFY(QTest::qWaitFor([&] { return button(u"Save my version"_s) != nullptr; }));

    QCOMPARE(inJira()["body"_L1].toObject(), body(u"Theirs"_s));
    QCOMPARE(m_view->editor()->content(), body(u"First mine"_s));
    QVERIFY(!m_view->editor()->isReadOnly());
    QVERIFY(isShown(u"changed in Jira while you were editing"_s));
    QVERIFY(isShown(u"In Jira now, by Sample Person"_s));
    const QList<RichTextEditor*> editors = m_view->findChildren<RichTextEditor*>();
    QCOMPARE(editors.size(), 2);
    for (const RichTextEditor* editor : editors)
        QVERIFY(editor->isVisible());

    // Another change while the user decides is caught as well.
    m_jira->setComment(u"SLT-1"_s, comment(u"Theirs again"_s));
    button(u"Save my version"_s)->click();
    QTRY_VERIFY(isShown(u"changed in Jira while you were editing"_s));
    QCOMPARE(inJira()["body"_L1].toObject(), body(u"Theirs again"_s));

    QSignalSpy saved(m_view.get(), &CommentEditor::saved);
    button(u"Save my version"_s)->click();
    QVERIFY(saved.wait());
    QCOMPARE(inJira()["body"_L1].toObject(), body(u"First mine"_s));
}

void TicketViewTest::canKeepJirasVersion()
{
    QTest::keyClicks(m_view->editor(), u" mine"_s);
    m_jira->setComment(u"SLT-1"_s, comment(u"Theirs"_s));
    button(u"Save"_s)->click();
    QTRY_VERIFY(button(u"Use Jira's version"_s));
    QSignalSpy saved(m_view.get(), &CommentEditor::saved);
    button(u"Use Jira's version"_s)->click();
    QCOMPARE(saved.size(), 1);
    QCOMPARE(inJira()["body"_L1].toObject(), body(u"Theirs"_s));
}

void TicketViewTest::keepsTheTextWhenSavingFails()
{
    QTest::keyClicks(m_view->editor(), u" mine"_s);
    m_jira->failNext("PUT", {.status = 503});
    button(u"Save"_s)->click();
    QTRY_VERIFY(isShown(u"Not saved."_s));
    QCOMPARE(m_view->editor()->content(), body(u"First mine"_s));
    QVERIFY(!m_view->editor()->isReadOnly());
    QVERIFY(button(u"Save"_s)->isEnabled());
}

QTEST_MAIN(TicketViewTest)
#include "ticket_view_test.moc"
