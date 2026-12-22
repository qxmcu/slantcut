#include "ui/ticket_view.h"

#include "ui/rich_text_editor.h"
#include "ui/theme.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

CommentEditor::CommentEditor(JiraClient& client, const QString& ticket, const Comment& comment,
                             QWidget* parent)
    : QWidget(parent), m_client(client), m_ticket(ticket), m_base(comment),
      m_message(new QLabel(this)), m_mineTitle(new QLabel(tr("Your version"), this)),
      m_editor(new RichTextEditor(this)), m_theirsPane(new QWidget(this)),
      m_theirsTitle(new QLabel(m_theirsPane)), m_theirs(new RichTextEditor(m_theirsPane)),
      m_save(new QPushButton(tr("Save"), this)),
      m_useTheirs(new QPushButton(tr("Use Jira's version"), this)),
      m_cancel(new QPushButton(tr("Cancel"), this))
{
    m_message->setWordWrap(true);
    m_message->setAccessibleName(tr("Comment status"));
    m_editor->setAccessibleName(tr("Edit comment"));
    m_theirs->setAccessibleName(tr("Version in Jira"));

    auto* mine = new QVBoxLayout;
    mine->setSpacing(theme::space8);
    mine->addWidget(m_mineTitle);
    mine->addWidget(m_editor, 1);
    auto* theirs = new QVBoxLayout(m_theirsPane);
    theirs->setContentsMargins(0, 0, 0, 0);
    theirs->setSpacing(theme::space8);
    theirs->addWidget(m_theirsTitle);
    theirs->addWidget(m_theirs, 1);
    auto* versions = new QHBoxLayout;
    versions->setSpacing(theme::space24);
    versions->addLayout(mine, 1);
    versions->addWidget(m_theirsPane, 1);
    auto* buttons = new QHBoxLayout;
    buttons->setSpacing(theme::space8);
    buttons->addWidget(m_save);
    buttons->addWidget(m_useTheirs);
    buttons->addWidget(m_cancel);
    buttons->addStretch();
    auto* all = new QVBoxLayout(this);
    all->setContentsMargins(theme::space16, theme::space16, theme::space16, theme::space16);
    all->setSpacing(theme::space12);
    all->addWidget(m_message);
    all->addLayout(versions, 1);
    all->addLayout(buttons);

    connect(m_save, &QPushButton::clicked, this, &CommentEditor::save);
    connect(m_useTheirs, &QPushButton::clicked, this, &CommentEditor::useTheirs);
    connect(m_cancel, &QPushButton::clicked, this, &CommentEditor::closed);

    hideConflict();
    if (m_editor->setContent(comment.body)) {
        m_message->hide();
    } else {
        showMessage(tr("This comment has content the app cannot edit safely. Open it in Jira to "
                       "change it."),
                    false);
        m_save->setEnabled(false);
    }
}

void CommentEditor::save()
{
    if (m_editor->content() == m_base.body) {
        emit closed();
        return;
    }
    setBusy(true);
    m_client.saveComment(
        m_ticket, m_base, m_editor->content(), this, [this](const SaveCommentReply& reply) {
            setBusy(false);
            switch (reply.result) {
            case SaveCommentReply::Result::Saved:
                m_base = reply.comment;
                hideConflict();
                m_message->hide();
                emit saved(reply.comment);
                break;
            case SaveCommentReply::Result::ChangedInJira:
                showConflict(reply.comment);
                break;
            case SaveCommentReply::Result::Failed:
                showMessage(tr("Not saved. %1 Your text is still here.").arg(reply.error.message),
                            true);
                break;
            }
        });
}

void CommentEditor::showConflict(const Comment& theirs)
{
    // Saving again now means the user has seen this version and chose their own.
    m_base = theirs;
    m_theirs->setContent(theirs.body);
    m_theirs->setReadOnly(true);
    m_theirsTitle->setText(theirs.author.isEmpty() ? tr("In Jira now")
                                                   : tr("In Jira now, by %1").arg(theirs.author));
    m_theirsPane->show();
    m_mineTitle->show();
    m_useTheirs->show();
    m_save->setText(tr("Save my version"));
    showMessage(tr("This comment changed in Jira while you were editing. Nothing was "
                   "overwritten. Choose which version to keep, or edit yours first."),
                true);
    m_editor->setFocus();
}

void CommentEditor::hideConflict()
{
    m_theirsPane->hide();
    m_mineTitle->hide();
    m_useTheirs->hide();
    m_save->setText(tr("Save"));
}

void CommentEditor::useTheirs()
{
    emit saved(m_base);
    emit closed();
}

void CommentEditor::setBusy(bool busy)
{
    m_save->setEnabled(!busy);
    m_useTheirs->setEnabled(!busy);
    m_editor->setReadOnly(busy);
    if (busy)
        showMessage(tr("Saving..."), false);
}

void CommentEditor::showMessage(const QString& text, bool isError)
{
    QPalette colors = m_message->palette();
    colors.setColor(QPalette::WindowText,
                    isError ? theme::colors().danger : theme::colors().secondaryText);
    m_message->setPalette(colors);
    m_message->setText(text);
    m_message->show();
}
