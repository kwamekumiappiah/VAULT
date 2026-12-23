#pragma once

#include <QCoreApplication>
#include <QString>
#include <cstdint>

// Every piece of text VAULT shows goes through Text::tr("…") (L3), so Qt's translation tools
// (lupdate) collect it into translations/vault_<language>.ts, and VAULT shows it in the chosen
// language (English when there is no translation). One shared context, "Text": a sentence used
// in several places is translated once.
//
//   Text::tr("Lock vault")
//   Text::tr("%n credential(s)", nullptr, count)   // plurals: each language words its own forms
//
// Text the core returns for the UI to show is marked there with QT_TRANSLATE_NOOP("Text", "…")
// (core/translatable.h) and translated when shown: Text::tr(hint.c_str()).
class Text {
    Q_DECLARE_TR_FUNCTIONS(Text)
};

// Counts with their word, each language choosing its own singular and plural forms
// ("1 credential", "5 credentials"; in French also "0 identifiant").
inline QString credentialsCount(qsizetype n) { return Text::tr("%n credential(s)", nullptr, static_cast<int>(n)); }
inline QString itemsCount(qsizetype n) { return Text::tr("%n item(s)", nullptr, static_cast<int>(n)); }
inline QString passwordsCount(qsizetype n) { return Text::tr("%n password(s)", nullptr, static_cast<int>(n)); }
inline QString minutesCount(qsizetype n) { return Text::tr("%n minute(s)", nullptr, static_cast<int>(n)); }

namespace vault::core::session {
class Status;
}
// What went wrong, in the chosen language, from the kind of error (never the core's English
// message, which is for developers): "the vault file is in use by another program".
// Lower case, no full stop: it goes inside a sentence ("The backup wasn't saved (%1).").
QString errorText(const vault::core::session::Status& status);

// How long ago `then` was, at `now` (seconds since 1970), in the chosen language:
// "just now", "5 min ago", "yesterday", "3 days ago", "2 years ago" (core::time_ago_parts).
QString timeAgo(std::int64_t then, std::int64_t now);
