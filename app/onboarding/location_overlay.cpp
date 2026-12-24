#include "onboarding/location_overlay.h"

#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QTimer>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

#include "config/region_profile.h"
#include "geo/coordinate_text.h"
#include "text/arabic_digits.h"
#include "onboarding/strings_ar.h"
#include "place_confirm/strings_ar.h"
#include "settings/click_guard.h"
#include "settings/kit.h"
#include "shell/error_presenter.h"
#include "shell/place_text.h"
#include "text/arabic_digits.h"

namespace mithnah::onboarding {

namespace kit = mithnah::settings::kit;

namespace {

/// The place that stays when the first run is skipped: the stored one, which an import may have made another than the build's.
QString skipPlace(const config::Config& c) {
    const config::RegionProfile& r = config::buildRegion();
    const bool other = std::abs(c.location.lat - r.lat) > 1e-9 || std::abs(c.location.lng - r.lng) > 1e-9;
    return other && !c.location.name.isEmpty() ? c.location.name : r.placeNameAr;
}

constexpr int kMaxResults = 40;
constexpr int kCoordsRowId = -1;
constexpr int kSecondRowId = -2;  // skip (first run) or close (settings)
// The sizes of this screen (design px at 1920x1080); notes, hints and the error line are the shared 32, list rows and buttons the shared 40.
constexpr double kDetailMin = 30;                        // a list row's second word shrinks no further than this
constexpr double kTileMin = 38;                          // a village's name in its tile
constexpr double kLabelClose = theme::type::kSmall;      // the labels and the line above the coordinate boxes where 40 and 32 do not fit (the sizes of 1.0.5)
text::TextStyle titleStyle(const kit::Look& look) {
    text::TextStyle st = kit::style(look, theme::type::kTitle, look.pal.textPrimary, Qt::AlignHCenter);
    st.weight = text::kStrong;
    return st;
}

QString coordText(double v) { return text::ltrIsolate(text::toArabicIndic(QString::number(v, 'f', 4)).replace(QLatin1Char('.'), QChar(0x066B))); }

/// What the person typed, shown in the app's own digits (ruling 205): Latin digits and '.' become Arabic-Indic digits and «٫»; every other character
/// stays, so the length (and the caret) does not move. The parser reads both styles.
QString arabicDigitsShown(const QString& s) {
    QString t = text::toArabicIndic(s);
    t.replace(QLatin1Char('.'), QChar(0x066B));
    return t;
}
}  // namespace

void QueryEdit::keyPressEvent(QKeyEvent* e) {
    switch (e->key()) {
        case Qt::Key_Up: emit moveRequested(-1); e->accept(); return;
        case Qt::Key_Down: emit moveRequested(1); e->accept(); return;
        case Qt::Key_PageUp: emit moveRequested(-5); e->accept(); return;
        case Qt::Key_PageDown: emit moveRequested(5); e->accept(); return;
        case Qt::Key_Left:
            if (tilesMode && text().isEmpty()) { emit sideRequested(1); e->accept(); return; }   // right to left: Left is the next tile
            settings::kit::LineEdit::keyPressEvent(e);
            return;
        case Qt::Key_Right:
            if (tilesMode && text().isEmpty()) { emit sideRequested(-1); e->accept(); return; }
            settings::kit::LineEdit::keyPressEvent(e);
            return;
        default: settings::kit::LineEdit::keyPressEvent(e);
    }
}

LocationOverlay::LocationOverlay(shell::FeatureHost& host, OnboardingHub* hub, Mode mode, QWidget* parent)
    : shell::Overlay(mode == Mode::Onboarding ? QString::fromLatin1(shell::ids::kOnboarding) : QString::fromLatin1(ids::kLocationPicker),
                     mode == Mode::Onboarding ? shell::level::kOnboarding : shell::level::kModal, parent),
      host_(host),
      hub_(hub),
      mode_(mode),
      query_(new QueryEdit(this)),
      lat_(new kit::LineEdit(this)),
      lng_(new kit::LineEdit(this)),
      name_(new kit::LineEdit(this)) {
    setFocusPolicy(Qt::StrongFocus);
    for (QLineEdit* e : {static_cast<QLineEdit*>(query_), lat_, lng_, name_}) {
        e->setFrame(false);
        e->setLayoutDirection(Qt::RightToLeft);
        e->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);   // leading is the right side here; AlignRight is mirrored for the hint text, which then stands at the left
    }
    name_->setMaxLength(config::kMaxLocationName + 20);  // longer is refused with a message, not silently cut
    query_->setMaxLength(60);
    query_->setPlaceholderText(str(Str::SearchHint));   // drawn by the edit itself: the card painted behind it is covered by the opaque edit
    lat_->setMaxLength(512);   // a pin copied from a map app is pasted here (ruling 192); a plain number is still checked as before
    lng_->setMaxLength(24);
    connect(query_, &QLineEdit::textChanged, this, [this](const QString& q) {
        selected_ = 0;
        first_ = 0;
        button_ = -1;
        Q_UNUSED(q);
        rebuildItems();
        update();
    });
    connect(query_, &QLineEdit::returnPressed, this, [this] { if (!pressRefused(button_)) activate(); });
    connect(query_, &QueryEdit::moveRequested, this, [this](int d) { moveSelection(d); });
    connect(query_, &QueryEdit::sideRequested, this, [this](int dir) { queueSide(dir); });
    for (QLineEdit* e : {lat_, lng_}) connect(e, &QLineEdit::textEdited, this, [e](const QString& t) {
        const QString shown = arabicDigitsShown(t);
        if (shown == t) return;
        const int caret = e->cursorPosition();
        e->setText(shown);
        e->setCursorPosition(caret);
    });
    connect(lat_, &QLineEdit::returnPressed, this, [this] { lng_->setFocus(); });
    connect(lng_, &QLineEdit::returnPressed, this, [this] { name_->setFocus(); });
    connect(name_, &QLineEdit::returnPressed, this, [this] { submitCoords(); });
    for (QLineEdit* e : {lat_, lng_, name_}) connect(e, &QLineEdit::textChanged, this, [this] {
        if (!error_.isEmpty()) setError(QString());
    });
    connect(&host_.theme, &theme::ThemeController::changed, this, [this] { layoutWidgets(); update(); });
    // the first run is answered elsewhere (a phone, an import): nothing is left to ask
    connect(&host_.config, &config::ConfigStore::changed, this, [this] {
        if (mode_ == Mode::Onboarding && host_.config.config().onboardingCompleted) finish();
    });

