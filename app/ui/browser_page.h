#pragma once

#include "api/sign_in_callback.h"

// The pages the browser shows at the end of a sign-in, in the style of the app. Each is one file
// with everything in it, because the app stops answering the browser a moment later.
BrowserPages browserPages();
