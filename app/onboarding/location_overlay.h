// The location screen, used twice:
//   Mode::Onboarding  the first-run screen (overlay id "onboarding", shown while config.onboardingCompleted is false);
//   Mode::Settings    the picker opened from the settings Location tab (overlay id "location-picker").
// Stages: Region (first run only, ruling 174: one question «هل المسجد في مدينة {الاسم}؟» about the city the build was made for; focus on «نعم», which
// confirms the default and finishes; «لا» goes to Search; Esc asks to skip), Search (shortcut cities, or the results of the typed name,
// offline) -> Confirm -> save; or Coords (typed latitude / longitude / name)
// -> save; and, only in Onboarding, SkipConfirm ("تخطّي" asks once). Esc goes back one stage; at the first stage it asks to skip (first run) or
// closes (settings): old defect 12 (no way out except Skip) and the double-Esc defect 10 are fixed by the overlay manager plus this.
// The name search is a real text field (typing needs an editor); Up/Down still move the selection while it has focus.
#pragma once

#include <QLineEdit>
#include <QPainter>
#include <QVector>

#include <cstdint>

#include "geo/nearest_place.h"
#include "onboarding/city_search.h"
#include "place_confirm/place_card.h"
#include "onboarding/hub.h"
#include "onboarding/location_logic.h"
#include "settings/kit.h"
#include "shell/feature_host.h"
#include "shell/overlay.h"

namespace mithnah::onboarding {

namespace ids {
inline constexpr char kLocationPicker[] = "location-picker";
}

/// A line edit that hands Up/Down/PageUp/PageDown to its screen (the list under it) instead of moving the caret.
class QueryEdit : public settings::kit::LineEdit {
    Q_OBJECT
public:
    using settings::kit::LineEdit::LineEdit;
signals:
    void moveRequested(int delta);
    /// +1 = the next tile, -1 = the previous one: Left/Right while the box is empty and the screen shows village tiles.
    void sideRequested(int dir);

public:
    bool tilesMode = false;   // set by the screen: Left/Right move between tiles while there is no text to move a caret in (right to left: Left = the next one)

protected:
    void keyPressEvent(QKeyEvent* event) override;
};

class LocationOverlay : public shell::Overlay {
    Q_OBJECT
public:
    /// The keys of the first screen (the city list), for the help screen while no location screen is open.
    static const shell::KeyMap& searchKeys();
    enum class Mode { Onboarding, Settings };
    enum class Stage { Search, Confirm, Coords, SkipConfirm, Region };

    struct Item {
        QString label;
        QString detail;
        int cityId = 0;
        int place = -1;   ///< index into config::buildRegion().places for a village tile, else -1
    };

    LocationOverlay(shell::FeatureHost& host, OnboardingHub* hub, Mode mode, QWidget* parent);

    Mode mode() const { return mode_; }
    Stage stage() const { return stage_; }
    const QVector<Item>& items() const { return items_; }
    int selected() const { return selected_; }
    bool citiesAvailable() const { return cities_ != nullptr; }
    const QString& error() const { return error_; }
    /// The error's box, the boxes of the coordinates and the two buttons in this widget's coordinates (tests: nothing reaches under anything else).
    QRect messageRect() const { return computeLayout().message; }
    QRect coordFieldRect(int i) const { return computeLayout().coordField[i]; }
    QRect buttonRect(int i) const { return computeLayout().buttons[i]; }
    /// False while the explaining line above the coordinates has given way to an error (see computeLayout).
    bool coordsHintShown() const { return !computeLayout().card.isEmpty(); }
    const std::optional<City>& pending() const { return pending_; }
    QLineEdit* queryEdit() { return query_; }
    QLineEdit* latEdit() { return lat_; }
    QLineEdit* lngEdit() { return lng_; }
    QLineEdit* nameEdit() { return name_; }
    int button() const { return button_; }
    QString buttonText(int i) const { return buttonLabel(i); }
    /// The line that says how to answer with the keys (UX-A6): first-run question stages only, empty elsewhere.
    QRect hintRect() const { return computeLayout().hint; }
    /// The first screen shows the profile's villages as tiles (ruling 191) instead of the list of 16 cities. Only while a profile has places.
    bool tiles() const { return tiles_; }
    bool hasPlaces() const;
    void showOtherCities();   ///< the city list (and its coordinates button)
    void showPlaces();        ///< back to the village tiles
    int tileColumns() const;
    /// Rows of the list or of the tile grid that are seen without scrolling at the current size.
    int visibleRows() const;
    /// What the confirmation shows (place_confirm::Card): the «قرب» place for a typed point, and today's five times.
    const place_confirm::Card& confirmCard() const { return card_; }
    /// Where the card of the region question or of a confirmation lies, as it is painted (tests: its content is inside it, above the buttons).
    place_confirm::CardLayout cardLayout() const;
    const place_confirm::Card& regionCard() const { return regionCard_; }
    const std::optional<geo::NearPlace>& near() const { return card_.near; }
    const QVector<place_confirm::TimeCell>& pendingTimes() const { return card_.times; }
    bool pendingIsManual() const { return pendingManual_; }

