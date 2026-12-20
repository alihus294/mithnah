#include "shell/app_runtime.h"

#include <QCoreApplication>
#include <QDir>
#include <QStandardPaths>
#include <QTimer>

#include "fonts/font_set.h"
#include "shell/placeholder_wall.h"
#include "shell/platform.h"
#include "text/text_style.h"

namespace mithnah::shell {

QString resolveDataDir(const QString& cliValue) {
    if (!cliValue.isEmpty()) return QDir::cleanPath(cliValue);
    const QString env = qEnvironmentVariable("MITHNAH_DATA_DIR");
    if (!env.isEmpty()) return QDir::cleanPath(env);
    // organization name stays empty (main.cpp): AppDataLocation is then <AppData>/Mithnah
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
}

AppRuntime::AppRuntime(RuntimeOptions options, QObject* parent) : QObject(parent), options_(std::move(options)), osClock_(options_.osClock ? options_.osClock : &common::systemClock()),
      clock_(*osClock_, [this] { return host_ ? host_->timeSource() : nullptr; }) {}

AppRuntime::~AppRuntime() {
    if (options_.onShutdown) options_.onShutdown();
    if (options_.keepDisplayOn) platform::keepDisplayOn(false);
    if (options_.installQtMessageHandler) log::removeQtMessageHandler();
    // the window first: its widgets read the services
    window_.reset();
    host_.reset();   // clock_ asks it for the time source: from here it is the PC's clock
}

storage::FileOps& AppRuntime::fileOps() { return options_.fileOps ? *options_.fileOps : storage::platformFileOps(); }

void AppRuntime::start() {
    storage::FileOps& ops = fileOps();
    security::RandomSource& random = options_.random ? *options_.random : security::systemRandom();
    files_ = std::make_unique<storage::DurableFiles>(ops);

    log::LoggerOptions lo;
    lo.directory = options_.dataDir + QStringLiteral("/logs");
    lo.minLevel = options_.logLevel;
    logger_ = std::make_unique<log::Logger>(*osClock_, lo);
    if (options_.installQtMessageHandler) log::installQtMessageHandler(logger_.get());

    // before the settings: their load may have to leave a warning in it (ruling 94). Nothing is read yet.
    session_ = std::make_unique<session::SessionStore>(*files_, options_.dataDir + QStringLiteral("/session.json"), *osClock_);
    config::ConfigStoreOptions co;
    if (options_.beforeForeignSave) co.beforeForeignSave = [this] { options_.beforeForeignSave(*this); };
    config_ = std::make_unique<config::ConfigStore>(*files_, options_.dataDir, *osClock_, std::move(co));
    const config::LoadReport report = config_->load();
    secrets_ = std::make_unique<security::SecretsStore>(*files_, options_.dataDir + QStringLiteral("/secrets.json"), *osClock_, random, options_.secrets);
    const common::Status secretsStatus = secrets_->load();
    if (options_.onConfigLoaded) options_.onConfigLoaded(*this);

    state_ = std::make_unique<appstate::AppState>(paginator_, clock_);

    applyConfig();
    connect(config_.get(), &config::ConfigStore::changed, this, [this](const config::ConfigChange& change) {
        const bool textSizeChanged = change.touches(QStringLiteral("textSize"));
        applyConfig();
        if (textSizeChanged) state_->repaginateSlideshow();
    });

    // The first frame is UI text: its font before the window is shown; a failure is logged and the Qt default family paints instead.
    const common::Status ui = fonts::loadUiFont();
    if (!ui.ok()) {
        startupProblems_.push_back(ui.error().code);
        logger_->warning(QStringLiteral("fonts"), QStringLiteral("ui font: %1").arg(QString::fromStdString(ui.error().code)));
    }

    window_ = std::make_unique<MainWindow>(&theme_, secrets_.get());
    window_->setQuitSupportContactSource([this] { return config_->config().supportContact; });
    host_ = std::make_unique<FeatureHost>(clock_, *osClock_, *files_, *logger_, *config_, *secrets_, *session_, *state_, paginator_, theme_, *window_, options_.dataDir);
    state_->setTimeUnsetCheck([this] { return host_ && host_->timeTrust() == time::TimeTrust::Unset; });

    for (const FeatureEntry& f : options_.features) f.fn(*host_);
    if (options_.onFeaturesReady) options_.onFeaturesReady(*host_);

    QWidget* wall = host_->wallFactory() ? host_->wallFactory()(window_.get()) : nullptr;
    if (!wall) wall = new PlaceholderWall(&theme_, &clock_, window_.get());
    window_->setWall(wall);

    // after the first frame: the reading font (a slideshow that needs it earlier loads it through ensureLoaded)
    connect(window_.get(), &MainWindow::firstPaint, this, [this] {
        const common::Status reading = fonts::loadReadingFont();
        if (!reading.ok()) {
            logger_->warning(QStringLiteral("fonts"), QStringLiteral("reading font: %1").arg(QString::fromStdString(reading.error().code)));
            window_->errors()->show(reading.error(), config_->config().supportContact);
        }
    });
    connect(window_.get(), &MainWindow::quitRequested, this, [this](int) { session_->flush(); });

    reportLoadProblems(report, secretsStatus);
    if (options_.keepDisplayOn) platform::keepDisplayOn(true);
}

void AppRuntime::applyConfig() {
    const config::Config& c = config_->config();
    theme_.setOverride(c.occasionOverride);
    theme_.setTextSize(c.textSize);
}

void AppRuntime::reportLoadProblems(const config::LoadReport& report, const common::Status& secretsStatus) {
    using S = config::LoadState;
    const bool configProblem = report.state == S::ResetToDefaults || report.state == S::Unavailable || report.state == S::Degraded ||
                               report.state == S::ReadOnlyNewerSchema;
    if (configProblem && !report.errorCode.isEmpty()) {
        logger_->warning(QStringLiteral("config"), QStringLiteral("load state=%1 code=%2").arg(static_cast<int>(report.state)).arg(report.errorCode));
        window_->errors()->show(report.errorCode.toStdString(), config_->config().supportContact);
    } else if (!secretsStatus.ok()) {
        logger_->warning(QStringLiteral("secrets"), QStringLiteral("load: %1").arg(QString::fromStdString(secretsStatus.error().code)));
        window_->errors()->show(secretsStatus.error(), config_->config().supportContact);
    }
}

}  // namespace mithnah::shell
