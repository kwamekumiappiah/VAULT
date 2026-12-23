#pragma once

#include <QEasingCurve>

#include "core/preferences.h"

// VAULT's motion settings: the standard durations and easing for every animation, defined
// once and used by name (like palette.h and typography.h). See docs/design/motion.md.
namespace vault::ui::motion {

constexpr int kFast = 150;    // ms: small things (a chevron turning, a hover)
constexpr int kNormal = 200;  // ms: moving or resizing parts of the layout
constexpr int kEmphasis = 280;  // ms: something meant to be noticed (a dialog opening, a shake)
constexpr int kShowpiece = 520; // ms: a small transformation worth watching (an icon taking itself apart
                                //     and building the next one); rare, never blocks anything
constexpr int kHold = 1500;     // ms: how long a highlight stays before fading (a setting Ctrl+K went to)

// Starts quickly, then slows into place: things feel responsive and settle gently.
inline QEasingCurve easing() {
    return QEasingCurve(QEasingCurve::OutCubic);
}

// Whether to animate at all (M17): Settings -> Appearance -> Animations. Off, every animation
// jumps straight to its end. "Follow Windows" reads Windows' own "Animation effects" switch each
// time, so a change there counts at once.
bool enabled();
void setChoice(core::MotionChoice choice);

}  // namespace vault::ui::motion
