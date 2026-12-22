#pragma once

#include "api/jira_client.h"

#include <QWidget>

class QLabel;
class QPushButton;
class RichTextEditor;

// Edits one comment. If it changed in Jira meanwhile, both versions are shown and the user
// chooses. What the user typed is never thrown away.
class CommentEditor : public QWidget
{
    Q_OBJECT

public:
    // The client must outlive this widget.
    CommentEditor(JiraClient& client, const QString& ticket, const Comment& comment,
                  QWidget* parent = nullptr);

    RichTextEditor* editor() const
    {
        return m_editor;
    }

signals:
    void saved(const Comment& comment);
    void closed();

private:
    void save();
    void showConflict(const Comment& theirs);
    void hideConflict();
    void useTheirs();
    void setBusy(bool busy);
    void showMessage(const QString& text, bool isError);

    JiraClient& m_client;
    QString m_ticket;
    Comment m_base;

    QLabel* m_message;
    QLabel* m_mineTitle;
    RichTextEditor* m_editor;
    QWidget* m_theirsPane;
    QLabel* m_theirsTitle;
    RichTextEditor* m_theirs;
    QPushButton* m_save;
    QPushButton* m_useTheirs;
    QPushButton* m_cancel;
};
