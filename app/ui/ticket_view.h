#pragma once

#include "api/ticket_source.h"
#include "ui/controls.h"

#include <QUrl>
#include <QWidget>
#include <chrono>

class QScrollArea;
class RichTextEditor;
class StatePane;

// Edits one comment. If it changed in Jira meanwhile, both versions are shown and the user
// chooses. What the user typed is never thrown away.
class CommentEditor : public QWidget
{
    Q_OBJECT

public:
    // The source must outlive this widget.
    CommentEditor(TicketSource& source, const QString& ticket, const Comment& comment,
                  QWidget* parent = nullptr);

    RichTextEditor* editor() const
    {
        return m_editor;
    }
    qreal naturalHeight(qreal width) const;

signals:
    void saved(const Comment& comment);
    void closed();
    void heightChanged();

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;

private:
    void save();
    void showConflict(const Comment& theirs);
    void hideConflict();
    void useTheirs();
    void setBusy(bool busy);
    void showMessage(const QString& text, bool isError);
    void setSaveName(const QString& name);
    void arrange();

    TicketSource& m_source;
    QString m_ticket;
    Comment m_base;

    Label* m_message;
    Label* m_mineTitle;
    RichTextEditor* m_editor;
    Label* m_theirsTitle;
    RichTextEditor* m_theirs;
    Button* m_save;
    Button* m_useTheirs;
    Button* m_cancel;
};

// One ticket: title, fields, description and comments.
class TicketView : public QWidget
{
    Q_OBJECT

public:
    // The source must outlive this widget. Without a site there is no page to open in Jira.
    TicketView(TicketSource& source, const QUrl& site, QWidget* parent = nullptr);

    void open(const QString& key);
    void close();
    void reload();
    QString key() const
    {
        return m_key;
    }
    QUrl address() const;
    // For the keyboard when the list is hidden.
    void focusPage();
    void setStarred(bool isStarred);
    // A comment is open for editing, so the ticket must not be replaced.
    bool isEditing() const;
    // Applies the colours of the theme to the open texts.
    void updateColors();

signals:
    void starClicked();
    void focusModeClicked();
    // Asks for another value. Only when the source can be edited.
    void fieldClicked(TicketEditing::Field field, const QString& current);
    void changed();
    void linkActivated(const QUrl& link);
    // History and logged work: who and when, then what.
    void entriesRequested(const QString& title, const QList<std::pair<QString, QString>>& entries,
                          bool hasMore);

protected:
    void resizeEvent(QResizeEvent* event) override;

private:
    struct Field {
        Label* name;
        QWidget* value;
        // Puts the value into its cell.
        std::function<void(const QRectF& cell)> place;
    };
    struct CommentRow {
        QWidget* row;
        Comment comment;
        std::function<qreal(qreal width)> height;
        std::function<void(const QRectF& place)> place;
    };

    void show(const Ticket& ticket);
    void clear();
    void buildFields();
    void buildDetails();
    void buildComments();
    void addField(const QString& name, QWidget* value,
                  const std::function<void(const QRectF&)>& place);
    void addTextField(const TicketField& field);
    void addComment(const Comment& comment);
    void editComment(const Comment& comment);
    void sendComment();
    void openInJira() const;
    void showHistory();
    void showWork();
    // Puts everything in its place at once, so that the page is never drawn half finished.
    void arrange();

    TicketSource& m_source;
    QUrl m_site;
    QString m_key;
    Ticket m_ticket;
    int m_request = 0;
    bool m_isExpanded = false;
    bool m_isStarred = false;

    StatePane* m_state;
    QScrollArea* m_scroll;
    class QTimer* m_settle;
    // The longest this ticket took so far.
    std::chrono::nanoseconds m_arrangeTime{0};
    QWidget* m_page;
    Picture* m_id;
    Button* m_star;
    Button* m_focus;
    Label* m_title;
    QList<Field> m_fields;
    QList<Button*> m_actions;
    Button* m_more;
    Picture* m_line;
    Label* m_descriptionTitle;
    Label* m_noDescription;
    RichTextEditor* m_description = nullptr;
    Label* m_commentsTitle;
    Label* m_commentCount;
    QList<CommentRow> m_comments;
    CommentEditor* m_editor = nullptr;
    QString m_edited;
    Button* m_allComments;
    // Where a comment is written, or a button to Jira when that is not possible here.
    TextInput* m_write = nullptr;
    Button* m_send = nullptr;
    Button* m_writeInJira = nullptr;
    Picture* m_writeBox;
};
