#include "onboarding/location_overlay.h"

#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QWheelEvent>

#include <algorithm>

#include "config/region_profile.h"
#include "errors/catalogue.h"
#include "geo/coordinate_text.h"
#include "prayer/prayer_service.h"
#include "text/arabic_digits.h"
#include "time/zone.h"
#include "onboarding/strings_ar.h"
#include "settings/kit.h"
#include "shell/place_text.h"
#include "text/arabic_digits.h"

namespace mithnah::onboarding {

namespace kit = mithnah::settings::kit;

namespace {
constexpr int kMaxResults = 40;
constexpr int kCoordsRowId = -1;
constexpr int kSecondRowId = -2;  // skip (first run) or close (settings)

QString coordText(double v) { return text::ltrIsolate(text::toArabicIndic(QString::number(v, 'f', 4))); }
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
        e->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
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
    connect(query_, &QLineEdit::returnPressed, this, [this] { activate(); });
    connect(query_, &QueryEdit::moveRequested, this, [this](int d) { moveSelection(d); });
    connect(query_, &QueryEdit::sideRequested, this, [this](int dir) { queueSide(dir); });
    connect(lat_, &QLineEdit::returnPressed, this, [this] { lng_->setFocus(); });
    connect(lng_, &QLineEdit::returnPressed, this, [this] { name_->setFocus(); });
    connect(name_, &QLineEdit::returnPressed, this, [this] { submitCoords(); });
    for (QLineEdit* e : {lat_, lng_, name_}) connect(e, &QLineEdit::textChanged, this, [this] {
        if (!error_.isEmpty()) {
            error_.clear();
            update();
        }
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
    rebuildItems();
    rebuildKeys();
}

// ---- items and stages ------------------------------------------------------------------------------------------------------------

bool LocationOverlay::hasPlaces() const { return !config::buildRegion().places.isEmpty(); }

void LocationOverlay::showOtherCities() {
    if (stage_ != Stage::Search) return;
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
            return i == 0 ? str(tiles_ ? Str::OtherCities : Str::CoordsButton) : (mode_ == Mode::Onboarding ? str(Str::Skip).arg(config::buildRegion().placeNameAr) : str(Str::Close));
        case Stage::Region: return i == 0 ? str(Str::RegionYes) : str(Str::RegionNo);
        case Stage::Confirm: return i == 0 ? str(Str::ConfirmYes) : str(Str::ConfirmNo);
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

namespace {
QString kmText(double km) {
    const QString n = km < 10 ? QString::number(km, 'f', 1) : QString::number(qRound(km));
    return text::toArabicIndic(n).replace(QLatin1Char('.'), QChar(0x066B));
}
QString clockWords(int hour, int minute, bool twelve) {
    const int h = twelve ? (hour % 12 == 0 ? 12 : hour % 12) : hour;
    QString t = text::arabicIndicPadded(h, 2) + QStringLiteral(":") + text::arabicIndicPadded(minute, 2);
    if (twelve) t += QLatin1Char(' ') + str(hour < 12 ? Str::Am : Str::Pm);
    return t;
}
}  // namespace

// What the operator reads before a point is kept: the nearest named place (ruling 193, for a point typed or pasted) and the day's five prayer
// times for it, computed here with the same service the wall uses, so a wrong point shows as wrong times before it is saved.
void LocationOverlay::prepareConfirm() {
    near_.reset();
    times_.clear();
    if (!pending_) return;
    if (pendingManual_) near_ = geo::nearestPlace(pending_->lat, pending_->lng, hub_ ? hub_->cityIndex() : nullptr, config::buildRegion().places);
    const config::Config& c = host_.config.config();
    const prayer::RegionTable* regions = hub_ ? hub_->regions() : nullptr;
    std::string method = c.method.toStdString();
    if (mode_ == Mode::Onboarding && !pendingFromProfile_ && regions) method = regions->defaultMethodFor(pending_->lat, pending_->lng);
    if (method == "Auto" && !regions) return;
    auto zone = time::loadZone(shell::place::defaultTzDir(), pending_->zone.isEmpty() ? c.zone : pending_->zone);
    if (!zone.ok()) return;
    prayer::DayRequest r;
    r.latitude = pending_->lat;
    r.longitude = pending_->lng;
    r.date = zone.value().wallAt(host_.clock.read().utc).date;
    r.method = method;
    r.madhab = c.madhab == QLatin1String("Hanafi") ? prayer::adhan::Madhab::Hanafi : prayer::adhan::Madhab::Shafi;
    r.adjustments.fajr = c.adjustmentsMinutes[0];
    r.adjustments.sunrise = c.adjustmentsMinutes[1];
    r.adjustments.dhuhr = c.adjustmentsMinutes[2];
    r.adjustments.asr = c.adjustmentsMinutes[3];
    r.adjustments.maghrib = c.adjustmentsMinutes[4];
    r.adjustments.isha = c.adjustmentsMinutes[5];
    r.maghribDelayMinutes = c.maghribDelayMinutes;
    static const prayer::RegionTable noRegions;
    const auto day = prayer::calculateDay(r, regions ? *regions : noRegions);
    if (!day.ok()) return;   // no times at this latitude: the card simply has no times row
    const bool twelve = c.clockFormat != QLatin1String("24");
    const common::UtcMs at[5] = {day.value().fajr, day.value().dhuhr, day.value().asr, day.value().maghrib, day.value().isha};
    const Str names[5] = {Str::Fajr, Str::Dhuhr, Str::Asr, Str::Maghrib, Str::Isha};
    for (int i = 0; i < 5; ++i) {
        const common::CivilDateTime w = zone.value().wallAt(at[i]);
        times_.push_back({str(names[i]), clockWords(w.hour, w.minute, twelve)});
    }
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
    else if (a == QLatin1String("activate")) activate();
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

// ---- stage actions ---------------------------------------------------------------------------------------------------------------

void LocationOverlay::regionYes() {
    if (stage_ != Stage::Region) return;
    const common::Status s = confirmDefaultLocation(host_.config, host_.clock);
    if (!s.ok()) {
        error_ = str(Str::SaveFailed);
        host_.errors().show(s.error());
        update();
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

void LocationOverlay::submitCoords() {
    if (stage_ != Stage::Coords) return;
    // a pin copied from a map app may be pasted into the first box (ruling 192): the numbers it holds fill both boxes
    if (!parseLatitude(lat_->text())) {
        const auto pasted = geo::parseCoordinateText(lat_->text());
        if (pasted.ok()) {
            lat_->setText(text::toArabicIndic(QString::number(pasted.value().lat, 'f', 6)).replace(QLatin1Char('.'), QChar(0x066B)));
            lng_->setText(text::toArabicIndic(QString::number(pasted.value().lng, 'f', 6)).replace(QLatin1Char('.'), QChar(0x066B)));
        } else if (pasted.error().code != "geo.no_coordinates" && pasted.error().code != "geo.empty") {
            error_ = errors::describe(pasted.error()).title;   // a short link, a short plus code, out of range, too long: said as it is
            lat_->setFocus();
            update();
            return;
        }
    }
    const auto lat = parseLatitude(lat_->text());
    if (!lat) { error_ = str(Str::ErrLat); lat_->setFocus(); update(); return; }
    const auto lng = parseLongitude(lng_->text());
    if (!lng) { error_ = str(Str::ErrLng); lng_->setFocus(); update(); return; }
    const QString name = name_->text().trimmed();
    if (name.size() > config::kMaxLocationName) { error_ = str(Str::ErrName); name_->setFocus(); update(); return; }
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
        error_ = str(Str::SaveFailed);
        host_.errors().show(s.error());
        update();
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
        error_ = str(Str::SaveFailed);
        host_.errors().show(s.error());
        update();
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
    const QString title = stage_ == Stage::Confirm ? str(Str::ConfirmTitle)
                          : stage_ == Stage::Region ? str(Str::RegionTitle).arg(config::buildRegion().placeNameAr)
                          : stage_ == Stage::Coords ? str(Str::CoordsTitle)
                          : stage_ == Stage::SkipConfirm ? str(Str::SkipTitle)
                          : (mode_ == Mode::Onboarding ? str(Str::Title) : str(Str::SettingsTitle));
    const int th = kit::blockHeight(title, kit::style(look, theme::type::kTitle, look.pal.textPrimary, Qt::AlignHCenter), W);
    l.title = QRect(x0, y, W, th);
    y += th;
    const QString sub = stage_ == Stage::Search ? (tiles_ ? str(Str::PlacesSubtitle) : mode_ == Mode::Onboarding ? str(Str::Subtitle) : str(Str::SettingsSubtitle)) : QString();
    const int sh = kit::blockHeight(sub, kit::style(look, theme::type::kSmall, look.pal.textMuted, Qt::AlignHCenter), W);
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
    l.message = QRect(x0, contentBottom - kit::linePitch(look, theme::type::kSmall) * 2, W, kit::linePitch(look, theme::type::kSmall) * 2);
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
                l.tileH = kit::linePitch(look, 38) + look.px(24);
                l.rowHeight = l.tileH + l.tileGap;
                l.visibleRows = std::max(0, (l.list.height() + l.tileGap) / l.rowHeight);
            } else {
                l.rowHeight = kit::linePitch(look, 40) + look.px(22);
                l.visibleRows = std::max(0, l.list.height() / l.rowHeight);
            }
            break;
        }
        case Stage::Coords: {
            const int labelH = kit::linePitch(look, theme::type::kSmall);
            const int hintH = kit::blockHeight(str(Str::CoordsHint), kit::style(look, theme::type::kSmall, look.pal.textMuted, Qt::AlignHCenter), W);
            l.card = QRect(x0, y, W, hintH);
            y += hintH + gap;
            // latitude (right) and longitude (left) share a row so the three fields and the message fit a 720 px screen
            const int half = (W - gap) / 2;
            l.coordLabel[0] = QRect(x0 + W - half, y, half, labelH);
            l.coordLabel[1] = QRect(x0, y, half, labelH);
            l.coordField[0] = QRect(x0 + W - half, y + labelH, half, fieldH);
            l.coordField[1] = QRect(x0, y + labelH, half, fieldH);
            y += labelH + fieldH + gap / 2;
            l.coordLabel[2] = QRect(x0, y, W, labelH);
            l.coordField[2] = QRect(x0, y + labelH, W, fieldH);
            break;
        }
        case Stage::Region:
        case Stage::Confirm:
        case Stage::SkipConfirm: l.card = QRect(x0, y, W, std::max(0, contentBottom - y)); break;
    }
    return l;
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
    const kit::Look look(&host_.theme, window()->size());
    const Layout l = computeLayout();
    QPainter p(this);
    p.fillRect(rect(), look.pal.bgBase);
    p.setRenderHint(QPainter::Antialiasing);

    const QString title = stage_ == Stage::Confirm ? str(Str::ConfirmTitle)
                          : stage_ == Stage::Region ? str(Str::RegionTitle).arg(config::buildRegion().placeNameAr)
                          : stage_ == Stage::Coords ? str(Str::CoordsTitle)
                          : stage_ == Stage::SkipConfirm ? str(Str::SkipTitle)
                          : (mode_ == Mode::Onboarding ? str(Str::Title) : str(Str::SettingsTitle));
    kit::drawBlock(&p, l.title, title, kit::style(look, theme::type::kTitle, look.pal.textPrimary, Qt::AlignHCenter));
    if (stage_ == Stage::Search)
        kit::drawBlock(&p, l.subtitle, tiles_ ? str(Str::PlacesSubtitle) : mode_ == Mode::Onboarding ? str(Str::Subtitle) : str(Str::SettingsSubtitle),
                       kit::style(look, theme::type::kSmall, look.pal.textMuted, Qt::AlignHCenter));

    const int pad = look.px(14);
    switch (stage_) {
        case Stage::Search: {
            if (!cities_ && !tiles_) {
                kit::drawBlock(&p, l.list, str(Str::LoadFailed), kit::style(look, theme::type::kBody, look.pal.dangerText, Qt::AlignHCenter));
                break;
            }
            p.setBrush(look.pal.bgInset);
            p.setPen(QPen(query_->hasFocus() ? look.pal.accentBright : look.pal.hairlineBright, 3));
            p.drawRoundedRect(l.field, look.m.px(theme::radius::kSm), look.m.px(theme::radius::kSm));
            if (query_->text().isEmpty())
                kit::drawLine(&p, l.field.adjusted(pad, 0, -pad, 0), query_->placeholderText(), kit::style(look, 34, look.pal.textFaint, Qt::AlignRight));
            if (tiles_) {
                drawTiles(p, look, l);
                kit::drawBlock(&p, l.message, str(Str::OfflineNote), kit::style(look, theme::type::kSmall, look.pal.textFaint, Qt::AlignHCenter));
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
                p.setPen(QPen(sel ? look.pal.accentBright : look.pal.hairline, sel ? 3 : 1));
                p.setBrush(sel ? look.pal.primaryDeep : look.pal.bgSurface);
                p.drawRoundedRect(r, look.m.px(theme::radius::kMd), look.m.px(theme::radius::kMd));
                kit::drawLine(&p, r.adjusted(pad, 0, -pad, 0), items_[i].label, kit::style(look, 40, look.pal.textPrimary, Qt::AlignRight));
                kit::drawLine(&p, r.adjusted(pad, 0, -pad, 0), items_[i].detail, kit::style(look, 30, look.pal.textMuted, Qt::AlignLeft));
            }
            p.restore();
            kit::drawLine(&p, QRect(l.list.left(), l.list.top() - 0, l.list.width(), 0), QString(), kit::style(look, 30, look.pal.textMuted));
            Q_UNUSED(presets);
            kit::drawBlock(&p, l.message, str(Str::OfflineNote), kit::style(look, theme::type::kSmall, look.pal.textFaint, Qt::AlignHCenter));
            break;
        }
        case Stage::Confirm: {
            if (!pending_) break;
            kit::drawCard(&p, look, l.card);
            // compact on purpose: the place, its facts, the «قرب» line and the five times all fit a 720 px screen
            const QRect inner = l.card.adjusted(pad * 2, pad, -pad * 2, -pad);
            int y = inner.top();
            auto line = [&](const QString& label, const QString& value, double px) {
                const int h = kit::linePitch(look, px) + look.px(4);
                kit::drawLine(&p, QRect(inner.left(), y, inner.width(), h), label, kit::style(look, px, look.pal.textMuted, Qt::AlignRight));
                kit::drawLine(&p, QRect(inner.left(), y, inner.width(), h), value, kit::style(look, px, look.pal.textPrimary, Qt::AlignLeft));
                y += h;
            };
            kit::drawLine(&p, QRect(inner.left(), y, inner.width(), kit::linePitch(look, theme::type::kTitle)), pending_->displayName(),
                          kit::style(look, theme::type::kTitle, look.pal.accentBright, Qt::AlignHCenter));
            y += kit::linePitch(look, theme::type::kTitle) + look.px(6);
            // ruling 152: no code, no zone id, no Latin comma; a country the table does not know has no line
            const QString country = shell::place::countryNameAr(pending_->country);
            if (!country.isEmpty()) line(str(Str::ConfirmCountry), country, 34);
            line(str(Str::ConfirmCoords), shell::place::coordinatesText(pending_->lat, pending_->lng), 34);
            const QString zone = shell::place::zoneValue(pending_->zone, shell::place::defaultTzDir(), host_.clock.read().utc);
            if (!zone.isEmpty()) line(str(Str::ConfirmZone), zone, 34);
            drawConfirmExtras(p, look, inner, y);
            break;
        }
        case Stage::Region: {
            // what "yes" confirms, from the config the screen will keep: the place, its point and its time
            kit::drawCard(&p, look, l.card);
            const QRect inner = l.card.adjusted(pad * 2, pad * 2, -pad * 2, -pad * 2);
            const config::Config& c = host_.config.config();
            int y = inner.top();
            const int hh = kit::linePitch(look, theme::type::kHeading);
            kit::drawLine(&p, QRect(inner.left(), y, inner.width(), hh), config::buildRegion().placeNameAr,
                          kit::style(look, theme::type::kHeading, look.pal.accentBright, Qt::AlignHCenter));
            y += hh + look.px(12);
            auto line = [&](const QString& label, const QString& value) {
                const int h = kit::linePitch(look, theme::type::kBody) + look.px(8);
                kit::drawLine(&p, QRect(inner.left(), y, inner.width(), h), label, kit::style(look, theme::type::kBody, look.pal.textMuted, Qt::AlignRight));
                kit::drawLine(&p, QRect(inner.left(), y, inner.width(), h), value, kit::style(look, theme::type::kBody, look.pal.textPrimary, Qt::AlignLeft));
                y += h;
            };
            line(str(Str::ConfirmCoords), shell::place::coordinatesText(c.location.lat, c.location.lng));
            const QString zone = shell::place::zoneValue(c.zone, shell::place::defaultTzDir(), host_.clock.read().utc);
            if (!zone.isEmpty()) line(str(Str::ConfirmZone), zone);
            y += look.px(12);
            kit::drawBlock(&p, QRect(inner.left(), y, inner.width(), std::max(0, inner.bottom() - y)), str(Str::RegionText),
                           kit::style(look, theme::type::kBody, look.pal.textSecondary, Qt::AlignHCenter));
            break;
        }
        case Stage::SkipConfirm:
            kit::drawCard(&p, look, l.card);
            kit::drawBlock(&p, l.card.adjusted(pad * 2, pad * 2, -pad * 2, -pad * 2), str(Str::SkipText).arg(config::buildRegion().placeNameAr), kit::style(look, theme::type::kBody, look.pal.textSecondary, Qt::AlignHCenter));
            break;
        case Stage::Coords: {
            kit::drawBlock(&p, l.card, str(Str::CoordsHint), kit::style(look, theme::type::kSmall, look.pal.textMuted, Qt::AlignHCenter));
            const QLineEdit* edits[3] = {lat_, lng_, name_};
            const Str labels[3] = {Str::Lat, Str::Lng, Str::Name};
            for (int i = 0; i < 3; ++i) {
                kit::drawLine(&p, l.coordLabel[i], str(labels[i]), kit::style(look, theme::type::kSmall, look.pal.textSecondary, Qt::AlignRight));
                p.setBrush(look.pal.bgInset);
                p.setPen(QPen(edits[i]->hasFocus() ? look.pal.accentBright : look.pal.hairlineBright, 3));
                p.drawRoundedRect(l.coordField[i], look.m.px(theme::radius::kSm), look.m.px(theme::radius::kSm));
            }
            break;
        }
    }
    if (!error_.isEmpty())
        kit::drawBlock(&p, l.message, error_, kit::style(look, theme::type::kSmall, look.pal.dangerText, Qt::AlignHCenter));
    for (int i = 0; i < 2; ++i) {
        const bool focus = button_ == i;
        kit::drawButton(&p, look, l.buttons[i], buttonLabel(i), i == 0 && stage_ != Stage::Search ? kit::ButtonKind::Primary : kit::ButtonKind::Normal, focus, true,
                        stage_ == Stage::Search ? 34 : theme::type::kBody);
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
            p.setPen(QPen(sel ? look.pal.accentBright : look.pal.hairline, sel ? 3 : 1));
            p.setBrush(sel ? look.pal.primaryDeep : look.pal.bgSurface);
            p.drawRoundedRect(r, look.m.px(theme::radius::kMd), look.m.px(theme::radius::kMd));
            kit::drawLine(&p, r.adjusted(pad, 0, -pad, 0), items_[i].label, kit::style(look, 38, look.pal.textPrimary, Qt::AlignHCenter));
        }
    }
    p.restore();
}

// Under the place card: «قرب: …» for a point typed or pasted, then the day's five times (both are what the person checks before saying yes).
void LocationOverlay::drawConfirmExtras(QPainter& p, const kit::Look& look, const QRect& inner, int& y) {
    if (near_) {
        QString name = near_->nameAr;
        bool latin = false;
        for (const QChar ch : name) latin = latin || (ch.unicode() < 0x250 && ch.isLetter());
        if (latin) name = QChar(0x2066) + name + QChar(0x2069);   // a city with no Arabic name keeps its letters in order
        const int h = kit::linePitch(look, 34) + look.px(4);
        kit::drawLine(&p, QRect(inner.left(), y, inner.width(), h), str(Str::NearLine).arg(name, kmText(near_->distanceKm)),
                      kit::style(look, 34, look.pal.accentBright, Qt::AlignHCenter));
        y += h;
    }
    if (times_.isEmpty()) return;
    y += look.px(4);
    const int th = look.px(44);   // tight rows: the pitch of a line allows for tall marks that none of these words has
    kit::drawLine(&p, QRect(inner.left(), y, inner.width(), th), str(Str::TimesToday), kit::style(look, theme::type::kSmall, look.pal.textMuted, Qt::AlignHCenter));
    y += th + look.px(10);
    const int cellW = inner.width() / times_.size();
    const int nh = look.px(44);
    const int vh = look.px(52);
    for (int i = 0; i < times_.size(); ++i) {
        const int x = inner.right() + 1 - (i + 1) * cellW;   // the first prayer at the right
        kit::drawLine(&p, QRect(x, y, cellW, nh), times_[i].name, kit::style(look, theme::type::kSmall, look.pal.textSecondary, Qt::AlignHCenter));
        kit::drawLine(&p, QRect(x, y + nh, cellW, vh), times_[i].time, kit::style(look, 34, look.pal.textPrimary, Qt::AlignHCenter));
    }
    y += nh + vh;
}

void LocationOverlay::mousePressEvent(QMouseEvent* e) {
    const Layout l = computeLayout();
    for (int i = 0; i < 2; ++i) {
        if (!l.buttons[i].contains(e->pos())) continue;
        button_ = i;
        activate();
        return;
    }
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
