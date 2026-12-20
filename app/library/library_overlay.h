// The library screen (old DuaPicker, rebuilt; F4 and, in favourites-only mode, the menu's "favourite duas"). Three tabs (duas, ziyarat,
// taqibat), a search box (150 ms debounce, folded search from core/content), favourites and recents above "all items" while nothing is typed,
// the "today's dua" card, and add / edit / delete of the operator's own items with the editor and the delete confirmation as overlays of
// their own (so Esc closes exactly one layer). Opening a deck commands AppState and closes this screen.
//
// Keys (offered by the router only when the search box does NOT have focus; typing a letter moves it into the box):
//   Up/Down/PgUp/PgDn/Home/End  move the selection     Enter  open      Left/Right  next/previous tab (right-to-left: Left is "next")
//   Ctrl+D  favourite on/off    Ctrl+N  new item   Ctrl+E  edit own item   Delete  delete own item (asks first)   / or Ctrl+F  search   Esc  close
// In the search box: Down moves to the list, Enter opens the first result, Esc clears the text first, then closes.
// The list is painted (visible rows only); page counts are computed lazily, one row per event-loop turn, never in paint.
#pragma once

#include <QHash>
#include <QLineEdit>
#include <QTimer>

#include <functional>

#include "config/config_store.h"
#include "library/library_service.h"
#include "shell/error_presenter.h"
#include "shell/overlay.h"
#include "shell/overlay_manager.h"
#include "shell/toast_host.h"
#include "theme/theme_controller.h"

namespace mithnah::library {

inline constexpr int kSearchDebounceMs = 150;

struct LibraryUi {
    shell::OverlayManager* overlays = nullptr;
    shell::ToastHost* toasts = nullptr;
    shell::ErrorPresenter* errors = nullptr;
    config::ConfigStore* config = nullptr;   ///< where the support contact the error toasts name is read (null: none)
};

class LibraryOverlay : public shell::Overlay {
    Q_OBJECT
public:
    /// Pick a file: `save` true asks where to write the export, false which file to import. Empty string: cancelled.
    using FilePicker = std::function<QString(bool save)>;

    LibraryOverlay(LibraryService* service, theme::ThemeController* theme, LibraryUi ui, bool favouritesOnly, QWidget* parent = nullptr);

    QString exclusiveGroup() const override { return QStringLiteral("panel"); }
    const shell::KeyMap* keyMap() const override { return &keys_; }
    /// The key table, for the help screen while the library is closed (the live map is a copy of it).
    static const shell::KeyMap& helpKeys();
    bool handleKey(QKeyEvent* event) override;
    bool onAction(const QString& action) override;
    bool requestClose() override;
    /// Ruling 146: not while the editor of an own item is open over this screen (its save function belongs to this screen, and an editor with typed
    /// text is never idle-closed): the screen goes with it, in the same check once the editor is closed.
    bool idleCloseBlocked() const override;
    void aboutToOpen() override;
    void aboutToClose() override;
    ~LibraryOverlay() override;

    void setFilePicker(FilePicker picker) { picker_ = std::move(picker); }

    // --- state (tests read these) ------------------------------------------------------------------------------------------------------
    bool favouritesOnly() const { return favouritesOnly_; }
    int tab() const { return tab_; }
    void setTab(int tab);
    QLineEdit* searchEdit() const { return search_; }
    const QString& appliedQuery() const { return query_; }
    /// The debounce timer fired now (tests do not sleep).
    void flushSearch();
    bool searchPending() const { return searchTimer_.isActive(); }
    int searchDebounceMs() const { return searchTimer_.interval(); }
    /// Titles of the deck rows, in order; with section headers when `withHeaders`.
    QStringList shownTitles(bool withHeaders = false) const;
    int deckRowCount() const;
    int selectedRow() const { return selected_; }          ///< index among deck rows, -1 none
    std::optional<Row> rowAt(int deckIndex) const;
    std::optional<Row> todayRow() const { return today_; }
    /// Page counts of the visible rows computed now (the lazy timer would do it one by one).
    void flushPageCounts();
    std::optional<int> shownPageCount(const Row& row) const;
    void openSelected();
    void openRow(int deckIndex);
    void toggleFavouriteAt(int deckIndex);
    void editAt(int deckIndex);
    void deleteAt(int deckIndex);
    void addNew();
    void openToday();
    void importFile();
    void exportFile();
    // click targets in widget coordinates (a row must be visible; scroll first)
    QRect rowRect(int deckIndex) const;
    QRect starRect(int deckIndex) const;
    QRect editRect(int deckIndex) const;
    QRect deleteRect(int deckIndex) const;
    QRect tabRect(int tab) const;
    QRect addRect() const;
    QRect todayOpenRect() const;
    QRect closeRect() const;
    void scrollToSelection();

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void wheelEvent(QWheelEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    bool eventFilter(QObject*, QEvent*) override;

private:
    struct Item {
        enum Type { Header, Deck } type = Deck;
        QString header;
        Row row;
    };
    struct Layout {
        QRect title, close, importBtn, exportBtn, tabs[3], search, today, todayOpen, list, add;
        int rowH = 0, headerH = 0;
    };
    Layout layout() const;
    void rebuild();
    void restyleSearch();
    int itemTop(int itemIndex) const;               ///< y of an item relative to the list top, before scrolling
    int contentHeight() const;
    QRect itemRect(int itemIndex) const;            ///< in widget coordinates (scrolled), may lie outside the list
    int itemOfDeck(int deckIndex) const;
    void selectKey(const QString& key);
    void moveSelection(int delta, bool absolute = false, int target = 0);
    void queuePageCounts();
    void dropOwnPageCounts();   // after an edit or a delete: the cached count of an own item is stale
    void computeNextPageCount();
    void applyQuery();
    void toast(const QString& key, const QString& title);
    void show(const common::Error& e);
    QString supportContact() const;   ///< the config's contact now (empty: none registered): what a toast or an editor says to call
    struct Parts {
        QRect star, title, pages, edit, del;
    };
    Parts parts(const QRect& row, bool custom) const;

    LibraryService* service_;
    theme::ThemeController* theme_;
    LibraryUi ui_;
    bool favouritesOnly_;
    shell::KeyMap keys_;
    FilePicker picker_;
    QLineEdit* search_;
    QTimer searchTimer_;
    QTimer pageTimer_;
    class EscTracker;
    EscTracker* escTracker_ = nullptr;   ///< knows whether the last input was an Esc (see requestClose)
    int tab_ = 0;
    QString query_;
    QVector<Item> items_;
    std::optional<Row> today_;
    int selected_ = -1;
    int scroll_ = 0;
    QHash<QString, int> pages_;
    QStringList pagePending_;
};

}  // namespace mithnah::library
