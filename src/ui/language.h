#pragma once

#include <QString>
#include <filesystem>

class QApplication;
class QComboBox;
class QWidget;

namespace vault::ui {

// L3: the language VAULT shows, chosen in Settings (preferences.txt: language=...) or, for
// Follow Windows, Windows' display language if VAULT has it, else English
// (core::pick_language). Loaded once, before any window is made: a change applies on the next
// start (Settings offers Restart now). Loads VAULT's own translations (built into the program
// from translations/vault_<code>.ts) and Qt's for its standard buttons, and sets the default
// QLocale, so dates and numbers follow the language too.
// Returns the code in use: "en", "fr", "es", "de" or "pt".
QString installLanguage(QApplication& app, const std::filesystem::path& preferencesFile);

// Fills `box` with the language choices: Follow Windows ("system"), then each language in its own
// name ("en", "fr", ...), the item data being the code kept in preferences.txt. Used by Settings
// and by the Setup and Unlock screens, so they always offer the same list.
void addLanguageChoices(QComboBox& box);

// The language list of the Setup and Unlock screens: the choices above, in the same style as
// Settings' lists, its own name ("Français") always readable on the card.
QComboBox* makeLanguagePicker(QWidget* parent);

}  // namespace vault::ui