    cities_ = hub_ ? hub_->cities() : nullptr;
    button_ = -1;
    tiles_ = hasPlaces();   // the region's villages first (ruling 191); a build without places keeps today's list
    query_->tilesMode = tiles_;
    if (tiles_) query_->setPlaceholderText(str(Str::PlacesHint));
    if (mode_ == Mode::Onboarding && !config::buildRegion().placeNameAr.isEmpty()) {   // the first thing a new mosque is asked (ruling 174)
        stage_ = Stage::Region;
        button_ = 0;   // «نعم»
    }
    if (stage_ == Stage::Region) {
        prepareRegionCard();
        auto* look = new QTimer(this);   // the clock may be set while the question is up, and nothing tells this screen
        connect(look, &QTimer::timeout, this, [this] {
            if (stage_ != Stage::Region || host_.timeTrust() == regionTrust_) return;
            prepareRegionCard();
            update();
        });
        look->start(1000);
    }
    rebuildItems();
    rebuildKeys();
}

void LocationOverlay::prepareRegionCard() {
    config::Config c = host_.config.config();
    applyRegionDefault(c);   // the card shows what «نعم» saves, not a place an import or an unfinished run left
    place_confirm::PointInput in;
    in.name = c.location.name;
    in.lat = c.location.lat;
    in.lng = c.location.lng;
    in.zone = c.zone;
    place_confirm::Sources src;
    src.regions = hub_ ? hub_->regions() : nullptr;
    regionTrust_ = host_.timeTrust();
    regionCard_ = place_confirm::buildCard(in, src, c, host_.clock.nowUtc(), regionTrust_);   // with the method «نعم» saves
}

// ---- items and stages ------------------------------------------------------------------------------------------------------------

bool LocationOverlay::hasPlaces() const { return !config::buildRegion().places.isEmpty(); }

void LocationOverlay::showOtherCities() {
    if (stage_ != Stage::Search) return;
    holdAnswers();
    tiles_ = false;
    query_->tilesMode = false;
    query_->setPlaceholderText(str(Str::SearchHint));
    query_->clear();
    selected_ = first_ = 0;
    button_ = -1;
    rebuildItems();
    rebuildKeys();
    layoutWidgets();
    update();
}

void LocationOverlay::showPlaces() {
    if (stage_ != Stage::Search || !hasPlaces()) return;
    holdAnswers();
    tiles_ = true;
    query_->tilesMode = true;
    query_->setPlaceholderText(str(Str::PlacesHint));
    query_->clear();
    selected_ = first_ = 0;
    button_ = -1;
    rebuildItems();
    rebuildKeys();
    layoutWidgets();
    update();
}

void LocationOverlay::queueSide(int dir) {
    if (stage_ != Stage::Search) return;
    if (button_ >= 0) {
        button_ = 1 - button_;
        update();
        return;
    }
    select(selected_ + dir);
}

void LocationOverlay::rebuildItems() {
    items_.clear();
    if (stage_ != Stage::Search) return;
    if (tiles_) {
        // the villages of the profile, in its order, filtered by the folded Arabic name (or an alternative spelling): every word of the query
        // must occur in one of the names (the rule of the city search)
        const QStringList words = CitySearch::normalize(query_->text()).split(QLatin1Char(' '), Qt::SkipEmptyParts);
        const auto& places = config::buildRegion().places;
        for (int i = 0; i < places.size(); ++i) {
            QStringList names{CitySearch::normalize(places[i].nameAr)};
            for (const QString& alt : places[i].altNames) names << CitySearch::normalize(alt);
            const QString all = names.join(QLatin1Char(' '));
            bool every = true;
            for (const QString& w : words) every = every && all.contains(w);
            if (!every) continue;
            Item it;
            it.label = places[i].nameAr;
            it.cityId = places[i].cityId;
            it.place = i;
            items_.push_back(it);
        }
    } else if (cities_) {
        const QString q = query_->text();
        if (q.trimmed().isEmpty()) {
            for (const Shortcut& s : cities_->shortcuts()) {
                const auto city = cities_->byId(s.cityId);
                if (!city) continue;
                Item it;
                it.label = s.labelAr;
                it.detail = shell::place::countryNameAr(city->country);
                it.cityId = city->id;
                items_.push_back(it);
            }
        } else {
            for (const City& c : cities_->search(q, kMaxResults)) {
                Item it;
                it.label = c.displayName();
                it.detail = shell::place::countryNameAr(c.country);   // the Latin spelling is the label only when there is no Arabic name
                it.cityId = c.id;
                items_.push_back(it);
            }
        }
    }
    selected_ = std::clamp(selected_, 0, std::max(0, static_cast<int>(items_.size()) - 1));
}

