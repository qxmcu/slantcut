#include "ui/ticket_view.h"

#include "ui/details_pane.h"
#include "ui/rich_text_editor.h"
#include "ui/theme.h"
#include "ui/ticket_list_pane.h"

#include <QAbstractTextDocumentLayout>
#include <QButtonGroup>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QMouseEvent>
#include <QPushButton>
#include <QScrollArea>
#include <QSplitter>
#include <QStackedWidget>
#include <QTextBlock>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;

namespace
{
// Rich text to read, as tall as its content so that the whole ticket scrolls as one page.
class RichTextView : public RichTextEditor
{
public:
    RichTextView(const QJsonObject& content, std::function<void()> openInJira, QWidget* parent)
        : RichTextEditor(parent), m_openInJira(std::move(openInJira))
    {
        setContent(content);
        setReadOnly(true);
        setTabChangesFocus(true);
        setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        viewport()->setMouseTracking(true);
        QSizePolicy policy(QSizePolicy::Expanding, QSizePolicy::Preferred);
        policy.setHeightForWidth(true);
        setSizePolicy(policy);
    }

    // Qt asks for the height while it arranges the page, so that the rows, the page and its
    // scroll bar always agree on it.
    int heightForWidth(int width) const override
    {
        if (width == m_measuredWidth)
            return m_measuredHeight;
        const qreal shownWidth = document()->textWidth();
        document()->setTextWidth(width);
        // Qt lays out text in steps and reports the height so far. Asking where the last block
        // is makes it finish first.
        const QAbstractTextDocumentLayout* layout = document()->documentLayout();
        const qreal lastLine = layout->blockBoundingRect(document()->lastBlock()).bottom();
        m_measuredWidth = width;
        m_measuredHeight = qCeil(std::max(lastLine, layout->documentSize().height()));
        document()->setTextWidth(shownWidth);
        return m_measuredHeight;
    }

    QSize sizeHint() const override
    {
        return {theme::ticketWidth, heightForWidth(theme::ticketWidth)};
    }

    QSize minimumSizeHint() const override
    {
        return {0, 0};
    }

protected:
    void wheelEvent(QWheelEvent* event) override
    {
        event->ignore();
    }

    void mouseMoveEvent(QMouseEvent* event) override
    {
        RichTextEditor::mouseMoveEvent(event);
        const QPoint place = event->position().toPoint();
        const bool canOpen = !anchorAt(place).isEmpty() || isLockedAt(place);
        viewport()->setCursor(canOpen ? Qt::PointingHandCursor : Qt::IBeamCursor);
    }

    void mouseReleaseEvent(QMouseEvent* event) override
    {
        RichTextEditor::mouseReleaseEvent(event);
        if (event->button() != Qt::LeftButton || textCursor().hasSelection())
            return;
        const QPoint place = event->position().toPoint();
        const QUrl link(anchorAt(place));
        // Other kinds of address could start programs on this computer.
        static const QStringList safe{u"https"_s, u"http"_s, u"mailto"_s};
        if (safe.contains(link.scheme()))
            QDesktopServices::openUrl(link);
        else if (isLockedAt(place))
            m_openInJira();
    }

private:
    bool isLockedAt(const QPoint& place) const
    {
        return richText()->isLocked(cursorForPosition(place).block());
    }

    std::function<void()> m_openInJira;
    mutable int m_measuredWidth = -1;
    mutable int m_measuredHeight = 0;
};

QString longAge(const QDateTime& time)
{
    const qint64 minutes = time.secsTo(QDateTime::currentDateTime()) / 60;
    if (minutes < 1)
        return CommentEditor::tr("just now");
    if (minutes < 60)
        return CommentEditor::tr("%1 min ago").arg(minutes);
    if (minutes < 24 * 60) {
        const qint64 hours = minutes / 60;
        return hours == 1 ? CommentEditor::tr("1 hour ago")
                          : CommentEditor::tr("%1 hours ago").arg(hours);
    }
    return QLocale().toString(time.toLocalTime(), u"d MMM yyyy, HH:mm"_s);
}

QHBoxLayout* authorLine(QWidget* parent, const QString& author, const QDateTime& time)
{
    auto* name = new QLabel(author, parent);
    name->setTextFormat(Qt::PlainText);
    name->setFont(theme::textFont(theme::normalText, QFont::DemiBold));
    auto* age = new QLabel(longAge(time), parent);
    age->setProperty(theme::look, u"secondary"_s);
    age->setFont(theme::numberFont(theme::smallText));
    auto* line = new QHBoxLayout;
    line->setSpacing(theme::space8);
    line->addWidget(name);
    line->addWidget(age);
    line->addStretch();
    return line;
}

void clear(QLayout* layout)
{
    while (QLayoutItem* item = layout->takeAt(0)) {
        if (QWidget* widget = item->widget()) {
            widget->hide();
            widget->deleteLater();
        }
        delete item;
    }
}
} // namespace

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
    m_editor->setMinimumHeight(theme::editorHeight);
    m_save->setProperty(theme::look, u"main"_s);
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

