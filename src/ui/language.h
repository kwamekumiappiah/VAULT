#pragma once

#include <QString>
#include <filesystem>

class QApplication;

namespace vault::ui {

// L3: the language VAULT shows, chosen in Settings (preferences.txt: language=...) or, for
// Follow Windows, Windows' display language if VAULT has it, else English
// (core::pick_language). Loaded once, before any window is made: a change applies on the next
// start (Settings offers Restart now). Loads VAULT's own translations (built into the program
// from translations/vault_<code>.ts) and Qt's for its standard buttons, and sets the default
// QLocale, so dates and numbers follow the language too.
// Returns the code in use: "en", "fr", "es", "de" or "pt".
QString installLanguage(QApplication& app, const std::filesystem::path& preferencesFile);

}  // namespace vault::ui