void LocationOverlay::setStage(Stage s) {
    stage_ = s;
    holdAnswers();
    error_.clear();
    button_ = (s == Stage::Search) ? -1 : 0;
    rebuildItems();
    rebuildKeys();
    layoutWidgets();
    if (s == Stage::Search) { if (cities_ || tiles_) query_->setFocus(Qt::OtherFocusReason); else setFocus(Qt::OtherFocusReason); }
    else if (s == Stage::Coords) lat_->setFocus(Qt::OtherFocusReason);
    else setFocus(Qt::OtherFocusReason);
    update();
}

const shell::KeyMap& LocationOverlay::searchKeys() {
    static const shell::KeyMap map = [] {
        shell::KeyMap m;
        m.add({Qt::Key_Up}, QStringLiteral("up"), str(Str::KeyUp));
        m.add({Qt::Key_Down}, QStringLiteral("down"), str(Str::KeyDown));
        m.add({Qt::Key_Return, Qt::Key_Enter}, QStringLiteral("activate"), str(Str::KeyChoose));
        m.add({Qt::Key_Left, Qt::Key_Right}, QStringLiteral("switch"), str(Str::KeySwitch));
        return m;
    }();
    return map;
}

void LocationOverlay::rebuildKeys() {
    keys_ = shell::KeyMap();
    switch (stage_) {
        case Stage::Search:
            keys_ = searchKeys();
            break;
        case Stage::Region:
        case Stage::Confirm:
        case Stage::SkipConfirm:
            keys_.add({Qt::Key_Left, Qt::Key_Right}, QStringLiteral("switch"), str(Str::KeySwitch));
            keys_.add({Qt::Key_Return, Qt::Key_Enter, Qt::Key_Space}, QStringLiteral("activate"), str(Str::KeyChoose));
            break;
        case Stage::Coords: break;  // the fields own the keys
    }
}

QString LocationOverlay::buttonLabel(int i) const {
    switch (stage_) {
        case Stage::Search:
            return i == 0 ? str(tiles_ ? Str::OtherCities : Str::CoordsButton) : (mode_ == Mode::Onboarding ? str(Str::Skip).arg(skipPlace(host_.config.config())) : str(Str::Close));
        case Stage::Region: return i == 0 ? str(Str::RegionYes).arg(config::buildRegion().placeNameAr) : str(Str::RegionNo);
        case Stage::Confirm: return i == 0 ? place_confirm::str(place_confirm::Str::Yes) : place_confirm::str(place_confirm::Str::No);
        case Stage::Coords: return i == 0 ? str(Str::Save) : str(Str::Back);
        case Stage::SkipConfirm: return i == 0 ? str(Str::SkipNo) : str(Str::SkipYes);
    }
    return QString();
}

void LocationOverlay::setQuery(const QString& query) { query_->setText(query); }

void LocationOverlay::select(int index) {
    if (items_.isEmpty()) return;
    selected_ = std::clamp(index, 0, static_cast<int>(items_.size()) - 1);
    button_ = -1;
    ensureVisible();
    update();
}

void LocationOverlay::moveSelection(int delta) {
    if (stage_ != Stage::Search) return;
    if (tiles_ && button_ < 0) {   // Up/Down move by a row of the grid; down from the last row reaches the buttons
        const int cols = std::max(1, computeLayout().cols);
        const int last = static_cast<int>(items_.size()) - 1;
        if (delta > 0 && (items_.isEmpty() || selected_ / cols >= last / cols)) {
            button_ = 0;
            setFocus(Qt::OtherFocusReason);
            update();
            return;
        }
        if (delta < 0 && selected_ < cols) return;   // the first row: nothing above
        select(delta > 0 ? std::min(selected_ + delta * cols, last) : std::max(0, selected_ + delta * cols));
        return;
    }
    if (button_ >= 0) {  // up from the buttons returns to the list
        if (delta < 0) {
            button_ = -1;
            query_->setFocus();
            update();
        }
        return;
    }
    const int last = static_cast<int>(items_.size()) - 1;
    if (delta > 0 && selected_ >= last) {  // down past the end reaches the two buttons
        button_ = 0;
        setFocus(Qt::OtherFocusReason);
        update();
        return;
    }
    select(selected_ + delta);
}

void LocationOverlay::ensureVisible() {
    const Layout l = computeLayout();
    if (l.visibleRows <= 0) return;
    const int at = tiles_ ? selected_ / std::max(1, l.cols) : selected_;   // first_ counts rows of the grid, or rows of the list
    if (at < first_) first_ = at;
    if (at >= first_ + l.visibleRows) first_ = at - l.visibleRows + 1;
    first_ = std::max(0, first_);
}

int LocationOverlay::tileColumns() const { return computeLayout().cols; }
int LocationOverlay::visibleRows() const { return computeLayout().visibleRows; }

int LocationOverlay::tileAt(const QPoint& pos, const Layout& l) const {
    if (!tiles_ || !l.list.contains(pos) || l.rowHeight <= 0 || l.tileW <= 0) return -1;
    const int row = (pos.y() - l.list.top()) / l.rowHeight;
    if ((pos.y() - l.list.top()) % l.rowHeight >= l.tileH) return -1;   // the gap under a tile
    const int step = l.tileW + l.tileGap;
    const int col = (l.list.right() - pos.x()) / step;                  // right to left: the first tile is at the right edge
    if ((l.list.right() - pos.x()) % step >= l.tileW || col >= l.cols) return -1;
    const int idx = (first_ + row) * l.cols + col;
    return idx < items_.size() ? idx : -1;
}

