#include "saved_tickets.h"

#include <QCoreApplication>
#include <QTextStream>

// make-saved-tickets <folder> <count>
int main(int argc, char* argv[])
{
    const QCoreApplication app(argc, argv);
    const QStringList words = QCoreApplication::arguments();
    if (words.size() != 3 || words[2].toInt() < 1) {
        QTextStream(stderr) << "Use: make-saved-tickets <folder> <count>\n";
        return 2;
    }
    if (!makeSavedTickets(words[1], words[2].toInt())) {
        QTextStream(stderr) << "The tickets could not be saved in " << words[1] << "\n";
        return 1;
    }
    QTextStream(stdout) << "Saved " << words[2] << " tickets in " << words[1] << "\n";
    return 0;
}
