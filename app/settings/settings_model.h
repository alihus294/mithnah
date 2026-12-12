// The settings as DATA: which row exists, what it shows, what writing it does. No widgets and no painting, so the table-driven test can
// walk every setting and prove it writes the expected config leaf, and so the screen (settings_overlay.h) stays a thin painter.
//
// Rules the model enforces for every caller:
//  - nothing changes before unlock(): the screen unlocks after the PIN gate (core/security) opened it; a model that was never unlocked
//    returns "settings.locked" from every mutation, including import (config replaceAll) and PIN flows are separate objects (pin_flow.h);
//  - every config change is ONE ConfigStore::update(), origin Wall; a refused change (strict validation, read-only store, failed save)
//    returns the store's error and leaves the config as it was, so the row shows the true value on the next read;
//  - the rows read the live config/secrets on every call: nothing is cached, a phone edit or an undo shows up at once.
#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVector>

#include <functional>
#include <vector>

#include "common/clock.h"
#include "common/result.h"
#include "config/config_store.h"
#include "security/secrets_store.h"
#include "settings/hub.h"
#include "settings/strings_ar.h"

namespace mithnah::settings {

enum class Tab { Basics = 0, Prayer, Location, Advanced };
inline constexpr int kTabCount = 4;

enum class RowKind { Header, Info, Choice, Toggle, Stepper, Text, Action };

struct Row {
    QString id;
    RowKind kind = RowKind::Info;
    QString label;
    QString value;       ///< the current value as text (Choice, Text, Info, Stepper)
    QString hint;        ///< a second small line (Info rows and warnings)
    bool on = false;     ///< Toggle
    int step = 0, min = 0, max = 0;  ///< Stepper
    bool enabled = true;
    bool danger = false;
    bool focusable() const { return kind != RowKind::Header && kind != RowKind::Info && enabled; }
};

struct Choice {
    QString id;
    QString label;
};

struct TextSpec {
    QString title;
    QString hint;
    QString initial;
    int maxChars = 0;
};

/// The services the model works on (all outlive it).
struct ModelEnv {
    config::ConfigStore* config = nullptr;
    security::SecretsStore* secrets = nullptr;
    const common::Clock* clock = nullptr;
    SettingsHub* hub = nullptr;
    QString dataDir;
};

/// One data-driven setting (a toggle, a choice, a stepper or a text). Special screens (PIN, devices, files) are model methods below.
struct SettingDef {
    QString id;
    Tab tab = Tab::Basics;
    RowKind kind = RowKind::Toggle;
    Str label = Str::Title;
    /// The config leaves one change of this setting writes (the test asserts the ConfigStore diff equals this set).
    QStringList leafKeys;
    std::function<bool(const config::Config&)> visible;  ///< empty: always

    std::function<bool(const config::Config&)> getBool;
    std::function<void(config::Config&, bool)> setBool;

    std::function<QVector<Choice>(const ModelEnv&, const config::Config&)> choices;
    std::function<QString(const ModelEnv&, const config::Config&)> current;
    std::function<void(const ModelEnv&, config::Config&, const QString&)> setChoice;

    int min = 0, max = 0;
    std::function<int(const config::Config&)> getInt;
    std::function<void(config::Config&, int)> setInt;

    std::function<QString(const config::Config&)> getText;
    std::function<void(config::Config&, const QString&)> setText;
    int maxChars = 0;
    Str hint = Str::TextNone;
};

namespace codes {
inline constexpr char kLocked[] = "settings.locked";
inline constexpr char kUnknownRow[] = "settings.unknown_row";
inline constexpr char kFile[] = "settings.file";
inline constexpr char kImportInvalid[] = "settings.import_invalid";
inline constexpr char kImportNewer[] = "settings.import_newer";
inline constexpr char kImportOld[] = "settings.import_old";
inline constexpr char kImportTooBig[] = "settings.import_too_big";
inline constexpr char kLogoNotPng[] = "settings.logo_not_png";
inline constexpr char kLogoTooBig[] = "settings.logo_too_big";
}  // namespace codes

/// The Arabic name of a method id (the 16 of content/data/methods.json); the id itself for an unknown one.
QString methodNameAr(const QString& methodId);
/// The ids in display order ("Auto" first).
QStringList methodIds();

class SettingsModel : public QObject {
    Q_OBJECT
public:
    explicit SettingsModel(ModelEnv env, QObject* parent = nullptr);

    /// Called by the screen once the PIN gate granted (or no PIN is set). Never remembered beyond this object.
    void unlock() { unlocked_ = true; }
    bool unlocked() const { return unlocked_; }

    static const std::vector<SettingDef>& definitions();

    QVector<Row> rows(Tab tab) const;
    const Row* findRow(const QString& rowId) const;  ///< searches every tab; valid until the next call

    // data-driven settings
    QVector<Choice> choices(const QString& rowId) const;
    QString currentChoice(const QString& rowId) const;
    common::Status setChoice(const QString& rowId, const QString& choiceId);
    common::Status toggle(const QString& rowId);
    common::Status setBool(const QString& rowId, bool on);
    common::Status setStep(const QString& rowId, int value);
    common::Status setText(const QString& rowId, const QString& text);
    TextSpec textSpec(const QString& rowId) const;

    // the imam roster
    QStringList imams() const;
    common::Status addImam(const QString& name);
    common::Status removeImam(const QString& name);

    // undo (settings undo list; the store never undoes security or onboarding fields)
    common::Status undo();

    // logo
    QString logoPath() const;
    bool hasLogo() const;
    common::Status setLogo(const QString& pngFile);
    common::Status removeLogo();
    static constexpr qint64 kMaxLogoBytes = 2 * 1024 * 1024;

    // backup
    /// Writes mithnah-settings-<date>-<time>.json in `dir` (config only: no PIN hash, no device tokens, they are not in the config).
    common::Result<QString> exportConfig(const QString& dir) const;
    /// Replaces the whole config with the file's (schema must be the current one). Needs unlock().
    common::Status importConfig(const QString& file);

    // phones
    common::Status revokeDevice(const QString& deviceId);
    QString deviceName(const QString& deviceId) const;

    // diagnostics
    common::Result<QString> exportDiagnostics(const QString& dir) const;

    static bool isDefaultLocation(const config::Config& c);
    const ModelEnv& env() const { return env_; }

private:
    const SettingDef* findDef(const QString& id) const;
    common::Status locked() const;
    common::Status apply(const std::function<void(config::Config&)>& edit);
    QVector<Row> rowsForDefs(Tab tab) const;
    Row rowFromDef(const SettingDef& d, const config::Config& c) const;
    void addAdvancedSpecials(QVector<Row>& rows) const;
    public:
    /// "٢٠٢٦/١٢/١٢ ٠٩:٣٠" (Arabic-Indic digits, isolated left-to-right); without the time when `withTime` is false.
    QString formatWall(const common::CivilDateTime& t, bool withTime = true) const;

private:

    ModelEnv env_;
    bool unlocked_ = false;
    mutable Row lastFound_;
};

}  // namespace mithnah::settings