void LocationOverlay::beginPending(const City& city, const QString& source, bool manual) {
    pending_ = city;
    pendingSource_ = source;
    pendingManual_ = manual;
    // a point inside the build's own region keeps the profile's method: «نعم» in the region question and a village tile say the same thing
    const config::RegionProfile& r = config::buildRegion();
    pendingFromProfile_ = r.radiusKm > 0 && geo::distanceKm(city.lat, city.lng, r.lat, r.lng) <= r.radiusKm;
    prepareConfirm();
    setStage(Stage::Confirm);
}

void LocationOverlay::choose(int index) {
    if (index < 0 || index >= items_.size()) return;
    if (items_[index].place >= 0) {   // a village of the profile: its own name, point and the region's zone
        const config::RegionProfile::Place& pl = config::buildRegion().places[items_[index].place];
        City c;
        c.id = pl.cityId;
        c.nameAr = pl.nameAr;
        c.lat = pl.lat;
        c.lng = pl.lng;
        c.zone = config::buildRegion().zone;
        beginPending(c, QStringLiteral("city"), false);
        return;
    }
    if (!cities_) return;
    const auto city = cities_->byId(items_[index].cityId);
    if (!city) return;
    beginPending(*city, QStringLiteral("city"), false);
}

// What the operator reads before a point is kept: the nearest named place (ruling 193, for a point typed or pasted) and the day's five prayer
// times, from the shared confirmation card (place_confirm), the same one a phone's proposal shows.
void LocationOverlay::prepareConfirm() {
    card_ = place_confirm::Card();
    if (!pending_) return;
    place_confirm::PointInput in;
    in.name = pending_->displayName();
    in.lat = pending_->lat;
    in.lng = pending_->lng;
    in.zone = pending_->zone;
    in.showNear = pendingManual_;
    in.regionalMethod = mode_ == Mode::Onboarding && !pendingFromProfile_;
    place_confirm::Sources src;
    src.cities = hub_ ? hub_->cityIndex() : nullptr;
    src.regions = hub_ ? hub_->regions() : nullptr;
    card_ = place_confirm::buildCard(in, src, host_.config.config(), host_.clock.nowUtc(), host_.timeTrust());
}

void LocationOverlay::activate() {
    switch (stage_) {
        case Stage::Search:
            if (button_ == 0) { if (tiles_) showOtherCities(); else showCoords(); }
            else if (button_ == 1) { if (mode_ == Mode::Onboarding) askSkip(); else emit closeRequested(); }
            else if (!items_.isEmpty()) choose(selected_);
            break;
        case Stage::Region: button_ == 1 ? regionNo() : regionYes(); break;
        case Stage::Confirm: button_ == 1 ? confirmNo() : confirmYes(); break;
        case Stage::Coords: button_ == 1 ? back() : submitCoords(); break;
        case Stage::SkipConfirm: button_ == 1 ? skipYes() : skipNo(); break;
    }
}

bool LocationOverlay::onAction(const QString& a) {
    if (a == QLatin1String("up")) moveSelection(-1);
    else if (a == QLatin1String("down")) moveSelection(1);
    else if (a == QLatin1String("activate")) {
        if (!pressRefused(button_)) activate();
    }
    else if (a == QLatin1String("switch")) {
        if (stage_ == Stage::Search) {
            if (button_ >= 0) { button_ = 1 - button_; update(); }
        } else {
            button_ = 1 - std::max(0, button_);
            update();
        }
    } else return false;
    return true;
}

bool LocationOverlay::answersHeld() const { return !painted_ || settings::guard::nowMs() - paintedAtMs_ < settings::kClickGuardMs; }

bool LocationOverlay::pressRefused(int button) {
    const bool saves = button != 1 && (stage_ == Stage::Region || stage_ == Stage::Confirm);
    const bool again = saves && refusedYesAtMs_ >= 0 && settings::guard::nowMs() - refusedYesAtMs_ < settings::kClickGuardMs;
    if (!answersHeld() && !again) return false;
    if (saves) refusedYesAtMs_ = settings::guard::nowMs();   // the second press of the same double click saves no place either (ruling 890)
    return true;
}

// ---- stage actions ---------------------------------------------------------------------------------------------------------------

void LocationOverlay::regionYes() {
    if (stage_ != Stage::Region) return;
    const common::Status s = confirmDefaultLocation(host_.config, host_.clock);
    if (!s.ok()) {
        setError(str(Str::SaveFailed));
        host_.errors().show(s.error(), host_.config.config().supportContact);
        return;
    }
    finish();
}

void LocationOverlay::regionNo() {
    if (stage_ != Stage::Region) return;
    setStage(Stage::Search);
}

void LocationOverlay::confirmYes() {
    if (stage_ != Stage::Confirm || !pending_) return;
    LocationChoice c;
    c.lat = pending_->lat;
    c.lng = pending_->lng;
    c.name = pending_->displayName();
    c.zone = pending_->zone;
    c.source = pendingSource_;
    save(c);
}

void LocationOverlay::confirmNo() {
    if (stage_ != Stage::Confirm) return;
    const bool typed = pendingManual_;
    pending_.reset();
    setStage(typed ? Stage::Coords : Stage::Search);   // a typed point goes back to its boxes, still filled in
}

