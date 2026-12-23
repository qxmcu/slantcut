#pragma once

#include <QString>

// Fills a data folder for speed tests: made-up tickets and the settings of a signed-in user. The
// same number always gives the same tickets, except that the newest changed just now.
bool makeSavedTickets(const QString& folder, int count);