TicketView::TicketView(JiraClient* client, const QUrl& site, QWidget* parent)
    : QWidget(parent), m_client(client), m_site(site), m_stack(new QStackedWidget(this)),
      m_state(new StatePane(this)), m_page(new QSplitter(this)), m_scroll(new QScrollArea(m_page)),
      m_place(new QLabel(this)), m_title(new QLabel(this)), m_description(new QWidget(this)),
      m_descriptionLayout(new QVBoxLayout(m_description)), m_tabs(new QButtonGroup(this)),
      m_activityLayout(nullptr), m_details(new DetailsPane(m_page))
{
    setProperty(theme::look, u"pane"_s);
    setAttribute(Qt::WA_StyledBackground);

    m_place->setProperty(theme::look, u"secondary"_s);
    m_place->setFont(theme::numberFont(theme::smallText));
    m_place->setTextFormat(Qt::PlainText);
    m_place->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_title->setFont(theme::headingFont(theme::titleText));
    m_title->setTextFormat(Qt::PlainText);
    m_title->setWordWrap(true);
    m_title->setTextInteractionFlags(Qt::TextSelectableByMouse);

    auto* content = new QWidget(m_scroll);
    content->setProperty(theme::look, u"pane"_s);
    auto* layout = new QVBoxLayout(content);
    // The buttons start further left than the text, so that their words line up with it.
    layout->setContentsMargins(theme::space12, theme::space16, theme::space24, theme::space32);
    layout->setSpacing(theme::space8);
    auto* top = new QVBoxLayout;
    top->setContentsMargins(theme::space12, 0, 0, 0);
    top->setSpacing(theme::space8);
    top->addWidget(m_place);
    top->addWidget(m_title);
    layout->addLayout(top);

    auto* actions = new QHBoxLayout;
    actions->setContentsMargins(0, 0, 0, theme::space8);
    actions->setSpacing(theme::space4);
    for (const QString& name : {tr("Attach"), tr("Add subtask"), tr("Link work item")}) {
        auto* button = new QPushButton(name, content);
        button->setToolTip(tr("Opens this ticket in Jira"));
        connect(button, &QPushButton::clicked, this, &TicketView::openInJira);
        actions->addWidget(button);
    }
    actions->addStretch();
    layout->addLayout(actions);
    auto* body = new QVBoxLayout;
    body->setContentsMargins(theme::space12, 0, 0, 0);
    body->setSpacing(theme::space8);
    layout->addLayout(body);

    const auto heading = [&](const QString& words) {
        auto* label = new QLabel(words, content);
        label->setFont(theme::headingFont(theme::bodyText));
        body->addWidget(label);
    };
    heading(tr("Description"));
    m_descriptionLayout->setContentsMargins(0, 0, 0, theme::space16);
    body->addWidget(m_description);

    heading(tr("Activity"));
    auto* tabs = new QHBoxLayout;
    tabs->setSpacing(theme::space16);
    int number = 0;
    for (const QString& name : {tr("Comments"), tr("History"), tr("Work log")}) {
        auto* tab = new QPushButton(name, content);
        tab->setProperty(theme::look, u"tab"_s);
        tab->setCheckable(true);
        m_tabs->addButton(tab, number++);
        tabs->addWidget(tab);
    }
    tabs->addStretch();
    body->addLayout(tabs);
    m_activity = new QWidget(content);
    m_activityLayout = new QVBoxLayout(m_activity);
    m_activityLayout->setContentsMargins(0, theme::space8, 0, 0);
    m_activityLayout->setSpacing(theme::space16);
    body->addWidget(m_activity);
    layout->addStretch();

    m_scroll->setWidget(content);
    m_scroll->setWidgetResizable(true);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_scroll->setMinimumWidth(theme::smallestPane * 2);

    auto* splitter = static_cast<QSplitter*>(m_page);
    splitter->setHandleWidth(1);
    splitter->setChildrenCollapsible(false);
    splitter->addWidget(m_scroll);
    splitter->addWidget(m_details);
    splitter->setStretchFactor(0, 1);
    splitter->setSizes({theme::ticketWidth, theme::detailsWidth});

    m_stack->addWidget(m_state);
    m_stack->addWidget(m_page);
    auto* all = new QVBoxLayout(this);
    all->setContentsMargins(0, 0, 0, 0);
    all->addWidget(m_stack);

    connect(m_tabs, &QButtonGroup::idClicked, this, [this](int id) {
        if (!isEditing())
            showActivity(Activity(id));
    });
    connect(m_state, &StatePane::buttonClicked, this, &TicketView::reload);
    connect(m_details, &DetailsPane::editClicked, this, &TicketView::openInJira);
    close();
}