void LocationOverlay::showCoords() {
    if (stage_ != Stage::Search && stage_ != Stage::Confirm) return;
    pending_.reset();
    const config::Config& c = host_.config.config();
    lat_->setText(coordText(c.location.lat).remove(QChar(0x2066)).remove(QChar(0x2069)));
    lng_->setText(coordText(c.location.lng).remove(QChar(0x2066)).remove(QChar(0x2069)));
    name_->clear();
    setStage(Stage::Coords);
}

// The one way the message changes: the line above the coordinates gives way to an error, or comes back without one (computeLayout), so the
// three boxes are placed again with the drawing; setting error_ alone would leave them where the old layout had them.
void LocationOverlay::setError(const QString& message) {
    error_ = message;
    layoutWidgets();
    update();
}

void LocationOverlay::submitCoords() {
    if (stage_ != Stage::Coords) return;
    // a pin copied from a map app may be pasted into the first box (ruling 192): the numbers it holds fill both boxes
    if (!parseLatitude(lat_->text())) {
        const auto pasted = geo::parseCoordinateText(lat_->text());
        if (pasted.ok()) {
            lat_->setText(text::toArabicIndic(QString::number(pasted.value().lat, 'f', 6)).replace(QLatin1Char('.'), QChar(0x066B)));
            lng_->setText(text::toArabicIndic(QString::number(pasted.value().lng, 'f', 6)).replace(QLatin1Char('.'), QChar(0x066B)));
        } else if (pasted.error().code != "geo.no_coordinates" && pasted.error().code != "geo.empty") {
            // a short link, a short plus code, out of range, too long: said as it is, with what to copy instead (UX-D1: the title and the hint; the person mends it here)
            setError(shell::ErrorPresenter::panelText(pasted.error().code, shell::ErrorPresenter::Help::OnTheSpot, QString()));
            lat_->setFocus();
            return;
        }
    }
    const auto lat = parseLatitude(lat_->text());
    if (!lat) { setError(str(Str::ErrLat)); lat_->setFocus(); return; }
    const auto lng = parseLongitude(lng_->text());
    if (!lng) { setError(str(Str::ErrLng)); lng_->setFocus(); return; }
    const QString name = name_->text().trimmed();
    if (name.size() > config::kMaxLocationName) { setError(str(Str::ErrName)); name_->setFocus(); return; }
    lat_->setText(arabicDigitsShown(lat_->text()));   // the boxes show «٫» and Arabic-Indic digits whichever style was typed or pasted
    lng_->setText(arabicDigitsShown(lng_->text()));
    City point;
    point.lat = *lat;
    point.lng = *lng;
    point.nameAr = name.isEmpty() ? str(Str::DefaultName) : name;
    if (cities_) {
        if (const auto near = cities_->nearest(*lat, *lng)) point.zone = near->zone;  // the zone of the nearest listed city
    }
    beginPending(point, QStringLiteral("manual"), true);   // ruling 193: «قرب: …» and the day's times are shown before anything is kept
}

void LocationOverlay::askSkip() {
    if (mode_ != Mode::Onboarding || stage_ == Stage::SkipConfirm) return;
    skipFrom_ = stage_ == Stage::Region ? Stage::Region : Stage::Search;
    setStage(Stage::SkipConfirm);
}

void LocationOverlay::skipNo() {
    if (stage_ != Stage::SkipConfirm) return;
    setStage(skipFrom_);
}

void LocationOverlay::skipYes() {
    if (stage_ != Stage::SkipConfirm) return;
    const common::Status s = skipOnboarding(host_.config);
    if (!s.ok()) {
        setError(str(Str::SaveFailed));
        host_.errors().show(s.error(), host_.config.config().supportContact);
        return;
    }
    finish();
}

void LocationOverlay::back() {
    switch (stage_) {
        case Stage::Search:
            if (!tiles_ && hasPlaces()) { showPlaces(); break; }   // from the city list back to the villages
            [[fallthrough]];
        case Stage::Region:
            if (mode_ == Mode::Onboarding) askSkip();
            else emit closeRequested();
            break;
        case Stage::Confirm: confirmNo(); break;
        case Stage::Coords:
        case Stage::SkipConfirm: setStage(Stage::Search); break;
    }
}

void LocationOverlay::save(const LocationChoice& choice) {
    const bool first = mode_ == Mode::Onboarding;
    const common::Status s = applyLocation(host_.config, host_.clock, choice, first,
                                              first && hub_ && !pendingFromProfile_ ? hub_->regions() : nullptr);
    if (!s.ok()) {
        setError(str(Str::SaveFailed));
        host_.errors().show(s.error(), host_.config.config().supportContact);
        return;
    }
    finish();
}

void LocationOverlay::finish() {
    done_ = true;
    emit closeRequested();
}

bool LocationOverlay::requestClose() {
    if (done_) return true;
    if (mode_ == Mode::Settings) {
        if (stage_ == Stage::Search && (tiles_ || !hasPlaces())) return true;
        back();
        return false;
    }
    back();  // first run: Esc goes back; at the first stage it asks to skip; nothing else closes it
    return false;
}

// ---- layout and painting ---------------------------------------------------------------------------------------------------------

