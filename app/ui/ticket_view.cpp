#include "ui/ticket_view.h"

#include "ui/rich_text_editor.h"
#include "ui/state_pane.h"

#include <QApplication>
#include <QDesktopServices>
#include <QElapsedTimer>
#include <QKeyEvent>
#include <QLocale>
#include <QMouseEvent>
#include <QScrollArea>
#include <QScrollBar>
#include <QTimer>

using namespace Qt::StringLiterals;

namespace
{
constexpr qreal messageLine = 1.5;
constexpr std::chrono::milliseconds slowArrange{8};

// Rich text to read, as tall as its content so that the whole ticket scrolls as one page.
class RichTextView : public RichTextEditor
{
public:
    RichTextView(const QJsonObject& content, const theme::TextStyle& style, qreal margin,
                 std::function<void()> openLocked, std::function<void(const QUrl&)> openLink,
                 QWidget* parent)
        : RichTextEditor(parent), m_openLocked(std::move(openLocked)),
          m_openLink(std::move(openLink))
    {
        richText()->setLook(style, margin);
        richText()->setForReading();
        setContent(content);
        setReadOnly(true);
        setTabChangesFocus(true);
        setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        viewport()->setMouseTracking(true);
    }

    // The height all the text needs, without the space Qt adds below it.
    qreal naturalHeight(qreal width)
    {
        const int whole = qCeil(width);
        if (whole != m_width) {
            m_width = whole;
            document()->setTextWidth(whole);
            m_height = richText()->contentHeight();
        }
        return m_height;
    }

    qreal spaceAbove() const
    {
        return richText()->spaceAbove();
    }

    void place(const QRectF& place)
    {
        const qreal top = std::floor(place.top());
        richText()->setTopInset(place.top() - top);
        // Room for all that Qt counts as the text, or it could be scrolled.
        const qreal whole = std::max(place.bottom() - top, document()->size().height());
        setGeometry(qFloor(place.left()), int(top), m_width, qCeil(whole));
        // All of it fits now. The range from before the new size would leave it scrolled.
        verticalScrollBar()->setRange(0, 0);
    }

protected:
    void resizeEvent(QResizeEvent* event) override
    {
        // The text already has this width. QTextEdit would arrange all of it again.
        QAbstractScrollArea::resizeEvent(event);
    }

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
        if (const QUrl link(anchorAt(place)); !link.isEmpty())
            m_openLink(link);
        else if (isLockedAt(place))
            m_openLocked();
    }

private:
    bool isLockedAt(const QPoint& place) const
    {
        return richText()->isLocked(cursorForPosition(place).block());
    }

    std::function<void()> m_openLocked;
    std::function<void(const QUrl&)> m_openLink;
    int m_width = -1;
    qreal m_height = 0;
};

// Knows when the mouse or the keyboard is on a comment, which is when its button shows.
class CommentWidget : public QWidget
{
public:
    using QWidget::QWidget;
    Button* button = nullptr;

protected:
    void enterEvent(QEnterEvent*) override
    {
        if (button)
            button->setLit(true);
    }
    void leaveEvent(QEvent*) override
    {
        if (button)
            button->setLit(false);
    }
};

QString longAge(const QDateTime& time)
{
    const qint64 minutes = time.secsTo(QDateTime::currentDateTime()) / 60;
    if (minutes < 1)
        return CommentEditor::tr("Just now");
    if (minutes < 60)
        return CommentEditor::tr("%1m ago").arg(minutes);
    if (minutes < 24 * 60)
        return CommentEditor::tr("%1h ago").arg(minutes / 60);
    return QLocale().toString(time.toLocalTime(), u"d MMM yyyy, HH:mm"_s);
}

Button* secondary(const QString& name, QWidget* parent)
{
    Button* button = Button::plain(name, parent);
    button->look().line = &theme::Colors::line;
    return button;
}
} // namespace