void TicketView::open(const QString& key)
{
    if (key == m_key)
        return;
    m_key = key;
    m_state->show(tr("Loading %1").arg(key));
    m_stack->setCurrentWidget(m_state);
    reload();
}

void TicketView::close()
{
    ++m_request;
    m_key.clear();
    m_state->show({}, tr("Choose a ticket to read it here"));
    m_stack->setCurrentWidget(m_state);
}

void TicketView::reload()
{
    if (!m_client || m_key.isEmpty())
        return;
    m_client->fetchTicket(m_key, this, [this, request = ++m_request](const TicketReply& reply) {
        // The user has opened another ticket since.
        if (request != m_request || isEditing())
            return;
        if (reply.error) {
            m_state->showError(reply.error, tr("%1 did not load").arg(m_key));
            m_stack->setCurrentWidget(m_state);
        } else {
            show(reply.ticket);
        }
    });
}

void TicketView::refreshLooks()
{
    if (m_stack->currentWidget() == m_page && !isEditing())
        show(m_ticket);
}

QUrl TicketView::address() const
{
    QUrl page = m_site;
    page.setPath(u"/browse/"_s + m_key);
    return page;
}

void TicketView::openInJira() const
{
    QDesktopServices::openUrl(address());
}

bool TicketView::isEditing() const
{
    return m_activity->findChild<CommentEditor*>() != nullptr;
}

QByteArray TicketView::saveLayout() const
{
    return static_cast<const QSplitter*>(m_page)->saveState();
}

void TicketView::restoreLayout(const QByteArray& layout)
{
    static_cast<QSplitter*>(m_page)->restoreState(layout);
}

void TicketView::show(const Ticket& ticket)
{
    const bool isNew = m_ticket.summary.key != ticket.summary.key;
    m_ticket = ticket;
    m_place->setText(ticket.summary.space + u"  /  "_s + ticket.summary.key);
    m_title->setText(ticket.summary.title);

    clear(m_descriptionLayout);
    if (ticket.description.isEmpty()) {
        auto* none = new QLabel(tr("No description"), m_description);
        none->setProperty(theme::look, u"secondary"_s);
        m_descriptionLayout->addWidget(none);
    } else {
        auto* text = new RichTextView(ticket.description, [this] { openInJira(); }, m_description);
        text->setAccessibleName(tr("Description"));
        m_descriptionLayout->addWidget(text);
    }
    m_details->show(ticket);
    m_stack->setCurrentWidget(m_page);
    showActivity(isNew ? Activity::Comments : Activity(m_tabs->checkedId()));
    if (isNew)
        m_scroll->ensureVisible(0, 0);
}

