// The library service (work order 4-3): the ONE owner of the deck library on the wall. It reads the content pack and the data files
// (after the first frame: ensureLoaded()), owns the operator's custom items (core/content CustomStore), the favourites and recents
// (ui-prefs.json) and opens decks through AppState, so the library screen, the resume at start and (Phase 7) the phone's catalogue all go
// through one object. Main thread only.
//
// Rows (what a tab lists): the operator's own items first (store order), then the shipped decks in display order; the Tasbih is never listed
// (the tracker owns it). Hidden decks never appear (core/content LibraryIndex).
#pragma once

#include <QObject>
#include <QHash>
#include <QPair>
#include <QString>
#include <QVector>

#include <functional>
#include <memory>
#include <optional>

#include "appstate/app_state.h"
#include "common/clock.h"
#include "config/config_store.h"
#include "content/custom_store.h"
#include "content/library_index.h"
#include "content/pack_reader.h"
#include "library/content_paths.h"
#include "library/today_dua.h"
#include "library/ui_prefs.h"
#include "log/logger.h"
#include "slideshow/paginator.h"
#include "storage/atomic_file.h"

namespace mithnah::library {

inline constexpr int kTabCount = 3;   ///< الأدعية, الزيارات, التعقيبات

/// One listed deck.
struct Row {
    content::LibraryEntry entry;
    int customTab = -1;      ///< 0..2 for the operator's own items, else -1
    QString storeId;         ///< custom: the CustomStore id ("custom:...")
    QString key() const { return deckKey(QString::fromLatin1(content::deckKindName(entry.kind)), entry.id); }
    /// The tab (0..2) the row is listed in; -1 for the Tasbih.
    int tab() const {
        switch (entry.kind) {
            case content::DeckKind::Dua: return 0;
            case content::DeckKind::Ziyarah: return 1;
            case content::DeckKind::Taqib: return 2;
            case content::DeckKind::Custom: return customTab;
            case content::DeckKind::Tasbih: break;
        }
        return -1;
    }
};

struct TodayCard {
    Row row;
};

struct ServiceDeps {
    storage::DurableFiles* files = nullptr;
    const common::Clock* clock = nullptr;
    log::Logger* logger = nullptr;
    config::ConfigStore* config = nullptr;
    appstate::AppState* state = nullptr;
    const slideshow::Paginator* paginator = nullptr;   ///< for page counts on the cards (the same one AppState uses)
    QString dataDir;
};

class LibraryService : public QObject {
    Q_OBJECT
public:
    LibraryService(ServiceDeps deps, ContentPaths paths, QObject* parent = nullptr);
    ~LibraryService() override;

    /// The service of this window (a child of it), or nullptr when the library feature is not built in.
    static LibraryService* find(QObject* window) { return window ? window->findChild<LibraryService*>(QString(), Qt::FindDirectChildrenOnly) : nullptr; }

    /// Reads the prefs, the custom items, the pack index and the data files (idempotent). Emits loaded() once. Failures are kept in
    /// loadProblems() (error codes) and the library works with what it has (an empty pack lists nothing).
    void ensureLoaded();
    bool isLoaded() const { return loaded_; }
    const QStringList& loadProblems() const { return problems_; }
    const ContentPaths& paths() const { return paths_; }

    const content::LibraryIndex& index() const { return index_; }
    const content::CustomStore& custom() const { return custom_; }
    const UiPrefs& prefs() const { return prefs_.prefs(); }
    std::optional<content::TasbihData> tasbih() const { return tasbih_; }

    // --- listing --------------------------------------------------------------------------------------------------------------------
    /// The rows of tab 0..2 matching `query` (folded search; empty = all), own items first.
    QVector<Row> rows(int tab, const QString& query) const;
    /// Favourite and recent rows, resolved against the library (a key whose deck is gone or hidden is skipped).
    QVector<Row> favouriteRows() const;
    QVector<Row> recentRows() const;
    bool isFavourite(const Row& row) const;
    /// The suggestion card, when the provider names a deck that is listed.
    std::optional<Row> todaysDua();
    void setTodayProvider(std::function<std::optional<events::DeckRef>()> provider) { todayProvider_ = std::move(provider); }

    // --- actions --------------------------------------------------------------------------------------------------------------------
    /// Loads the deck and opens it through AppState (replacing an open deck); records it in the recents. The error is for the caller's toast.
    common::Status open(const Row& row);
    /// The page count `row` has with the paginator as it is now (loads and paginates; nullopt when it cannot be loaded).
    std::optional<int> pageCount(const Row& row) const;
    /// The page count of a deck by protocol id (resume).
    std::optional<int> pageCountById(const QString& deckId) const;
    /// Opens a deck by protocol id at `page` (resume); false when unknown.
    bool openById(const QString& deckId, int page);

    common::Status toggleFavourite(const Row& row);

    // --- the operator's own items -----------------------------------------------------------------------------------------------------
    common::Result<content::CustomItem> addCustom(int tab, const QString& title, const QString& source, const QString& body);
    common::Status updateCustom(int tab, const QString& storeId, const QString& title, const QString& source, const QString& body);
    common::Status removeCustom(int tab, const QString& storeId);
    /// The item behind a row (nullopt when it is gone).
    std::optional<content::CustomItem> customItem(const Row& row) const;
    QByteArray exportBytes() const;
    common::Status exportToFile(const QString& path);
    common::Result<content::ImportReport> importFromFile(const QString& path);
    bool customReadOnly() const { return custom_.readOnly(); }

    // --- slideshow font scale (persisted here; the slideshow feature adopts and writes it) ---------------------------------------------
    double savedFontScale() const { return prefs_.prefs().fontScale; }
    common::Status saveFontScale(double scale);

signals:
    /// Emitted once ensureLoaded() finished.
    void loaded();
    /// The lists changed (own items, favourites, recents).
    void changed();

private:
    void rebuildIndex();
    Row rowFor(const content::LibraryEntry& e) const;
    std::optional<Row> rowForKey(const QString& key) const;
    void note(const QString& what, const common::Error& e);

    ServiceDeps d_;
    ContentPaths paths_;
    bool loaded_ = false;
    QStringList problems_;
    std::optional<content::PackReader> pack_;
    content::CustomStore custom_;
    PrefsStore prefs_;
    content::LibraryIndex index_;
    std::optional<content::TasbihData> tasbih_;
    QHash<QString, QPair<int, QString>> customOfDeckId_;   ///< protocol id -> (tab, store id)
    std::function<std::optional<events::DeckRef>()> todayProvider_;
    std::unique_ptr<TodayDuaSource> todaySource_;
};

}  // namespace mithnah::library
