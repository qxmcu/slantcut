#pragma once

#include "api/jira_client.h"

#include <QUrl>
#include <QWidget>

class DetailsPane;
class QButtonGroup;
class QLabel;
class QPushButton;
class QScrollArea;
class QStackedWidget;
class QVBoxLayout;
class RichTextEditor;
class StatePane;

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

// One ticket: title, description and activity, with its details on the right.
class TicketView : public QWidget
{
    Q_OBJECT

public:
    // Without a client the view stays empty. The client must outlive this widget.
    TicketView(JiraClient* client, const QUrl& site, QWidget* parent = nullptr);

    void open(const QString& key);
    void close();
    void reload();
    // Draws the open ticket again after a change of theme.
    void refreshLooks();
    QString key() const
    {
        return m_key;
    }
    QUrl address() const;
    // A comment is open for editing, so the ticket must not be replaced.
    bool isEditing() const;

    QByteArray saveLayout() const;
    void restoreLayout(const QByteArray& layout);

private:
    enum class Activity { Comments, History, Work };

    void show(const Ticket& ticket);
    void showActivity(Activity activity);
    // Arranges the page now, so that it is never drawn half finished.
    void settle();
    void addComment(const Comment& comment);
    void addEntry(const QString& author, const QDateTime& time, const QString& text);
    void editComment(QWidget* row, const Comment& comment);
    void openInJira() const;

    JiraClient* m_client;
    QUrl m_site;
    QString m_key;
    Ticket m_ticket;
    int m_request = 0;

    QStackedWidget* m_stack;
    StatePane* m_state;
    QWidget* m_page;
    QScrollArea* m_scroll;
    QLabel* m_place;
    QLabel* m_title;
    QWidget* m_description;
    QVBoxLayout* m_descriptionLayout;
    QButtonGroup* m_tabs;
    QWidget* m_activity = nullptr;
    QVBoxLayout* m_activityLayout;
    DetailsPane* m_details;
};
