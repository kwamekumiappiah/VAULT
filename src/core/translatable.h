#pragma once

// Marks English text the core hands to the UI to show (L3), so Qt's lupdate collects it into
// the translation files; it does nothing to the text, and the core stays free of Qt. The UI
// translates it when showing it: Text::tr(hint.c_str()) (ui/text.h). Only for fixed sentences:
// text with numbers in it goes to the UI as parts (like time_ago_parts) for it to word.
#ifndef QT_TRANSLATE_NOOP
#define QT_TRANSLATE_NOOP(context, text) text
#endif
