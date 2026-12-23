#include "ui/browser_page.h"

#include "ui/theme.h"

#include <QCoreApplication>
#include <QFile>

using namespace Qt::StringLiterals;

namespace
{
QString data(const QString& resource, const QString& type)
{
    QFile file(resource);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return u"data:%1;base64,%2"_s.arg(type, QString::fromLatin1(file.readAll().toBase64()));
}

QString colors(bool isDark)
{
    const theme::Colors& now = theme::colors(isDark);
    return u"body{background:%1;color:%2}p{color:%3}"_s.arg(now.background.name(), now.text.name(),
                                                            now.muted.name());
}

QString font(const theme::TextStyle& style, const QString& family, qreal line)
{
    return u"font:%1 %2px/%3 %4,sans-serif;letter-spacing:%5px"_s.arg(style.weight)
        .arg(style.size)
        .arg(line)
        .arg(family)
        .arg(style.spacing);
}

QByteArray page(const QString& title, const QString& text)
{
    const QString face = u"@font-face{font-family:%1;src:url(%2);font-weight:100 900}"_s;
    const QString style =
        face.arg(u"Geist"_s, data(u":/fonts/Geist.ttf"_s, u"font/ttf"_s)) +
        face.arg(u"Inter"_s, data(u":/fonts/Inter.ttf"_s, u"font/ttf"_s)) +
        u"body{margin:%1vh auto 0;width:%2px;max-width:90vw;text-align:center}"_s
            .arg(theme::start::pageTop)
            .arg(theme::start::width) +
        u"img{width:%1px;height:%1px;margin-bottom:%2px}"_s.arg(theme::start::logoSize)
            .arg(theme::start::lineGap) +
        u"h1{margin:0 0 %1px;%2}"_s.arg(theme::gap)
            .arg(font(theme::text::title, u"Geist"_s, theme::titleLine)) +
        u"p{margin:0;%1}"_s.arg(font(theme::text::paragraph, u"Inter"_s, theme::paragraphLine)) +
        colors(false) + u"@media(prefers-color-scheme:dark){%1}"_s.arg(colors(true));
    return u"<!doctype html><html lang=\"en\"><head><meta charset=\"utf-8\">"
           "<meta name=\"viewport\" content=\"width=device-width\">"
           "<meta name=\"color-scheme\" content=\"light dark\">"
           "<title>Slantcut</title><style>%1</style></head><body><main>"
           "<img src=\"%2\" alt=\"Slantcut\"><h1>%3</h1><p>%4</p></main></body></html>"_s
               .arg(style, data(u":/icons/logo.svg"_s, u"image/svg+xml"_s), title.toHtmlEscaped(),
                    text.toHtmlEscaped())
               .toUtf8();
}

QString words(const char* text)
{
    return QCoreApplication::translate("BrowserPages", text);
}
} // namespace

BrowserPages browserPages()
{
    return {
        .signedIn = page(words("You're signed in."), words("You can close this tab.")),
        .cancelled = page(words("Sign-in was cancelled."),
                          words("Nothing was connected. You can close this tab.")),
        .failed = page(words("Sign-in did not work."),
                       words("Go back to Slantcut to see what to do. You can close this tab.")),
    };
}
