#pragma once

#include "ui/controls.h"

#include <QListView>
#include <QPointer>

class QStringListModel;

// Rows to choose from.
class ChoiceList : public QListView
{
    Q_OBJECT

public:
    explicit ChoiceList(const QString& name, QWidget* parent);

    // The marked row is the one in use now, or -1.
    void setChoices(const QStringList& choices, int marked = -1);
    int marked() const
    {
        return m_marked;
    }
    qreal naturalHeight() const;
    void move(int rows);

signals:
    void chosen(int row);

protected:
    void keyPressEvent(QKeyEvent* event) override;

private:
    QStringListModel* m_model;
    int m_marked = -1;
};

// A card over the window. The window behind it is dimmed and cannot be used until it closes.
// It closes on Escape or a click outside, gives the focus back and deletes itself.
class Popup : public QWidget
{
    Q_OBJECT

public:
    // Covers the whole window.
    explicit Popup(const QString& name, QWidget* window);

    // Parts are shown below each other in the order they were added.
    void addTitle(const QString& words);
    Label* addText(const QString& words);
    TextInput* addInput(const QString& name);
    ChoiceList* addChoices(const QString& name);
    // The main button comes first.
    void addButtons(const QList<Button*>& buttons);
    // Something tall that scrolls when there is no room for it.
    void addScroll(QWidget* content, const std::function<qreal(qreal width)>& height);

    void open(QWidget* focus);
    void close();
    // Call it after a part has changed its height.
    void arrange();

signals:
    void closed();

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    bool focusNextPrevChild(bool next) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    struct Part {
        std::function<qreal(qreal width)> height;
        std::function<void(const QRectF& place)> place;
        // Gives up height when there is not enough.
        bool isFlexible = false;
        qreal gapBefore = 0;
    };

    QList<Part> m_parts;
    QRectF m_card;
    QPointer<QWidget> m_before;
};

// A short message at the bottom of the window that goes away by itself.
class Notice : public QWidget
{
    Q_OBJECT

public:
    explicit Notice(QWidget* parent);

    void show(const QString& words);
    QString text() const
    {
        return m_words;
    }

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    QString m_words;
    class QTimer* m_hide;
};