LocationOverlay::Layout LocationOverlay::computeLayout() const {
    const kit::Look look(&host_.theme, window()->size());
    Layout l;
    const int margin = look.px(theme::space::k6);
    const int W = std::min(width() - 2 * margin, look.px(1500));
    const int x0 = (width() - W) / 2;
    int y = margin;
    const QString title = stage_ == Stage::Confirm ? place_confirm::str(place_confirm::Str::Title)
                          : stage_ == Stage::Region ? str(Str::RegionTitle).arg(config::buildRegion().placeNameAr)
                          : stage_ == Stage::Coords ? str(Str::CoordsTitle)
                          : stage_ == Stage::SkipConfirm ? str(Str::SkipTitle)
                          : (mode_ == Mode::Onboarding ? str(Str::Title) : str(Str::SettingsTitle));
    const int th = kit::blockHeight(title, titleStyle(look), W);
    l.title = QRect(x0, y, W, th);
    y += th;
    const QString sub = stage_ == Stage::Search ? (tiles_ ? str(Str::PlacesSubtitle) : mode_ == Mode::Onboarding ? str(Str::Subtitle) : str(Str::SettingsSubtitle)) : QString();
    const int sh = kit::blockHeight(sub, kit::style(look, kit::kNoteText, look.pal.textMuted, Qt::AlignHCenter), W);
    l.subtitle = QRect(x0, y, W, sh);
    y += sh + look.px(theme::space::k3);
    const int btnH = kit::linePitch(look, theme::type::kBody) + look.px(26);
    const int btnW = (W - look.px(theme::space::k4)) / 2;
    const int gap = look.px(theme::space::k4);
    const int fieldH = kit::linePitch(look, 40) + look.px(16);
    const int bottom = height() - margin;
    l.buttons[0] = QRect(x0 + W - btnW, bottom - btnH, btnW, btnH);  // right: the main / safe choice
    l.buttons[1] = QRect(x0, bottom - btnH, btnW, btnH);
    const int contentBottom = bottom - btnH - gap;
    // two lines of small text, and more when an error with its hint needs them (UX-D1: the title and the hint of a pasted link stand here)
    int messageH = kit::linePitch(look, kit::kNoteText) * 2;
    if (!error_.isEmpty()) messageH = std::max(messageH, kit::blockHeight(error_, kit::style(look, kit::kNoteText, look.pal.dangerText, Qt::AlignHCenter), W));
    l.message = QRect(x0, contentBottom - messageH, W, messageH);
    switch (stage_) {
        case Stage::Search: {
            l.field = QRect(x0, y, W, fieldH);
            y += fieldH + gap;
            l.list = QRect(x0, y, W, std::max(0, l.message.top() - y));
            if (tiles_) {
                // the villages as a grid, filled from the right edge (right to left); a tile is wide enough for a long village name
                l.tileGap = look.px(10);
                l.cols = std::clamp((W + l.tileGap) / (look.px(290) + l.tileGap), 2, 5);
                l.tileW = (W - (l.cols - 1) * l.tileGap) / l.cols;
                l.tileH = kit::linePitch(look, kit::kRowText) + look.px(24);
                l.rowHeight = l.tileH + l.tileGap;
                l.visibleRows = std::max(0, (l.list.height() + l.tileGap) / l.rowHeight);
            } else {
                l.rowHeight = kit::linePitch(look, 40) + look.px(22);
                l.visibleRows = std::max(0, l.list.height() / l.rowHeight);
            }
            break;
        }
        case Stage::Coords: {
            // latitude (right) and longitude (left) share a row so the three fields and the message fit a 720 px screen
            const int half = (W - gap) / 2;
            auto place = [&](bool withHint) {
                int yy = y;
                const int labelH = kit::linePitch(look, l.large ? kit::kRowText : kLabelClose);
                const int hintH = withHint ? kit::blockHeight(str(Str::CoordsHint), kit::style(look, l.large ? kit::kNoteText : kLabelClose, look.pal.textMuted, Qt::AlignHCenter), W) : 0;
                l.card = QRect(x0, yy, W, hintH);
                yy += withHint ? hintH + gap : 0;
                l.coordLabel[0] = QRect(x0 + W - half, yy, half, labelH);
                l.coordLabel[1] = QRect(x0, yy, half, labelH);
                l.coordField[0] = QRect(x0 + W - half, yy + labelH, half, fieldH);
                l.coordField[1] = QRect(x0, yy + labelH, half, fieldH);
                yy += labelH + fieldH + gap / 2;
                l.coordLabel[2] = QRect(x0, yy, W, labelH);
                l.coordField[2] = QRect(x0, yy + labelH, W, fieldH);
                return l.coordField[2].bottom() + 1;
            };
            // Where the large labels would reach into the message, the sizes of 1.0.5 are used.
            // The explaining line above the boxes gives way, and only then, when an error with its hint would otherwise reach into the last box (UX-D1): the hint of
            // a pasted link says what to copy instead, which is what that line explains.
            l.large = true;
            if (place(true) > l.message.top()) {
                l.large = false;
                if (place(true) > l.message.top() && !error_.isEmpty()) place(false);
            }
            break;
        }
        case Stage::Region:
        case Stage::Confirm:
        case Stage::SkipConfirm: {
            int cardBottom = contentBottom;
            if (mode_ == Mode::Onboarding) {   // UX-A6: the line that says how to answer stands between the card and the buttons
                const int hintH = kit::blockHeight(str(Str::ChooseHint), kit::style(look, kit::kNoteText, look.pal.textMuted, Qt::AlignHCenter), W);
                l.hint = QRect(x0, contentBottom - hintH, W, hintH);
                cardBottom = l.hint.top() - look.px(theme::space::k2);
            }
            l.card = QRect(x0, y, W, std::max(0, cardBottom - y));
            break;
        }
    }
    return l;
}

place_confirm::CardLayout LocationOverlay::cardLayout() const {
    const kit::Look look(&host_.theme, window()->size());
    const bool region = stage_ == Stage::Region;
    return place_confirm::layoutCard(look, computeLayout().card, region ? regionCard_ : card_, region ? str(Str::RegionText) : QString());
}