void TicketView::showActivity(Activity activity)
{
    m_tabs->button(int(activity))->setChecked(true);
    clear(m_activityLayout);
    qsizetype shown = 0;
    int total = 0;
    QString none;
    switch (activity) {
    case Activity::Comments: {
        auto* write = new QPushButton(tr("Add a comment"), m_activity);
        write->setProperty(theme::look, u"input"_s);
        write->setToolTip(tr("Opens this ticket in Jira"));
        connect(write, &QPushButton::clicked, this, &TicketView::openInJira);
        m_activityLayout->addWidget(write);
        // The newest first, like Jira.
        for (auto comment = m_ticket.comments.crbegin(); comment != m_ticket.comments.crend();
             ++comment)
            addComment(*comment);
        shown = m_ticket.comments.size();
        total = m_ticket.commentCount;
        break;
    }
    case Activity::History:
        for (const Change& change : m_ticket.history) {
            const auto value = [](const QString& words) {
                return words.isEmpty() ? tr("None") : words;
            };
            addEntry(change.author, change.time,
                     tr("%1: %2 to %3")
                         .arg(change.field.first(1).toUpper() + change.field.sliced(1),
                              value(change.from), value(change.to)));
        }
        shown = m_ticket.history.size();
        // Jira counts changes made together as one.
        total = m_ticket.changeCount;
        none = tr("Nothing has changed yet");
        break;
    case Activity::Work:
        for (const WorkEntry& entry : m_ticket.work) {
            addEntry(entry.author, entry.time,
                     entry.note.isEmpty() ? entry.spent : entry.spent + u", "_s + entry.note);
        }
        shown = m_ticket.work.size();
        total = m_ticket.workCount;
        none = tr("No work logged");
        break;
    }
    if (shown == 0 && !none.isEmpty()) {
        auto* label = new QLabel(none, m_activity);
        label->setProperty(theme::look, u"secondary"_s);
        m_activityLayout->addWidget(label);
    }
    if (total > shown) {
        auto* more = new QPushButton(tr("See all in Jira"), m_activity);
        connect(more, &QPushButton::clicked, this, &TicketView::openInJira);
        m_activityLayout->addWidget(more, 0, Qt::AlignLeft);
    }
    settle();
}

void TicketView::settle()
{
    for (QLayout* layout :
         {static_cast<QLayout*>(m_descriptionLayout), static_cast<QLayout*>(m_activityLayout)}) {
        for (int i = 0; i < layout->count(); ++i) {
            // Qt would show new widgets a moment later and leave no room for them until then.
            if (QWidget* widget = layout->itemAt(i)->widget())
                widget->show();
        }
    }
    QCoreApplication::sendPostedEvents(nullptr, QEvent::LayoutRequest);
}

void TicketView::addComment(const Comment& comment)
{
    auto* row = new QWidget(m_activity);
    auto* layout = new QVBoxLayout(row);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(theme::space4);
    QHBoxLayout* line = authorLine(row, comment.author, comment.created);
    if (comment.isLimited) {
        auto* limited = new QLabel(tr("Only some people can see this"), row);
        limited->setProperty(theme::look, u"secondary"_s);
        limited->setFont(theme::textFont(theme::smallText));
        line->addWidget(limited);
    } else {
        auto* edit = new QPushButton(tr("Edit"), row);
        edit->setProperty(theme::look, u"flush"_s);
        edit->setAccessibleName(tr("Edit comment by %1").arg(comment.author));
        connect(edit, &QPushButton::clicked, this, [=, this] { editComment(row, comment); });
        line->addWidget(edit);
    }
    layout->addLayout(line);
    auto* body = new RichTextView(comment.body, [this] { openInJira(); }, row);
    body->setAccessibleName(tr("Comment by %1").arg(comment.author));
    layout->addWidget(body);
    m_activityLayout->addWidget(row);
}

void TicketView::addEntry(const QString& author, const QDateTime& time, const QString& text)
{
    auto* row = new QWidget(m_activity);
    auto* layout = new QVBoxLayout(row);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(theme::space4);
    layout->addLayout(authorLine(row, author, time));
    auto* words = new QLabel(text, row);
    words->setTextFormat(Qt::PlainText);
    words->setWordWrap(true);
    layout->addWidget(words);
    m_activityLayout->addWidget(row);
}

void TicketView::editComment(QWidget* row, const Comment& comment)
{
    if (isEditing())
        return;
    auto* editor = new CommentEditor(*m_client, m_key, comment, m_activity);
    m_activityLayout->replaceWidget(row, editor);
    row->hide();
    row->deleteLater();
    editor->editor()->setFocus();
    const auto finish = [this, editor] {
        // Taken out first, so that the view no longer counts as being edited.
        editor->setParent(nullptr);
        editor->deleteLater();
        showActivity(Activity::Comments);
    };
    connect(editor, &CommentEditor::closed, this, finish);
    connect(editor, &CommentEditor::saved, this, [this, finish](const Comment& saved) {
        for (Comment& old : m_ticket.comments) {
            if (old.id == saved.id)
                old = saved;
        }
        finish();
    });
}
