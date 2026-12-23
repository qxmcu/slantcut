#pragma once

#include "ui/painting.h"

#include <QLineEdit>
#include <QPushButton>
#include <QScrollBar>
#include <functional>

class QAbstractScrollArea;

// Widgets sit on whole pixels, but the design has half ones. Gives the widget the whole pixels
// around the place and returns where the place starts inside it.
QPointF placeWidget(QWidget& widget, const QRectF& place);

// A button that draws its own content, so that it looks the same on every system and follows a
// change of theme by being drawn again.
class Button : public QPushButton
{
    Q_OBJECT

public:
    using Content = std::function<void(paint::Row& row, bool isLit)>;

    struct Look {
        qreal padding = theme::buttonPadding;
        qreal gap = theme::gap;
        qreal radius = theme::radius;
        // Nothing is drawn for a colour that is not set.
        theme::Role fill = nullptr;
        theme::Role hoverFill = &theme::Colors::hover;
        theme::Role line = nullptr;
        // Invisible until the mouse or the keyboard reaches it.
        bool isQuiet = false;
        // Lighter under the mouse instead of another colour.
        bool brightens = false;
    };

    // The name is what screen readers say.
    Button(const QString& name, const Look& look, Content content, QWidget* parent);

    static Button* iconButton(const QString& name, const QString& icon, QWidget* parent);
    static Button* primary(const QString& name, const QString& icon, QWidget* parent);
    static Button* plain(const QString& name, QWidget* parent);

    Look& look()
    {
        return m_look;
    }
    void setContent(Content content);
    qreal naturalWidth() const;
    void place(const QRectF& place);
    // Something around it, such as its row, is under the mouse.
    void setLit(bool lit);

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override
    {
        return sizeHint();
    }

protected:
    void paintEvent(QPaintEvent* event) override;
    void focusInEvent(QFocusEvent* event) override;
    void focusOutEvent(QFocusEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void enterEvent(QEnterEvent* event) override;
    void leaveEvent(QEvent* event) override;

private:
    Look m_look;
    Content m_content;
    QPointF m_corner;
    QSizeF m_size;
    bool m_isLit = false;
    bool m_showsFocus = false;
};

// Words that follow the theme.
class Label : public QWidget
{
    Q_OBJECT
    Q_PROPERTY(QString text READ text WRITE setText)

public:
    Label(const theme::TextStyle& style, theme::Role color, QWidget* parent);

    QString text() const
    {
        return m_text;
    }
    void setText(const QString& words);
    void setColor(theme::Role color);
    // Breaks into lines of this height, a multiple of the text size.
    void setWrapped(qreal lineHeight, bool balanced = false);
    void setAlignment(Qt::Alignment alignment);
    // Draws a rounded box behind the words.
    void setBox(theme::Role fill);
    qreal naturalWidth() const;
    qreal naturalHeight(qreal width) const;
    void place(const QRectF& place);

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    theme::TextStyle m_style;
    theme::Role m_color;
    QString m_text;
    qreal m_wrapHeight = 0;
    bool m_isBalanced = false;
    theme::Role m_box = nullptr;
    Qt::Alignment m_alignment = Qt::AlignLeft;
    QPointF m_corner;
    QSizeF m_size;
};

// Something painted in one go that a screen reader reads as one text.
class Picture : public QWidget
{
    Q_OBJECT

public:
    using Paint = std::function<void(QPainter& painter, const QRectF& place)>;
    Picture(Paint paint, QWidget* parent);

    void setPaint(Paint paint);
    void place(const QRectF& place);

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    Paint m_paint;
    QPointF m_corner;
    QSizeF m_size;
};

// A line of text in a rounded box.
class TextInput : public QLineEdit
{
    Q_OBJECT

public:
    TextInput(const QString& name, QWidget* parent);
    // For a place that draws its own box.
    void setPlain();

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    bool m_isPlain = false;
};

// The line between two panes. It looks like any other line, and only the pointer shows that it can
// be moved.
class Edge : public QWidget
{
    Q_OBJECT

public:
    explicit Edge(QWidget* parent);

signals:
    // Where the line should be, in the parent.
    void dragged(int x);
    void released();
    void doubleClicked();

protected:
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;

private:
    // From the pointer to the middle of the line, so that the line does not jump.
    std::optional<int> m_grab;
};

// A thin scroll bar over the page, so that it takes no room. It shows while the mouse is over
// the page or the page moves.
class ScrollThumb : public QWidget
{
    Q_OBJECT

public:
    explicit ScrollThumb(QAbstractScrollArea* area, Qt::Orientation orientation = Qt::Vertical);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;

private:
    void arrange();
    void refresh();
    QRectF thumb() const;

    QAbstractScrollArea* m_area;
    QScrollBar* m_bar;
    Qt::Orientation m_orientation;
    class QTimer* m_hide;
    bool m_isOver = false;
    std::optional<qreal> m_grab;
};