CommentEditor::CommentEditor(TicketSource& source, const QString& ticket, const Comment& comment,
                             QWidget* parent)
    : QWidget(parent), m_source(source), m_ticket(ticket), m_base(comment),
      m_message(new Label(theme::text::normal, &theme::Colors::muted, this)),
      m_mineTitle(new Label(theme::text::strong, &theme::Colors::text, this)),
      m_editor(new RichTextEditor(this)),
      m_theirsTitle(new Label(theme::text::strong, &theme::Colors::text, this)),
      m_theirs(new RichTextEditor(this)), m_save(Button::primary(tr("Save"), {}, this)),
      m_useTheirs(secondary(tr("Use Jira's version"), this)),
      m_cancel(secondary(tr("Cancel"), this))
{
    m_message->setWrapped(messageLine);
    m_mineTitle->setText(tr("Your version"));
    m_editor->setAccessibleName(tr("Edit comment"));
    m_theirs->setAccessibleName(tr("Version in Jira"));
    for (RichTextEditor* editor : {m_editor, m_theirs}) {
        editor->richText()->setLook(theme::text::comment, theme::page::commentTextMargin);
        new ScrollThumb(editor);
    }
    connect(m_save, &Button::clicked, this, &CommentEditor::save);
    connect(m_useTheirs, &Button::clicked, this, &CommentEditor::useTheirs);
    connect(m_cancel, &Button::clicked, this, &CommentEditor::closed);

    m_message->hide();
    hideConflict();
    if (!m_editor->setContent(comment.body)) {
        showMessage(tr("This comment has content the app cannot edit safely. Open it in Jira to "
                       "change it."),
                    false);
        m_save->setEnabled(false);
    }
    resize(qRound(theme::popup::width), qCeil(naturalHeight(theme::popup::width)));
}

void CommentEditor::setSaveName(const QString& name)
{
    m_save->setText(name);
    m_save->setAccessibleName(name);
    m_save->setContent([name](paint::Row& row, bool) {
        row.text(name, theme::text::primary, theme::colors().side);
    });
}

qreal CommentEditor::naturalHeight(qreal width) const
{
    qreal height = theme::page::editorHeight + theme::gap + theme::bar::controlHeight;
    if (!m_message->isHidden())
        height += m_message->naturalHeight(width) + theme::gap;
    if (!m_theirs->isHidden())
        height += m_mineTitle->naturalHeight(width) + theme::gap;
    return height;
}

void CommentEditor::arrange()
{
    qreal y = 0;
    if (!m_message->isHidden()) {
        const qreal high = m_message->naturalHeight(width());
        m_message->place({0, y, qreal(width()), high});
        y += high + theme::gap;
    }
    const bool hasTheirs = !m_theirs->isHidden();
    const qreal wide = hasTheirs ? (width() - theme::popup::padding) / 2 : width();
    const qreal second = wide + theme::popup::padding;
    if (hasTheirs) {
        const qreal high = m_mineTitle->naturalHeight(wide);
        m_mineTitle->place({0, y, wide, high});
        m_theirsTitle->place({second, y, wide, high});
        y += high + theme::gap;
    }
    const qreal inset = theme::popup::rowPadding;
    const QRectF box(0, y, wide, theme::page::editorHeight);
    m_editor->setGeometry(box.adjusted(inset, 1, -1, -1).toRect());
    m_theirs->setGeometry(box.translated(second, 0).adjusted(inset, 1, -1, -1).toRect());
    y += theme::page::editorHeight + theme::gap;
    qreal left = 0;
    for (Button* button : {m_save, m_useTheirs, m_cancel}) {
        if (button->isHidden())
            continue;
        const qreal natural = button->naturalWidth();
        button->place({left, y, natural, theme::bar::controlHeight});
        left += natural + theme::gap;
    }
    update();
}

void CommentEditor::resizeEvent(QResizeEvent*)
{
    arrange();
}

void CommentEditor::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    const theme::Colors& colors = theme::colors();
    const qreal inset = theme::popup::rowPadding;
    for (const RichTextEditor* editor : {m_editor, m_theirs}) {
        if (editor->isVisible())
            paint::box(painter, QRectF(editor->geometry()).adjusted(-inset, -1, 1, 1),
                       theme::boxRadius, {}, editor == m_editor ? colors.accent : colors.line);
    }
}

void CommentEditor::keyPressEvent(QKeyEvent* event)
{
    const bool isEnter = event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter;
    if (event->key() == Qt::Key_Escape && m_editor->content() == m_base.body)
        emit closed();
    else if (isEnter && event->modifiers() & Qt::ControlModifier && m_save->isEnabled())
        save();
    else
        QWidget::keyPressEvent(event);
}

