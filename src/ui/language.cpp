#include "ui/language.h"

#include <QApplication>
#include <QAbstractItemView>
#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QLibraryInfo>
#include <QLocale>
#include <QTranslator>
#include <utility>
#include <string>
#include <string_view>
#include <vector>

#include "core/preferences.h"
#include "ui/icons.h"
#include "ui/palette.h"
#include "ui/text.h"

namespace vault::ui {

namespace {

// Qt's own translations (its standard buttons: Yes, No, Cancel...): next to the installed
// program, where windeployqt puts them as translations\qt_<language>.qm, or in Qt's folder
// while developing (qtbase_<language>.qm, from MSYS2's qt6-translations).
bool loadQtTranslations(QTranslator& translator, const QLocale& locale) {
    const QStringList folders = {QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("translations")),
                                 QLibraryInfo::path(QLibraryInfo::TranslationsPath)};
    for (const QString& folder : folders) {
        for (const QString& name : {QStringLiteral("qt"), QStringLiteral("qtbase")}) {
            if (translator.load(locale, name, QStringLiteral("_"), folder)) {
                return true;
            }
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

void addLanguageChoices(QComboBox& box) {
    // Each language in its own name, so anyone can find theirs whatever VAULT shows now.
    box.addItem(icon("globe", QColor(palette::kTextSecondary), 16), Text::tr("Follow Windows"), QStringLiteral("system"));
    for (const auto& [code, name] : {std::pair{"en", "English"}, std::pair{"fr", "Français"}, std::pair{"es", "Español"},
                                     std::pair{"de", "Deutsch"}, std::pair{"pt", "Português (Brasil)"}}) {
        box.addItem(QString::fromUtf8(name), QString::fromLatin1(code));
    }
}

QComboBox* makeLanguagePicker(QWidget* parent) {
    auto* box = new QComboBox(parent);
    box->setObjectName("editorCombo");
    box->setFixedSize(220, 36);
    box->setCursor(Qt::PointingHandCursor);
    box->view()->setCursor(Qt::PointingHandCursor);
    box->setToolTip(Text::tr("The language VAULT uses. Choosing one starts VAULT again in it."));
    addLanguageChoices(*box);
    return box;
}

}  // namespace vault::ui
