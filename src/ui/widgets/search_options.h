#pragma once

#include <QFrame>
#include <QList>
#include <QPointer>
#include <QString>
#include <QStringList>

class QButtonGroup;
class QLabel;
class QLineEdit;
class QPushButton;
class QScrollArea;
class QVariantAnimation;

namespace vault::ui {

class FlowBox;

// "Search options", like Gmail's: a panel under the list's search box with plain fields for
// every filter (Has the words, Doesn't have, Website, Username, Category, Tags, Favorites,
// Missing, Updated, Search in). It opens filled in from the current search; Search writes the
// fields back as search text (tag:, cat:, -word ... via the core's set_filter / set_switch),
// Clear empties the fields. A child of the window, drawn over everything; it fades in while
// dropping into place (kNormal). Esc or a click elsewhere closes it without changing anything.
class SearchOptions : public QFrame {
    Q_OBJECT

public:
    explicit SearchOptions(QWidget* window);

    // Opens under `anchor` (the search box). `toggle` is the button that opens it (a click on
    // it while open only closes it). `categories` and `tags`: the vault's names, offered as pills.
    void open(QWidget* anchor, QWidget* toggle, const QString& searchText, const QStringList& categories,
              const QStringList& tags);
    void dismiss();
    void clearFields();  // empties every field; also on lock (the words typed can be sensitive)

signals:
    void searchRequested(const QString& text);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;

private:
    void fillFrom(const QString& text);
    [[nodiscard]] QString searchText() const;
    QPushButton* addPill(FlowBox* box, const QString& label, const QString& value);
    void setPills(FlowBox* box, QList<QPushButton*>& pills, QLabel* none, const QStringList& names);
    void place();

    QLineEdit* words_ = nullptr;
    QLineEdit* without_ = nullptr;
    QLineEdit* site_ = nullptr;
    QLineEdit* user_ = nullptr;
    FlowBox* categoryBox_ = nullptr;
    FlowBox* tagBox_ = nullptr;
    QLabel* noCategories_ = nullptr;
    QLabel* noTags_ = nullptr;
    QList<QPushButton*> categoryPills_;
    QList<QPushButton*> tagPills_;
    QPushButton* favorites_ = nullptr;
    QList<QPushButton*> missingPills_;  // value: password, website, category
    QList<QPushButton*> updatedPills_;  // value: "" (any time), 7d, 30d, >1y
    QButtonGroup* updatedGroup_ = nullptr;
    QList<QPushButton*> fieldPills_;    // value: title, description, ... (core::field_name)
    QScrollArea* scroll_ = nullptr;
    QWidget* body_ = nullptr;
    QWidget* buttons_ = nullptr;
    QVariantAnimation* opening_ = nullptr;
    QPointer<QWidget> anchor_;
    QPointer<QWidget> toggle_;
    int targetY_ = 0;
};

}  // namespace vault::ui
