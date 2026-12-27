#include "fake_wall.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>

#include "hijri/hijri_calendar.h"
#include "storage/file_ops.h"
#include "tests/unit/content/pack_test_util.h"

namespace mithnah::testhost {

namespace {

QByteArray readAll(const QString& path) {
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

/// A handful of decks with stable ids for the e2e tests; more duas than one library page (60), one hidden deck.
QByteArray builtInPack() {
    QVector<packtest::TestDeck> decks;
    const auto add = [&decks](const QString& id, const QString& category, const QString& title, const QString& subtitle, int lines, bool reviewed) {
        QStringList texts;
        for (int i = 1; i <= lines; ++i) texts << QStringLiteral("اللّهُمَّ صَلِّ عَلَى مُحَمَّدٍ وَآلِ مُحَمَّدٍ (%1)").arg(i);
        packtest::TestDeck d;
        d.id = id;
        d.category = category;
        d.title = title;
        d.subtitle = subtitle;
        d.reviewed = reviewed;
        d.raw = packtest::deckJson(id, category, title, texts, subtitle);
        decks.append(d);
    };
    add(QStringLiteral("kumayl"), QStringLiteral("dua"), QStringLiteral("دُعَاءُ كُمَيْل"), QStringLiteral("مفاتيح الجنان"), 21, true);
    add(QStringLiteral("tawassul"), QStringLiteral("dua"), QStringLiteral("دعاء التوسل"), QStringLiteral("مفاتيح الجنان"), 15, false);
    add(QStringLiteral("short-one"), QStringLiteral("dua"), QStringLiteral("دعاء قصير"), QString(), 1, true);
    for (int i = 1; i <= 70; ++i) {
        add(QStringLiteral("test-dua-%1").arg(i, 3, 10, QLatin1Char('0')), QStringLiteral("dua"), QStringLiteral("دعاء تجريبي رقم %1").arg(i), QString(), 4, i % 2 == 0);
    }
    add(QStringLiteral("ashura"), QStringLiteral("ziyarah"), QStringLiteral("زيارة عاشوراء"), QStringLiteral("مفاتيح الجنان"), 30, true);
    add(QStringLiteral("warith"), QStringLiteral("ziyarah"), QStringLiteral("زيارة وارث"), QString(), 12, false);
    add(QStringLiteral("taqib-fajr"), QStringLiteral("taqib"), QStringLiteral("تعقيب صلاة الفجر"), QString(), 6, true);
    packtest::TestDeck hidden;
    hidden.id = QStringLiteral("hidden-dua");
    hidden.title = QStringLiteral("دعاء ناقص");
    hidden.hidden = true;
    hidden.hiddenReason = QStringLiteral("incomplete");
    hidden.raw = packtest::deckJson(hidden.id, QStringLiteral("dua"), hidden.title, {QStringLiteral("نص")}, QString(), true);
    decks.append(hidden);
    return packtest::build(decks);
}

}  // namespace

common::ClockReading ShiftedClock::read() const {
    common::ClockReading r = common::systemClock().read();
    r.utc = common::plusMs(r.utc, shiftMs_);
    r.osOffsetSeconds = zone_.offsetSecondsAt(r.utc);
    r.wall = zone_.wallAt(r.utc);
    return r;
}

std::unique_ptr<FakeWall> FakeWall::create(const WallOptions& options, QString& error) {
    const auto fail = [&error](const QString& what, const std::string& why = std::string()) {
        error = what + QStringLiteral(": ") + QString::fromStdString(why);
        return std::unique_ptr<FakeWall>();
    };
    common::Result<time::Zone> zone = time::loadZone(options.contentDir + QStringLiteral("/tz"), QStringLiteral("Asia/Baghdad"));
    if (!zone.ok()) return fail(QStringLiteral("zone"), zone.error().message);
    std::unique_ptr<FakeWall> w(new FakeWall(std::move(zone).value()));

    common::Result<content::PackReader> pack =
        options.packPath.isEmpty() ? content::PackReader::fromBytes(builtInPack()) : content::PackReader::openFile(options.packPath);
    if (!pack.ok()) return fail(QStringLiteral("pack"), pack.error().message);
    w->pack_ = std::move(pack).value();
    w->library_.setPack(&*w->pack_);
    const auto tasbih = content::parseTasbihJson(readAll(options.contentDir + QStringLiteral("/data/tasbih.json")));
    if (!tasbih.ok()) return fail(QStringLiteral("tasbih"), tasbih.error().message);
    w->library_.setTasbih(tasbih.value());
    content::CustomItem custom;
    custom.id = QStringLiteral("custom:1733900000000");
    custom.title = QStringLiteral("دعاء مخصص");
    custom.body = QStringLiteral("السطر الأول\nالسطر الثاني\nالسطر الثالث");
    custom.source = QStringLiteral("مضاف");
    w->library_.setCustomItems({{{custom}, {}, {}}});

    if (options.cities != nullptr) {
        w->cities_ = options.cities;
    } else {
        // Parsed once per process: the tests create many walls.
        static const common::Result<remote::JsonCityDirectory> cities = remote::JsonCityDirectory::fromJson(readAll(options.contentDir + QStringLiteral("/data/cities.json")));
        if (!cities.ok()) return fail(QStringLiteral("cities"), cities.error().message);
        w->cities_ = &cities.value();
    }

    if (!QDir().mkpath(options.dataDir)) return fail(QStringLiteral("data dir"));
    w->files_ = std::make_unique<storage::DurableFiles>(options.fileOps != nullptr ? *options.fileOps : storage::platformFileOps());
    w->config_ = std::make_unique<config::ConfigStore>(*w->files_, options.dataDir, w->clock_);
    w->config_->load();
    w->secrets_ = std::make_unique<security::SecretsStore>(*w->files_, options.dataDir + QStringLiteral("/secrets.json"), w->clock_, security::systemRandom());
    const common::Status secrets = w->secrets_->load();
    if (!secrets.ok()) return fail(QStringLiteral("secrets"), secrets.error().message);
    w->devices_ = std::make_unique<integration::DeviceStoreAdapter>(*w->secrets_);
    // "Built" on 2026-01-01, the schema's floor for time.sync, plus one day: a value between the two proves the server's own check.
    w->time_ = std::make_unique<time::TimeSource>(w->clock_, w->zone_, common::UtcMs{1767225600000 + 86400000}, w->timeStore_);
    w->state_ = std::make_unique<appstate::AppState>(w->paginator_, w->clock_);

    remote::RemoteOptions remoteOptions = options.remote;
    FakeWall* self = w.get();
    remoteOptions.monotonicMs = [self] { return self->clock_.monotonicMs(); };   // the clock core/time's timers run on, so both agree to the millisecond (ruling 554)
    remoteOptions.checkOutgoing = true;
    const remote::RemoteDeps deps{*w->state_, *w->devices_, *w->config_, w->library_, *w->cities_, *w->time_, *self, security::systemRandom()};
    w->server_ = std::make_unique<remote::RemoteServer>(deps, remoteOptions);
    const common::Status started = w->server_->start();
    if (!started.ok()) return fail(QStringLiteral("listen"), started.error().message);
    return w;
}

FakeWall::~FakeWall() { server_.reset(); }

void FakeWall::advance(qint64 ms) {
    clock_.advance(ms);
    server_->tick();
    server_->refreshDashboard();
}

void FakeWall::advanceOsClock(qint64 ms) {
    clock_.shiftOsOnly(ms);
    server_->tick();
    server_->refreshDashboard();
}

void FakeWall::stepFont(int step) {
    const int next = step == 0 ? 100 : qBound(70, fontPercent_ + 15 * step, 200);
    if (next == fontPercent_) return;
    fontPercent_ = next;
    state_->repaginateSlideshow(true);
}

std::optional<remote::HijriMonth> FakeWall::currentHijriMonth() const {
    const auto calendar = hijri::HijriCalendar::create(hijri::CalendarId::Jafari);
    if (!calendar.ok()) return std::nullopt;
    const auto today = calendar.value().toHijri(clock_.read().wall.date);
    if (!today.ok()) return std::nullopt;
    return remote::HijriMonth{today.value().y, today.value().m};
}

QJsonObject FakeWall::dashboard() const {
    const config::Config& c = config_->config();
    const common::UtcMs now = time_->read().utc;
    const common::CivilDate today = zone_.wallAt(now).date;

    const auto at = [this](const common::CivilDate& date, int hour, int minute) {
        common::CivilDateTime wall;
        wall.date = date;
        wall.hour = hour;
        wall.minute = minute;
        const auto mapped = zone_.fromWall(wall);
        QJsonObject o;
        o.insert(QStringLiteral("utcMs"), mapped.ok() ? static_cast<qint64>(mapped.value().utc.ms) : 0);
        o.insert(QStringLiteral("local"), QStringLiteral("%1:%2").arg(hour, 2, 10, QLatin1Char('0')).arg(minute, 2, 10, QLatin1Char('0')));
        return o;
    };
    struct Fixed {
        const char* name;
        int hour, minute;
    };
    constexpr Fixed kTimes[] = {{"fajr", 5, 10}, {"sunrise", 6, 30}, {"dhuhr", 12, 5}, {"asr", 15, 20}, {"maghrib", 17, 45}, {"isha", 19, 0}, {"midnight", 23, 20}};
    const common::CivilDate tomorrow = common::civilFromDays(common::daysFromCivil(today) + 1);
    QJsonObject times;
    QJsonObject next;
    for (const Fixed& f : kTimes) {
        const QJsonObject t = at(today, f.hour, f.minute);
        times.insert(QString::fromLatin1(f.name), t);
        if (next.isEmpty() && t.value(QStringLiteral("utcMs")).toDouble() >= static_cast<double>(now.ms)) {
            next = t;
            next.insert(QStringLiteral("name"), QString::fromLatin1(f.name));
        }
    }
    if (next.isEmpty()) {
        next = at(tomorrow, kTimes[0].hour, kTimes[0].minute);
        next.insert(QStringLiteral("name"), QStringLiteral("fajr"));
    }
    QJsonObject prayer{{QStringLiteral("status"), QStringLiteral("ok")},
                       {QStringLiteral("date"), QStringLiteral("%1-%2-%3").arg(today.y, 4, 10, QLatin1Char('0')).arg(today.m, 2, 10, QLatin1Char('0')).arg(today.d, 2, 10, QLatin1Char('0'))},
                       {QStringLiteral("times"), times},
                       {QStringLiteral("next"), next}};

    std::optional<hijri::MonthCorrection> correction;
    if (c.hijriCorrection) correction = hijri::MonthCorrection{c.hijriCorrection->year, c.hijriCorrection->month, c.hijriCorrection->deltaDays};
    const auto calendar = hijri::HijriCalendar::create(hijri::CalendarId::Jafari, {}, correction);
    const hijri::HijriDate h = calendar.ok() ? calendar.value().toHijri(today).valueOr(hijri::HijriDate()) : hijri::HijriDate();
    const QJsonObject hijriJson{{QStringLiteral("year"), h.y},
                                {QStringLiteral("month"), h.m},
                                {QStringLiteral("day"), h.d},
                                {QStringLiteral("monthNameAr"), hijri::monthNameAr(h.m)},
                                {QStringLiteral("calendarNameAr"), QStringLiteral("التقويم الجعفري")},
                                {QStringLiteral("correction"), c.hijriCorrection ? c.hijriCorrection->deltaDays : 0},
                                {QStringLiteral("nightOf"), false}};

    const auto city = cities_->nearest(c.location.lat, c.location.lng);
    const bool isCity = city && qFuzzyCompare(city->lat, c.location.lat) && qFuzzyCompare(city->lng, c.location.lng);
    QJsonObject d;
    d.insert(QStringLiteral("mosque"), QJsonObject{{QStringLiteral("nameAr"), remote::wireText(c.mosqueName, 80)}, {QStringLiteral("imamNameAr"), remote::wireText(c.imamName, config::kMaxImamName)},
                                                       {QStringLiteral("imamListAr"), QJsonArray::fromStringList(c.imamList)}});
    d.insert(QStringLiteral("clockFormat"), c.clockFormat);
    d.insert(QStringLiteral("tz"), c.zone);
    d.insert(QStringLiteral("serverTimeUtcMs"), static_cast<qint64>(now.ms));
    d.insert(QStringLiteral("clockWarning"), clockWarning_);
    d.insert(QStringLiteral("countdown"), clockWarning_ == QLatin1String("none"));   // 1.0.4 (ruling 854 D7): a fake wall without a phone's time counts down only unwarned
    d.insert(QStringLiteral("prayer"), prayer);
    d.insert(QStringLiteral("hijri"), hijriJson);
    d.insert(QStringLiteral("eventsToday"), QJsonArray{QJsonObject{{QStringLiteral("id"), QStringLiteral("test-event")}, {QStringLiteral("kind"), QStringLiteral("wiladah")}, {QStringLiteral("titleAr"), QStringLiteral("مناسبة اليوم")}}});
    d.insert(QStringLiteral("upcoming"), QJsonArray());
    d.insert(QStringLiteral("location"), QJsonObject{{QStringLiteral("nameAr"), remote::wireText(c.location.name, 60)},
                                                     {QStringLiteral("lat"), c.location.lat},
                                                     {QStringLiteral("lng"), c.location.lng},
                                                     {QStringLiteral("cityId"), isCity ? QJsonValue(city->id) : QJsonValue(QJsonValue::Null)}});
    d.insert(QStringLiteral("method"), QJsonObject{{QStringLiteral("id"), c.method}, {QStringLiteral("nameAr"), QStringLiteral("الجعفري")}});
    d.insert(QStringLiteral("announcement"), QJsonObject{{QStringLiteral("text"), c.announcementText}, {QStringLiteral("enabled"), c.features.announcementBanner}});
    d.insert(QStringLiteral("supportContact"), remote::wireText(c.supportContact.trimmed(), 200));
    return d;
}

}  // namespace mithnah::testhost