void LocationOverlay::layoutWidgets() {
    if (width() <= 0) return;
    const kit::Look look(&host_.theme, window()->size());
    const Layout l = computeLayout();
    const int padX = look.px(12), padY = look.px(4);
    auto place = [&](QLineEdit* e, const QRect& r, bool visible) {
        e->setVisible(visible);
        if (!visible) return;
        kit::styleLineEdit(e, look, 40);
        e->setGeometry(r.adjusted(padX, padY, -padX, -padY));
    };
    place(query_, l.field, hasSearchBox());
    place(lat_, l.coordField[0], stage_ == Stage::Coords);
    place(lng_, l.coordField[1], stage_ == Stage::Coords);
    place(name_, l.coordField[2], stage_ == Stage::Coords);
}

void LocationOverlay::resizeEvent(QResizeEvent*) { layoutWidgets(); }

void LocationOverlay::focusInEvent(QFocusEvent*) {
    // the overlay manager gives the keyboard to the overlay itself: pass it on to the field the stage types in
    if (hasSearchBox() && button_ < 0) query_->setFocus(Qt::OtherFocusReason);
    else if (stage_ == Stage::Coords) lat_->setFocus(Qt::OtherFocusReason);
}

void LocationOverlay::showEvent(QShowEvent*) {
    layoutWidgets();
    if (hasSearchBox()) query_->setFocus(Qt::OtherFocusReason);
    else setFocus(Qt::OtherFocusReason);
}

void LocationOverlay::paintEvent(QPaintEvent*) {
    if (!painted_) {   // counted from the first paint, not from the change: a slow PC draws it late
        painted_ = true;
        paintedAtMs_ = settings::guard::nowMs();
    }
    const kit::Look look(&host_.theme, window()->size());
    const Layout l = computeLayout();
    QPainter p(this);
    p.fillRect(rect(), look.pal.bgBase);
    p.setRenderHint(QPainter::Antialiasing);

    const QString title = stage_ == Stage::Confirm ? place_confirm::str(place_confirm::Str::Title)
                          : stage_ == Stage::Region ? str(Str::RegionTitle).arg(config::buildRegion().placeNameAr)
                          : stage_ == Stage::Coords ? str(Str::CoordsTitle)
                          : stage_ == Stage::SkipConfirm ? str(Str::SkipTitle)
                          : (mode_ == Mode::Onboarding ? str(Str::Title) : str(Str::SettingsTitle));
    kit::drawBlock(&p, l.title, title, titleStyle(look));
    if (stage_ == Stage::Search)
        kit::drawBlock(&p, l.subtitle, tiles_ ? str(Str::PlacesSubtitle) : mode_ == Mode::Onboarding ? str(Str::Subtitle) : str(Str::SettingsSubtitle),
                       kit::style(look, kit::kNoteText, look.pal.textMuted, Qt::AlignHCenter));

    const int pad = look.px(14);
    switch (stage_) {
        case Stage::Search: {
            if (!cities_ && !tiles_) {
                kit::drawBlock(&p, l.list, str(Str::LoadFailed), kit::style(look, theme::type::kBody, look.pal.dangerText, Qt::AlignHCenter));
                break;
            }
            p.setBrush(look.pal.bgInset);
            p.setPen(QPen(look.pal.hairline, 1));   // one focus mark on the screen: the selected row (ruling 207); the field has a plain border
            p.drawRoundedRect(l.field, look.m.px(theme::radius::kSm), look.m.px(theme::radius::kSm));
            if (query_->text().isEmpty())
                kit::drawLine(&p, l.field.adjusted(pad, 0, -pad, 0), query_->placeholderText(), kit::style(look, kit::kRowText, look.pal.textFaint, Qt::AlignRight));
            if (tiles_) {
                drawTiles(p, look, l);
                kit::drawBlock(&p, l.message, str(Str::OfflineNote), kit::style(look, kit::kNoteText, look.pal.textFaint, Qt::AlignHCenter));
                break;
            }
            // list
            p.save();
            p.setClipRect(l.list);
            const bool presets = query_->text().trimmed().isEmpty();
            int y = l.list.top();
            if (items_.isEmpty()) {
                kit::drawBlock(&p, l.list.adjusted(0, look.px(10), 0, 0), str(Str::NoResults), kit::style(look, theme::type::kBody, look.pal.textMuted, Qt::AlignHCenter));
            }
            for (int i = first_; i < items_.size() && y + l.rowHeight <= l.list.bottom() + 1; ++i, y += l.rowHeight) {
                const QRect r(l.list.left(), y, l.list.width(), l.rowHeight - look.px(6));
                const bool sel = i == selected_ && button_ < 0;
                kit::drawRowGround(&p, look, r, sel);
                const QRect words = r.adjusted(pad, 0, -look.px(32), 0);   // clear of the focus bar
                text::TextStyle name = kit::style(look, kit::kRowText, look.pal.textPrimary, Qt::AlignRight);
                if (sel) name.weight = text::kStrong;
                kit::drawLine(&p, words, items_[i].label, name);
                kit::drawLine(&p, words, items_[i].detail, kit::style(look, kit::kNoteText, look.pal.textMuted, Qt::AlignLeft));
            }
            p.restore();
            kit::drawLine(&p, QRect(l.list.left(), l.list.top() - 0, l.list.width(), 0), QString(), kit::style(look, kDetailMin, look.pal.textMuted));
            Q_UNUSED(presets);
            kit::drawBlock(&p, l.message, str(Str::OfflineNote), kit::style(look, kit::kNoteText, look.pal.textFaint, Qt::AlignHCenter));
            break;
        }
        case Stage::Confirm:
            if (!pending_) break;
            place_confirm::paintCard(&p, look, l.card, card_);   // the one card of every confirmation (rulings 193, 201)
            break;
        case Stage::Region: {
            // what "yes" confirms, from the config the screen will keep: the place and today's times (ruling 209; no coordinates, no zone line: 204)
            place_confirm::paintCard(&p, look, l.card, regionCard_, str(Str::RegionText));
            break;
        }
        case Stage::SkipConfirm:
            kit::drawCard(&p, look, l.card);
            kit::drawBlock(&p, l.card.adjusted(pad * 2, pad * 2, -pad * 2, -pad * 2), str(Str::SkipText).arg(skipPlace(host_.config.config())), kit::style(look, theme::type::kBody, look.pal.textSecondary, Qt::AlignHCenter));
            break;
        case Stage::Coords: {
            if (!l.card.isEmpty()) kit::drawBlock(&p, l.card, str(Str::CoordsHint), kit::style(look, l.large ? kit::kNoteText : kLabelClose, look.pal.textMuted, Qt::AlignHCenter));
            const QLineEdit* edits[3] = {lat_, lng_, name_};
            const Str labels[3] = {Str::Lat, Str::Lng, Str::Name};
            for (int i = 0; i < 3; ++i) {
                kit::drawLine(&p, l.coordLabel[i], str(labels[i]), kit::style(look, l.large ? kit::kRowText : kLabelClose, look.pal.textSecondary, Qt::AlignRight));
                p.setBrush(look.pal.bgInset);
                p.setPen(edits[i]->hasFocus() ? QPen(look.pal.accentBright, std::max(3, look.px(7))) : QPen(look.pal.hairline, 1));
                p.drawRoundedRect(l.coordField[i], look.m.px(theme::radius::kSm), look.m.px(theme::radius::kSm));
            }
            break;
        }
    }
    if (error_.isEmpty() && !l.hint.isEmpty())
        kit::drawBlock(&p, l.hint, str(Str::ChooseHint), kit::style(look, kit::kNoteText, look.pal.textMuted, Qt::AlignHCenter));
    if (!error_.isEmpty())
        kit::drawBlock(&p, l.message, error_, kit::style(look, kit::kNoteText, look.pal.dangerText, Qt::AlignHCenter));
    for (int i = 0; i < 2; ++i) {
        const bool focus = button_ == i;
        kit::drawButton(&p, look, l.buttons[i], buttonLabel(i), i == 0 && stage_ != Stage::Search ? kit::ButtonKind::Primary : kit::ButtonKind::Normal, focus, true,
                        theme::type::kBody);
    }
}

