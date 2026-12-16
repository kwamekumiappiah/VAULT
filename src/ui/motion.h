#pragma once

#include <QEasingCurve>

// VAULT's motion settings: the standard durations and easing for every animation, defined
// once and used by name (like palette.h and typography.h). See docs/design/motion.md.
namespace vault::ui::motion {

constexpr int kFast = 150;    // ms: small things (a chevron turning, a hover)
constexpr int kNormal = 200;  // ms: moving or resizing parts of the layout

// Starts quickly, then slows into place: things feel responsive and settle gently.
inline QEasingCurve easing() {
    return QEasingCurve(QEasingCurve::OutCubic);
}

// Whether to animate at all. Always on for now; the Reduce motion setting (M17) will switch
// it off here, and every animation then jumps straight to its end.
inline bool enabled() {
    return true;
}

}  // namespace vault::ui::motion