void CommentEditor::save()
{
    if (m_editor->content() == m_base.body) {
        emit closed();
        return;
    }
    setBusy(true);
    m_source.saveComment(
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
    for (QWidget* widget :
         std::initializer_list<QWidget*>{m_theirs, m_theirsTitle, m_mineTitle, m_useTheirs})
        widget->show();
    setSaveName(tr("Save my version"));
    showMessage(tr("This comment changed in Jira while you were editing. Nothing was "
                   "overwritten. Choose which version to keep, or edit yours first."),
                true);
    m_editor->setFocus();
}

void CommentEditor::hideConflict()
{
    for (QWidget* widget :
         std::initializer_list<QWidget*>{m_theirs, m_theirsTitle, m_mineTitle, m_useTheirs})
        widget->hide();
    setSaveName(tr("Save"));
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
        showMessage(tr("Saving"), false);
}

void CommentEditor::showMessage(const QString& text, bool isError)
{
    m_message->setColor(isError ? &theme::Colors::red : &theme::Colors::muted);
    m_message->setText(text);
    m_message->show();
    arrange();
    emit heightChanged();
}

TicketView::TicketView(TicketSource& source, const QUrl& site, QWidget* parent)
    : QWidget(parent), m_source(source), m_site(site), m_state(new StatePane(this)),
      m_scroll(new QScrollArea(this)), m_settle(new QTimer(this)), m_page(new QWidget),
      m_id(new Picture({}, m_page)),
      m_star(Button::iconButton(tr("Star issue"), u"star"_s, m_page)),
      m_focus(Button::iconButton(tr("Focus mode"), u"maximize-2"_s, m_page)),
      m_title(new Label(theme::text::title, &theme::Colors::text, m_page)), m_more(nullptr),
      m_line(new Picture([](QPainter& painter,
                            const QRectF& place) { painter.fillRect(place, theme::colors().line); },
                         m_page)),
      m_descriptionTitle(new Label(theme::text::section, &theme::Colors::text, m_page)),
      m_noDescription(new Label(theme::text::paragraph, &theme::Colors::muted, m_page)),
      m_commentsTitle(new Label(theme::text::section, &theme::Colors::text, m_page)),
      m_commentCount(new Label(theme::text::count, &theme::Colors::muted, m_page)),
      m_allComments(secondary(tr("See all in Jira"), m_page)), m_writeBox(nullptr)
{
    m_title->setWrapped(theme::titleLine, true);
    m_descriptionTitle->setText(tr("Description"));
    m_noDescription->setText(tr("No description"));
    m_commentsTitle->setText(tr("Comments"));
    m_commentCount->setBox(&theme::Colors::hover);
    m_star->setCheckable(true);
    m_more = new Button(
        {}, {.gap = theme::page::moreGap},
        [this](paint::Row& row, bool) {
            const QColor color = theme::colors().muted;
            row.icon(m_isExpanded ? u"chevron-up"_s : u"chevron-down"_s, theme::icon, color);
            row.text(m_more->text(), theme::text::more, color);
        },
        m_page);

    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_scroll->setFocusPolicy(Qt::NoFocus);
    m_scroll->setWidget(m_page);
    m_page->setAccessibleName(tr("Ticket"));
    m_settle->setSingleShot(true);
    m_settle->setInterval(60);
    connect(m_settle, &QTimer::timeout, this, &TicketView::arrange);
    new ScrollThumb(m_scroll);

    m_writeBox = new Picture(
        [this](QPainter& painter, const QRectF& place) {
            const theme::Colors& colors = theme::colors();
            const bool hasFocus = m_write && m_write->hasFocus();
            paint::box(painter, place, theme::boxRadius, {},
                       hasFocus ? colors.accent : colors.line);
        },
        m_page);
    if (m_source.editing()) {
        m_write = new TextInput(tr("Write a comment\u2026"), m_page);
        m_write->setPlain();
        m_write->setAccessibleName(tr("Comment"));
        m_send = Button::iconButton(tr("Send comment"), u"arrow-up"_s, m_page);
        m_send->look().fill = &theme::Colors::hover;
        m_send->setContent([](paint::Row& row, bool) {
            row.icon(u"arrow-up"_s, theme::icon, theme::colors().text);
        });
        connect(m_send, &Button::clicked, this, &TicketView::sendComment);
        connect(m_write, &QLineEdit::returnPressed, this, &TicketView::sendComment);
        connect(qApp, &QApplication::focusChanged, m_writeBox, qOverload<>(&QWidget::update));
    } else {
        m_writeInJira = new Button(
            tr("Write a comment in Jira"),
            {.padding = theme::page::writePadding,
             .radius = theme::boxRadius,
             .hoverFill = nullptr},
            [](paint::Row& row, bool) {
                row.rightIcon(u"arrow-up"_s, theme::icon, theme::colors().text);
                row.text(tr("Write a comment\u2026"), theme::text::normal, theme::colors().muted);
            },
            m_page);
        m_writeInJira->setToolTip(tr("Opens this ticket in Jira"));
        connect(m_writeInJira, &Button::clicked, this, &TicketView::openInJira);
    }

    connect(m_state, &StatePane::buttonClicked, this, &TicketView::reload);
    connect(m_star, &Button::clicked, this, &TicketView::starClicked);
    connect(m_focus, &Button::clicked, this, &TicketView::focusModeClicked);
    connect(m_allComments, &Button::clicked, this, &TicketView::openInJira);
    connect(m_more, &Button::clicked, this, [this] {
        m_isExpanded = !m_isExpanded;
        buildFields();
        arrange();
    });
    setStarred(false);
    close();
}

void TicketView::open(const QString& key)
{
    if (key == m_key)
        return;
    m_key = key;
    m_isExpanded = false;
    // The ticket on screen stays until the next one is here, so that nothing flashes.
    if (m_scroll->isHidden())
        m_state->show(tr("Loading %1").arg(key));
    reload();
}

void TicketView::close()
{
    ++m_request;
    m_key.clear();
    m_state->show({}, tr("Choose a ticket to read it here"));
    m_scroll->hide();
    m_state->QWidget::show();
}

void TicketView::reload()
{
    if (m_key.isEmpty())
        return;
    m_source.fetchTicket(m_key, this, [this, request = ++m_request](const TicketReply& reply) {
        // The user has opened another ticket since.
        if (request != m_request || isEditing())
            return;
        if (reply.error) {
            m_state->showError(reply.error, tr("%1 did not load").arg(m_key));
            m_scroll->hide();
            m_state->QWidget::show();
        } else {
            show(reply.ticket);
        }
    });
}

QUrl TicketView::address() const
{
    if (m_site.isEmpty())
        return {};
    QUrl page = m_site;
    page.setPath(u"/browse/"_s + m_key);
    return page;
}

void TicketView::openInJira() const
{
    if (const QUrl page = address(); !page.isEmpty())
        QDesktopServices::openUrl(page);
}

void TicketView::focusPage()
{
    m_focus->setFocus(Qt::OtherFocusReason);
}

void TicketView::setStarred(bool isStarred)
{
    m_isStarred = isStarred;
    m_star->setChecked(isStarred);
    m_star->setContent([isStarred](paint::Row& row, bool isLit) {
        const theme::Colors& colors = theme::colors();
        row.icon(u"star"_s, theme::icon,
                 isStarred ? colors.accent
                 : isLit   ? colors.text
                           : colors.muted);
    });
}

bool TicketView::isEditing() const
{
    return m_editor != nullptr;
}

void TicketView::updateColors()
{
    for (RichTextEditor* text : m_page->findChildren<RichTextEditor*>())
        text->updateColors();
}

void TicketView::clear()
{
    m_arrangeTime = {};
    const auto remove = [](QWidget* widget) {
        if (!widget)
            return;
        widget->hide();
        widget->deleteLater();
    };
    remove(std::exchange(m_description, nullptr));
    for (const CommentRow& comment : std::exchange(m_comments, {}))
        remove(comment.row);
}

void TicketView::show(const Ticket& ticket)
{
    const bool isNew = m_ticket.summary.key != ticket.summary.key || m_scroll->isHidden();
    m_ticket = ticket;
    m_id->setAccessibleName(ticket.summary.key);
    m_id->setPaint([summary = ticket.summary](QPainter& painter, const QRectF& place) {
        paint::Row row(&painter, place, theme::list::headerGap);
        const paint::Symbol type = paint::typeSymbol(summary);
        row.icon(type.icon, theme::icon, theme::colors().*type.color);
        row.text(summary.key, theme::text::meta, theme::colors().muted);
    });
    m_title->setText(ticket.summary.title);

    clear();
    if (!ticket.description.isEmpty()) {
        m_description = new RichTextView(
            ticket.description, theme::text::paragraph, theme::page::textMargin,
            [this] { openInJira(); }, [this](const QUrl& link) { emit linkActivated(link); },
            m_page);
        m_description->setAccessibleName(tr("Description"));
    }
    m_noDescription->setVisible(ticket.description.isEmpty());
    buildFields();
    buildComments();
    m_state->hide();
    m_scroll->show();
    arrange();
    if (isNew)
        m_scroll->verticalScrollBar()->setValue(0);
}

void TicketView::addField(const QString& name, QWidget* value,
                          const std::function<void(const QRectF&)>& place)
{
    auto* label = new Label(theme::text::normal, &theme::Colors::muted, m_page);
    label->setText(name);
    label->show();
    value->show();
    m_fields.append({label, value, place});
}

void TicketView::addTextField(const TicketField& field)
{
    auto* value = new Label(theme::text::normal, &theme::Colors::text, m_page);
    value->setText(field.value.isEmpty() ? tr("None") : field.value);
    value->setToolTip(field.value);
    addField(field.name, value, [value](const QRectF& cell) {
        const qreal wide = std::min(value->naturalWidth(), cell.width() - theme::buttonPadding);
        value->place({cell.left() + theme::buttonPadding, cell.top(), wide, cell.height()});
    });
}

void TicketView::buildFields()
{
    for (const Field& field : std::exchange(m_fields, {})) {
        for (QWidget* widget : {static_cast<QWidget*>(field.name), field.value}) {
            widget->hide();
            widget->deleteLater();
        }
    }
    for (Button* action : std::exchange(m_actions, {})) {
        action->hide();
        action->deleteLater();
    }

    const TicketSummary& summary = m_ticket.summary;
    using Kind = TicketEditing::Field;
    const auto add = [this](const QString& name, const QString& value, Kind kind,
                            const Button::Content& content) {
        auto* button = new Button(name + u": "_s + (value.isEmpty() ? tr("None") : value), {},
                                  content, m_page);
        if (!m_source.editing())
            button->setToolTip(tr("Opens this ticket in Jira"));
        connect(button, &Button::clicked, this, [=, this] {
            if (m_source.editing())
                emit fieldClicked(kind, value);
            else
                openInJira();
        });
        addField(name, button, [button](const QRectF& cell) {
            button->place({cell.left(), cell.top(), std::min(button->naturalWidth(), cell.width()),
                           cell.height()});
        });
    };
    add(tr("Status"), summary.status, Kind::Status, [summary](paint::Row& row, bool) {
        row.status(summary.statusGroup);
        row.text(summary.status, theme::text::button, theme::colors().text);
        row.icon(u"chevron-down"_s, theme::page::fieldIcon, theme::colors().text);
    });
    add(tr("Assignee"), summary.assignee, Kind::Assignee, [summary](paint::Row& row, bool) {
        if (!summary.assignee.isEmpty())
            row.avatar(summary.assignee, theme::avatar);
        row.text(summary.assignee.isEmpty() ? tr("Unassigned") : summary.assignee,
                 theme::text::button, theme::colors().text);
    });
    add(tr("Priority"), summary.priority, Kind::Priority, [summary](paint::Row& row, bool) {
        if (!summary.priority.isEmpty()) {
            const paint::Symbol symbol = paint::prioritySymbol(summary.priority);
            row.icon(symbol.icon, theme::page::fieldIcon, theme::colors().*symbol.color);
        }
        row.text(summary.priority.isEmpty() ? tr("None") : summary.priority, theme::text::button,
                 theme::colors().text);
    });

    const QString sprint = m_ticket.sprint.value.isEmpty() ? tr("None") : m_ticket.sprint.value;
    auto* value = new Picture(
        [sprint](QPainter& painter, const QRectF& place) {
            paint::Row row(&painter, place.adjusted(theme::buttonPadding, 0, 0, 0), theme::gap);
            row.icon(u"circle-dashed"_s, theme::page::fieldIcon, theme::colors().text);
            row.text(sprint, theme::text::normal, theme::colors().text);
        },
        m_page);
    value->setAccessibleName(tr("Sprint: %1").arg(sprint));
    addField(m_ticket.sprint.name.isEmpty() ? tr("Sprint") : m_ticket.sprint.name, value,
             [value](const QRectF& cell) { value->place(cell); });

    m_more->setText(m_isExpanded ? tr("Hide details") : tr("More details"));
    m_more->setAccessibleName(m_more->text());
    if (m_isExpanded)
        buildDetails();
}

void TicketView::buildDetails()
{
    for (const TicketField& field : std::as_const(m_ticket.fields))
        addTextField(field);
    const auto add = [this](const QString& name, const QString& hint, auto run) {
        Button* button = secondary(name, m_page);
        button->setToolTip(hint);
        connect(button, &Button::clicked, this, run);
        button->show();
        m_actions.append(button);
    };
    add(tr("History"), {}, [this] { showHistory(); });
    add(tr("Work log"), {}, [this] { showWork(); });
    if (m_site.isEmpty())
        return;
    for (const QString& name : {tr("Attach"), tr("Add subtask"), tr("Link work item")})
        add(name, tr("Opens this ticket in Jira"), [this] { openInJira(); });
}

void TicketView::showHistory()
{
    QList<std::pair<QString, QString>> entries;
    const auto value = [](const QString& words) { return words.isEmpty() ? tr("None") : words; };
    for (const Change& change : std::as_const(m_ticket.history))
        entries.append({change.author + u", "_s + longAge(change.time),
                        tr("%1: %2 to %3")
                            .arg(change.field.first(1).toUpper() + change.field.sliced(1),
                                 value(change.from), value(change.to))});
    // Jira counts changes made together as one.
    emit entriesRequested(tr("History"), entries, m_ticket.changeCount > m_ticket.history.size());
}

void TicketView::showWork()
{
    QList<std::pair<QString, QString>> entries;
    for (const WorkEntry& entry : std::as_const(m_ticket.work))
        entries.append({entry.author + u", "_s + longAge(entry.time),
                        entry.note.isEmpty() ? entry.spent : entry.spent + u", "_s + entry.note});
    emit entriesRequested(tr("Work log"), entries, m_ticket.workCount > m_ticket.work.size());
}

void TicketView::buildComments()
{
    for (const Comment& comment : std::as_const(m_ticket.comments))
        addComment(comment);
    m_commentCount->setText(QString::number(m_ticket.commentCount));
    m_allComments->setVisible(m_ticket.commentCount > m_ticket.comments.size());
}

void TicketView::addComment(const Comment& comment)
{
    auto* row = new CommentWidget(m_page);
    row->setAccessibleName(tr("Comment by %1").arg(comment.author));
    auto* head = new Picture(
        [comment](QPainter& painter, const QRectF& place) {
            const theme::Colors& colors = theme::colors();
            paint::avatar(painter,
                          {place.left(), place.top(), theme::largeAvatar, theme::largeAvatar},
                          comment.author);
            const qreal left = theme::largeAvatar + theme::page::commentGap;
            paint::Row line(
                &painter,
                {place.left() + left, place.top(), place.width() - left, theme::list::titleHeight},
                0);
            line.text(comment.author, theme::text::strong, colors.text);
            line.space(theme::page::timeGap + paint::width(u" "_s, theme::text::normal));
            line.text(longAge(comment.created), theme::text::time, colors.muted);
            if (comment.isLimited) {
                line.space(theme::page::commentGap);
                line.text(tr("Only some people can see this"), theme::text::time, colors.muted);
            }
        },
        row);
    head->setAccessibleName(
        comment.author + u", "_s + longAge(comment.created) +
        (comment.isLimited ? u", "_s + tr("Only some people can see this") : QString()));
    auto* body = new RichTextView(
        comment.body, theme::text::comment, theme::page::commentTextMargin,
        [this] { openInJira(); }, [this](const QUrl& link) { emit linkActivated(link); }, row);
    body->setAccessibleName(tr("Comment by %1").arg(comment.author));
    Button* edit = nullptr;
    if (!comment.isLimited) {
        edit = new Button(
            tr("Edit"), {.isQuiet = true},
            [](paint::Row& line, bool isLit) {
                line.text(tr("Edit"), theme::text::more,
                          isLit ? theme::colors().text : theme::colors().muted);
            },
            row);
        edit->setAccessibleName(tr("Edit comment by %1").arg(comment.author));
        connect(edit, &Button::clicked, this, [=, this] { editComment(comment); });
        row->button = edit;
    }
    const qreal left = theme::largeAvatar + theme::page::commentGap;
    const auto height = [=](qreal width) {
        return std::max<qreal>(theme::largeAvatar, theme::list::titleHeight + body->spaceAbove() +
                                                       body->naturalHeight(width - left) +
                                                       theme::page::commentTextMargin);
    };
    const auto place = [=](const QRectF& area) {
        const QPointF inset = placeWidget(*row, area);
        const QRectF inside(inset, area.size());
        head->place({inside.left(), inside.top(), inside.width(), theme::largeAvatar});
        body->place(inside.adjusted(left, theme::list::titleHeight + body->spaceAbove(), 0, 0));
        if (edit) {
            const qreal wide = edit->naturalWidth();
            const qreal high = theme::nav::footerButton;
            edit->place({inside.right() - wide,
                         inside.top() + (theme::list::titleHeight - high) / 2 + theme::nav::rowGap,
                         wide, high});
            edit->raise();
        }
    };
    row->show();
    m_comments.append({row, comment, height, place});
}

void TicketView::editComment(const Comment& comment)
{
    if (isEditing())
        return;
    m_editor = new CommentEditor(m_source, m_key, comment, m_page);
    m_edited = comment.id;
    for (const CommentRow& row : std::as_const(m_comments)) {
        if (row.comment.id == comment.id)
            row.row->hide();
    }
    m_editor->show();
    arrange();
    m_editor->editor()->setFocus();
    m_scroll->ensureWidgetVisible(m_editor);
    const auto finish = [this] {
        if (!m_editor)
            return;
        // Taken out first, so that the view no longer counts as being edited.
        std::exchange(m_editor, nullptr)->deleteLater();
        m_edited.clear();
        for (const CommentRow& row : std::exchange(m_comments, {})) {
            row.row->hide();
            row.row->deleteLater();
        }
        buildComments();
        arrange();
    };
    connect(m_editor, &CommentEditor::heightChanged, this, &TicketView::arrange);
    connect(m_editor, &CommentEditor::closed, this, finish);
    connect(m_editor, &CommentEditor::saved, this, [this, finish](const Comment& saved) {
        for (Comment& old : m_ticket.comments) {
            if (old.id == saved.id)
                old = saved;
        }
        finish();
    });
}

void TicketView::sendComment()
{
    const QString words = m_write->text().trimmed();
    if (words.isEmpty()) {
        m_write->setFocus();
        return;
    }
    m_source.editing()->addComment(m_key, words);
    m_write->clear();
    emit changed();
}

void TicketView::resizeEvent(QResizeEvent*)
{
    m_state->setGeometry(rect());
    m_scroll->setGeometry(rect());
    // A very long ticket takes longer to arrange than the time between two pictures. While the
    // edge of the list is dragged it follows the pointer, and the words follow when it rests.
    if (m_arrangeTime > slowArrange && QGuiApplication::mouseButtons() != Qt::NoButton)
        m_settle->start();
    else
        arrange();
}

void TicketView::arrange()
{
    if (m_scroll->isHidden())
        return;
    m_settle->stop();
    QElapsedTimer time;
    time.start();
    const qreal all = m_scroll->width();
    // The design changes with the width of the window, not of this page.
    const bool isNarrow = window()->width() <= theme::narrowWidth;
    const bool isCompact = window()->width() <= theme::compactWidth;
    const qreal side = isNarrow ? theme::page::narrowSide : theme::page::side;

    // The row of tools above the page.
    const qreal toolsTop = theme::page::toolsTop;
    qreal right = all - theme::page::toolsRight;
    for (Button* button : {m_focus, m_star}) {
        const qreal size = theme::iconButton;
        button->place({right - size, toolsTop, size, size});
        right -= size + theme::list::headerGap;
    }
    m_id->place({side, toolsTop, std::max<qreal>(0, right - side), theme::iconButton});

    const qreal paper = std::min(all, theme::page::width);
    const qreal left = (all - paper) / 2 + side;
    const qreal width = paper - 2 * side;
    qreal y = toolsTop + theme::iconButton + theme::page::top;
    const qreal titleWidth = std::min(width, theme::page::titleWidth);
    const qreal titleHeight = m_title->naturalHeight(titleWidth);
    m_title->place({left, y, titleWidth, titleHeight});
    y += titleHeight + theme::page::fieldsTop;

    const int pairs = isCompact ? 1 : 2;
    const qreal name = isCompact  ? theme::page::compactFieldName
                       : isNarrow ? theme::page::narrowFieldName
                                  : theme::page::fieldName;
    const qreal cell = (width - pairs * name) / pairs;
    for (qsizetype i = 0; i < m_fields.size(); ++i) {
        const qreal x = left + qreal(i % pairs) * (name + cell);
        const qreal top = y + qreal(i / pairs) * (theme::page::fieldHeight + theme::page::fieldGap);
        m_fields[i].name->place({x, top, name - theme::gap, theme::page::fieldHeight});
        m_fields[i].place({x + name, top, cell, theme::page::fieldHeight});
    }
    const qreal rows = std::ceil(qreal(m_fields.size()) / pairs);
    y += rows * (theme::page::fieldHeight + theme::page::fieldGap) - theme::page::fieldGap +
         theme::page::fieldsBottom;
    if (!m_actions.isEmpty()) {
        qreal x = left;
        for (Button* action : std::as_const(m_actions)) {
            const qreal wide = action->naturalWidth();
            if (x > left && x + wide > left + width) {
                x = left;
                y += theme::bar::controlHeight + theme::gap;
            }
            action->place({x, y, wide, theme::bar::controlHeight});
            x += wide + theme::gap;
        }
        y += theme::bar::controlHeight + theme::page::fieldsBottom;
    }
    m_more->place({left - theme::buttonPadding, y, m_more->naturalWidth(), theme::iconButton});
    y += theme::iconButton + theme::page::lineTop;
    m_line->place({left, y, width, 1});
    y += 1 + theme::page::lineBottom;

    const qreal heading = m_descriptionTitle->naturalHeight(width);
    m_descriptionTitle->place({left, y, width, heading});
    y += heading;
    if (m_description) {
        auto* text = static_cast<RichTextView*>(m_description);
        y += text->spaceAbove();
        const qreal high = text->naturalHeight(width);
        text->place({left, y, width, high});
        y += high;
    } else {
        const qreal high = theme::text::paragraph.size * theme::paragraphLine;
        m_noDescription->place({left, y + theme::page::textMargin, width, high});
        y += high + theme::page::textMargin;
    }

    y += theme::page::activityTop;
    const qreal title = m_commentsTitle->naturalWidth();
    m_commentsTitle->place({left, y, title, heading});
    m_commentCount->place({left + title + theme::gap, y + (heading - theme::countHeight) / 2,
                           m_commentCount->naturalWidth(), theme::countHeight});
    y += heading + theme::page::activityBottom;
    for (const CommentRow& comment : std::as_const(m_comments)) {
        const bool isEdited = m_editor && comment.comment.id == m_edited;
        const qreal high = isEdited ? m_editor->naturalHeight(width) : comment.height(width);
        if (isEdited)
            m_editor->setGeometry(QRectF(left, y, width, high).toAlignedRect());
        else
            comment.place({left, y, width, high});
        y += high + theme::page::commentBottom;
    }
    if (!m_allComments->isHidden()) {
        m_allComments->place({left, y, m_allComments->naturalWidth(), theme::bar::controlHeight});
        y += theme::bar::controlHeight + theme::page::commentBottom;
    }
    const QRectF box(left, y, width, theme::page::writeHeight);
    m_writeBox->place(box);
    if (m_write) {
        const qreal size = theme::iconButton;
        m_send->place({box.right() - theme::page::writeButtonRight - size,
                       box.top() + (box.height() - size) / 2, size, size});
        m_write->setGeometry(QRectF(box.left() + theme::page::writePadding, box.top() + 1,
                                    box.width() - theme::page::writePadding - size -
                                        2 * theme::page::writeButtonRight,
                                    box.height() - 2)
                                 .toRect());
    } else {
        m_writeInJira->place(box);
    }
    y += theme::page::writeHeight + theme::page::bottom;
    m_page->resize(qRound(all), std::max(m_scroll->height(), qCeil(y)));
    m_arrangeTime = std::max(m_arrangeTime, std::chrono::nanoseconds(time.nsecsElapsed()));
}