    // --- actions (keys, mouse and tests all come here) ---
    void setQuery(const QString& query);
    void select(int index);
    /// A result or shortcut row: goes to Confirm.
    void choose(int index);
    /// Enter / click on the highlighted thing of the current stage.
    void activate();
    void regionYes();  ///< the mosque is in the build's region: keeps the default place as a chosen one and finishes
    void regionNo();   ///< goes to the city search
    void confirmYes();
    void confirmNo();
    void showCoords();
    /// Validates the typed coordinates and saves (Coords stage).
    void submitCoords();
    void askSkip();
    void skipYes();
    void skipNo();
    void back();  ///< one stage back (what Esc does)

    bool isModal() const override { return true; }
    const shell::KeyMap* keyMap() const override { return &keys_; }
    bool onAction(const QString& action) override;
    bool requestClose() override;

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void wheelEvent(QWheelEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void showEvent(QShowEvent*) override;
    void focusInEvent(QFocusEvent*) override;

private:
    struct Layout {
        QRect title, subtitle, field, list, message, buttons[2], card;
        QRect coordLabel[3], coordField[3];
        QRect hint;
        bool large = true;   ///< the coordinate boxes' labels at 40; false where that does not fit
        int rowHeight = 0, visibleRows = 0;
        int cols = 1, tileGap = 0, tileW = 0, tileH = 0;   // the village grid (tiles_)
    };
    Layout computeLayout() const;
    void layoutWidgets();
    void setError(const QString& message);   // sets the message and places the boxes again (the line above them may give way)
    void setStage(Stage s);
    /// UX-A7: what is on the screen changed. No Enter, Space or click answers it before kClickGuardMs from its first paint, so the second press of
    /// a double press answers nothing. Esc and the arrows are never held.
    void holdAnswers() { painted_ = false; }
    bool answersHeld() const;
    /// A press on button `button` (0 = «نعم») comes too soon. A refused «نعم» that saves a place starts the wait again, for «نعم» alone (ruling 890).
    bool pressRefused(int button);
    void rebuildKeys();
    void rebuildItems();
    void prepareConfirm();
    void prepareRegionCard();
    void queueSide(int dir);
    void beginPending(const City& city, const QString& source, bool manual);
    bool hasSearchBox() const { return stage_ == Stage::Search && (cities_ != nullptr || tiles_); }
    int tileAt(const QPoint& pos, const Layout& l) const;
    void drawTiles(QPainter& p, const settings::kit::Look& look, const Layout& l);
    void save(const LocationChoice& choice);
    void finish();
    void moveSelection(int delta);
    void ensureVisible();
    QString buttonLabel(int i) const;

    shell::FeatureHost& host_;
    OnboardingHub* hub_;
    CitySearch* cities_ = nullptr;
    Mode mode_;
    Stage stage_ = Stage::Search;
    Stage skipFrom_ = Stage::Search;   // where "no, keep choosing" of the skip question returns to
    QVector<Item> items_;
    int selected_ = 0, first_ = 0;   // first_: first visible row of the list, or of the tile grid
    bool tiles_ = false;
    bool pendingManual_ = false;
    QString pendingSource_ = QStringLiteral("city");
    bool pendingFromProfile_ = false;   // a village of the build's profile: the profile's method stays, no regional method is applied
    place_confirm::Card card_;         // the Confirm stage's card
    time::TimeTrust regionTrust_ = time::TimeTrust::Trusted;   // what regionCard_ was built with
    place_confirm::Card regionCard_;   // the region question's card: the place and today's times from the config the screen will keep (ruling 209)
    int button_ = 0;
    std::optional<City> pending_;
    QString error_;
    bool done_ = false;
    bool painted_ = false;
    std::int64_t paintedAtMs_ = 0;
    std::int64_t refusedYesAtMs_ = -1;   ///< when a press on a «نعم» that saves a place was refused; -1: never
    shell::KeyMap keys_;
    QueryEdit* query_;
    QLineEdit* lat_;
    QLineEdit* lng_;
    QLineEdit* name_;
};

}  // namespace mithnah::onboarding