void LocationOverlay::drawTiles(QPainter& p, const kit::Look& look, const Layout& l) {
    p.save();
    p.setClipRect(l.list);
    if (items_.isEmpty()) {
        kit::drawBlock(&p, l.list.adjusted(0, look.px(10), 0, 0), str(Str::NoPlaceMatch), kit::style(look, theme::type::kBody, look.pal.textMuted, Qt::AlignHCenter));
    }
    const int pad = look.px(10);
    for (int row = 0; row < l.visibleRows; ++row) {
        for (int col = 0; col < l.cols; ++col) {
            const int i = (first_ + row) * l.cols + col;
            if (i >= items_.size()) break;
            const int x = l.list.right() + 1 - l.tileW - col * (l.tileW + l.tileGap);   // right to left
            const QRect r(x, l.list.top() + row * l.rowHeight, l.tileW, l.tileH);
            const bool sel = i == selected_ && button_ < 0;
            kit::drawRowGround(&p, look, r, sel, true);
            kit::drawFit(&p, look, r.adjusted(pad, 0, -look.px(22), 0), items_[i].label, kit::kRowText, kTileMin, look.pal.textPrimary, Qt::AlignHCenter, sel);
        }
    }
    p.restore();
}

void LocationOverlay::mousePressEvent(QMouseEvent* e) {
    const Layout l = computeLayout();
    for (int i = 0; i < 2; ++i) {
        if (!l.buttons[i].contains(e->pos())) continue;
        if (pressRefused(i)) return;   // also the double-click event, which Qt hands on to here
        button_ = i;
        activate();
        return;
    }
    if (answersHeld()) return;
    if (stage_ == Stage::Search && tiles_) {
        const int idx = tileAt(e->pos(), l);
        if (idx >= 0) {
            select(idx);
            choose(idx);
        }
        return;
    }
    if (stage_ == Stage::Search && l.list.contains(e->pos()) && l.rowHeight > 0) {
        const int idx = first_ + (e->pos().y() - l.list.top()) / l.rowHeight;
        if (idx >= 0 && idx < items_.size()) {
            select(idx);
            choose(idx);
        }
    }
}

void LocationOverlay::wheelEvent(QWheelEvent* e) {
    if (stage_ != Stage::Search) return;
    const Layout l = computeLayout();
    const int total = tiles_ ? (static_cast<int>(items_.size()) + std::max(1, l.cols) - 1) / std::max(1, l.cols) : static_cast<int>(items_.size());
    const int maxFirst = std::max(0, total - l.visibleRows);
    first_ = std::clamp(first_ - (e->angleDelta().y() > 0 ? 1 : -1), 0, maxFirst);
    update();
    e->accept();
}

}  // namespace mithnah::onboarding
