#include "ui/motion.h"

#include <QtGlobal>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace vault::ui::motion {

namespace {

core::MotionChoice chosen = core::MotionChoice::System;

// Windows' Settings -> Accessibility -> Visual effects -> Animation effects.
bool windowsAnimates() {
#ifdef Q_OS_WIN
    BOOL on = TRUE;
    if (SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &on, 0) != 0) {
        return on != FALSE;
    }
#endif
    return true;
}

}  // namespace

bool enabled() { return core::use_animations(chosen, chosen == core::MotionChoice::System && windowsAnimates()); }

void setChoice(core::MotionChoice choice) { chosen = choice; }

}  // namespace vault::ui::motion
