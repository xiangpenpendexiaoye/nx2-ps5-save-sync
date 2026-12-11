/* Screen flow and rendering: servers -> games -> action -> running -> result. */
#pragma once

#include "app.h"

/* Runs the whole UI loop until the user quits. */
int ui_run(AppState *state);

/* Used by main() before the loop: language detection + settings defaults. */
void ui_prepare(AppState *state);
