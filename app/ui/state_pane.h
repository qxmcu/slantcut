#pragma once

#include "api/jira_error.h"

#include <QWidget>

class Button;
class Label;

// Says why there is nothing to show, and what to do about it.
class StatePane : public QWidget
{
    Q_OBJECT

public:
    explicit StatePane(QWidget* parent = nullptr);

    // An empty button name hides the button.
    void show(const QString& title, const QString& text = {}, const QString& button = {});
    void showError(const JiraError& error, const QString& title);

signals:
    void buttonClicked();

protected:
    void resizeEvent(QResizeEvent* event) override;

private:
    void arrange();

    Label* m_title;
    Label* m_text;
    Button* m_button;
};
