#include "ui/language.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QLibraryInfo>
#include <QLocale>
#include <QTranslator>
#include <string>
#include <string_view>
#include <vector>

#include "core/preferences.h"

namespace vault::ui {

namespace {

// Qt's own translations (its standard buttons: Yes, No, Cancel...), next to the installed
// program (windeployqt puts them in translations\), or in Qt's folder while developing.
bool loadQtTranslations(QTranslator& translator, const QLocale& locale) {
    const QStringList folders = {QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("translations")),
                                 QLibraryInfo::path(QLibraryInfo::TranslationsPath)};
    for (const QString& folder : folders) {
        if (translator.load(locale, QStringLiteral("qtbase"), QStringLiteral("_"), folder)) {
            return true;
        }
    }
    return false;
}

}  // namespace

QString installLanguage(QApplication& app, const std::filesystem::path& preferencesFile) {
    core::Preferences preferences;
    QFile in(QString::fromStdWString(preferencesFile.wstring()));
    if (in.open(QIODevice::ReadOnly)) {
        const QByteArray text = in.read(4096);
        preferences = core::parse_preferences(std::string_view(text.constData(), static_cast<std::size_t>(text.size())));
    }
    std::vector<std::string> windows;
    for (const QString& tag : QLocale::system().uiLanguages()) {
        windows.push_back(tag.toStdString());
    }
    const QString code = QString::fromStdString(core::pick_language(preferences.language, windows));

    // Portuguese is Brazil's; the others by their main language, in Windows' own country where it
    // speaks it (French in Canada keeps Canada's date format).
    QLocale locale = code == QStringLiteral("pt") ? QLocale(QLocale::Portuguese, QLocale::Brazil) : QLocale(code);
    if (QLocale::system().language() == locale.language()) {
        locale = QLocale::system();
    }
    QLocale::setDefault(locale);

    // Kept for the whole run (the application only points at them).
    static QTranslator vault;
    static QTranslator qt;
    // English loads too: it holds the singular and plural forms ("1 credential", "2 credentials").
    if (vault.load(QStringLiteral(":/i18n/vault_%1.qm").arg(code))) {
        app.installTranslator(&vault);
    }
    if (code != QStringLiteral("en") && loadQtTranslations(qt, locale)) {
        app.installTranslator(&qt);
    }
    return code;
}

}  // namespace vault::ui
