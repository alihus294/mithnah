#include "pairing/pairing_overlay.h"

#include <cmath>

#include <QMouseEvent>
#include <QPainter>
#include <QPointer>

#include <algorithm>

#include "pairing/strings_ar.h"
#include "settings/kit.h"
#include "shell/error_presenter.h"
#include "text/arabic_digits.h"
#include "text/text_layout.h"

namespace mithnah::pairing {

namespace kit = mithnah::settings::kit;

PairingOverlay::PairingOverlay(shell::FeatureHost& host, PairingHub* hub, QWidget* parent)
    : shell::Overlay(QString::fromLatin1(shell::ids::kPairing), kPairingLevel, parent),
      host_(host),
      hub_(hub),
      gate_(&host.secrets),
      panel_(new settings::PinEntryPanel(&host.theme, this)) {
    setFocusPolicy(Qt::StrongFocus);
    keys_ = helpKeys();
    panel_->setTexts(str(Str::GateTitle), str(Str::GateText), str(Str::GateHint));
    connect(panel_, &settings::PinEntryPanel::submitted, this, [this](const QString& pin) { submitGatePin(pin); });
    connect(panel_, &settings::PinEntryPanel::cancelled, this, [this] { emit closeRequested(); });
    connect(panel_, &settings::PinEntryPanel::retryRequested, this, [this] { applyGate(gate_.retry(host_.config.config().supportContact)); });
    // the card is the settings module's (UX-D10); without that module there is no button that opens nothing
    panel_->setHelpOffer([this] { return host_.overlays().hasFactory(QString::fromLatin1(shell::ids::kPinHelp)); });
    connect(panel_, &settings::PinEntryPanel::helpRequested, this, [this] { host_.overlays().open(QString::fromLatin1(shell::ids::kPinHelp)); });
    connect(&host_.theme, &theme::ThemeController::changed, this, [this] { update(); });
    connect(hub_, &PairingHub::backendChanged, this, [this] { watchBackend(); update(); });
    connect(hub_, &PairingHub::firewallChanged, this, [this] {
        if (open_ && !firewallStopsServer()) openPairing();   // the rule was made and the server runs: the code appears without leaving the screen
        update();
    });
    watchBackend();
}

const shell::KeyMap& PairingOverlay::helpKeys() {
    static const shell::KeyMap map = [] {
        shell::KeyMap m;
        m.add({Qt::Key_Return, Qt::Key_Enter}, QStringLiteral("hotspot"), str(Str::KeyHotspot));
        return m;
    }();
    return map;
}

PairingOverlay::~PairingOverlay() { closeBackend(); }

void PairingOverlay::aboutToOpen() {
    gate_.cancel();
    panel_->setChecking(false);
    applyGate(gate_.probe(host_.config.config().supportContact));
}

void PairingOverlay::closeBackend() {
    if (!opened_) return;
    opened_ = false;
    if (openedOn_) openedOn_->close();
    openedOn_.clear();
}

void PairingOverlay::watchBackend() {
    disconnect(backendConn_);
    if (opened_ && openedOn_ != hub_->backend()) {  // the hub got another backend while pairing was open: the old one must not stay open
        closeBackend();
        if (open_) openPairing();
    }
    backendConn_ = connect(hub_->backend(), &PairingBackend::changed, this, [this] { onBackendChanged(); });
}

void PairingOverlay::applyGate(const settings::GateStatus& s) {
    gateStatus_ = s;
    open_ = s.open();
    if (open_) {
        panel_->hide();
        openPairing();
    } else {
        panel_->setMessage(s.message);
        panel_->setMode(s.kind == settings::GateStatus::Kind::Unavailable ? settings::PinEntryPanel::Mode::Unavailable : settings::PinEntryPanel::Mode::Entry);
        panel_->clearPin();
        panel_->setGeometry(rect());
        panel_->show();
    }
    update();
}

void PairingOverlay::submitGatePin(const QString& pin) {
    if (open_ || gate_.checking()) return;   // one check at a time; a second Enter while the first is out does nothing
    // The check takes about a second on a weak PC, so it runs off the UI thread (rulings 4, 67, 68, 108): "checking" is painted first, the
    // answer comes back here, and closing the screen drops it (aboutToClose) so a late "granted" can never open a closed screen.
    panel_->setChecking(true);
    QPointer<PairingOverlay> self(this);
    gate_.attemptAsync(pin, [self](const settings::GateStatus& s) {
        if (!self) return;
        self->panel_->setChecking(false);
        self->applyGate(s);
    }, host_.config.config().supportContact);
}

void PairingOverlay::openPairing() {
    if (opened_ || firewallStopsServer()) return;   // no rule: the phone server does not run, so there is nothing to open (ruling 120)
    error_.clear();
    const common::Status s = hub_->backend()->open();
    if (!s.ok()) {
        // "server stopped" is shown as the stopped state; any other failure as a plain message (never the code or the secrets)
        if (s.error().code != "pairing.server_stopped") error_ = str(Str::OpenFailed);
        return;
    }
    opened_ = true;
    openedOn_ = hub_->backend();
    sawOpen_ = state().open;
}

void PairingOverlay::onBackendChanged() {
    const PairingState st = state();
    if (st.open) sawOpen_ = true;
    if (opened_ && sawOpen_ && !st.open) {  // the server closed pairing (ten minutes, or it stopped): the screen has nothing to show
        opened_ = false;
        openedOn_.clear();
        emit closeRequested();
        return;
    }
    update();
}

void PairingOverlay::aboutToClose() {
    gate_.cancel();   // a late answer must not open the secrets of a closed screen; nothing is counted for it
    panel_->setChecking(false);
    closeBackend();
    qr_.reset();
    qrUrl_.clear();
}

const std::optional<QrCode>& PairingOverlay::qr() {
    // no code while the gate is shut or pairing is closed: a backend may still carry a stale URL, and a locked screen must show nothing
    const PairingState st = state();
    const QString url = (open_ && st.open && !firewallStopsServer()) ? st.pairingUrl : QString();
    if (url != qrUrl_) {
        qrUrl_ = url;
        qr_ = url.isEmpty() ? std::nullopt : QrCode::encode(url);
    }
    return qr_;
}

bool PairingOverlay::firewallStopsServer() const {
    const FirewallStatus f = hub_->firewallStatus();
    return f == FirewallStatus::Missing || f == FirewallStatus::Asking;
}

void PairingOverlay::requestFirewallRule() { hub_->requestFirewallRule(); }

void PairingOverlay::openHotspotSettings() { hub_->backend()->openHotspotSettings(); }

bool PairingOverlay::hotspotOffered() const {
    const PairingState st = state();
    return st.network == PairingState::Network::Offline && st.hotspotPossible;
}

QStringList PairingOverlay::offlineParagraphs() const {
    const bool hotspot = state().hotspotPossible;
    QStringList out{str(Str::OfflineText)};
    if (hotspot) out << str(Str::OfflineHotspot);
    out << str(Str::OfflineFirewall);
    if (hotspot) out << str(Str::HotspotNote);
    return out;
}

bool PairingOverlay::handleKey(QKeyEvent* e) {
    if (!open_) {
        panel_->handleKey(e);
        return true;
    }
    return shell::Overlay::handleKey(e);
}

bool PairingOverlay::onAction(const QString& a) {
    if (a == QLatin1String("hotspot")) {   // Enter presses the one button the screen shows
        if (hub_->firewallStatus() == FirewallStatus::Missing) requestFirewallRule();
        else if (hotspotOffered()) openHotspotSettings();
        return true;
    }
    return false;
}

void PairingOverlay::resizeEvent(QResizeEvent*) { panel_->setGeometry(rect()); }

void PairingOverlay::mousePressEvent(QMouseEvent* e) {
    if (!open_) return;
    const kit::Look look(&host_.theme, window()->size());
    const int margin = look.px(theme::space::k6);
    const int btnH = kit::linePitch(look, theme::type::kBody) + look.px(26);
    const QRect close(margin, height() - margin - btnH, look.px(300), btnH);
    if (close.contains(e->pos())) {
        emit closeRequested();
        return;
    }
    if (hub_->firewallStatus() == FirewallStatus::Missing) {
        if (QRect(width() - margin - look.px(700), height() - margin - btnH, look.px(700), btnH).contains(e->pos())) requestFirewallRule();
        return;
    }
    if (hotspotOffered()) {
        const QRect hotspot(width() - margin - look.px(700), height() - margin - btnH, look.px(700), btnH);
        if (hotspot.contains(e->pos())) openHotspotSettings();
    }
}

int PairingOverlay::textLimit() const {
    const kit::Look look(&host_.theme, window()->size());
    return height() - look.px(theme::space::k6);
}

void PairingOverlay::paintEvent(QPaintEvent*) {
    const kit::Look look(&host_.theme, window()->size());
    QPainter p(this);
    p.fillRect(rect(), look.pal.bgBase);
    if (!open_) return;
    p.setRenderHint(QPainter::Antialiasing);
    const PairingState st = state();
    const int margin = look.px(theme::space::k6);
    const int btnH = kit::linePitch(look, theme::type::kBody) + look.px(26);
    const QRect content(margin, margin, width() - 2 * margin, height() - 3 * margin - btnH);
    const QRect closeBtn(margin, height() - margin - btnH, look.px(300), btnH);
    auto block = [&](QRect* r, int* y, const QString& s, double px, const QColor& c, Qt::Alignment a = Qt::AlignRight, bool head = false) {
        const text::TextStyle style = head ? kit::titleStyle(look, px, c, a) : kit::style(look, px, c, a);
        const int h = kit::blockHeight(s, style, r->width());
        kit::drawBlock(&p, QRect(r->left(), *y, r->width(), h), s, style);
        *y += h + look.px(10);
    };

    using N = PairingState::Network;
    if (firewallStopsServer()) {
        // the phone server is not running: no code, no QR; one explanation and (Missing) one button, or the waiting state (Asking)
        QRect text = content;
        int y = text.top();
        const bool asking = hub_->firewallStatus() == FirewallStatus::Asking;
        block(&text, &y, str(asking ? Str::FirewallAskingTitle : Str::FirewallMissingTitle), theme::type::kTitle, look.pal.textPrimary, Qt::AlignRight, true);
        block(&text, &y, str(asking ? Str::FirewallAskingText : Str::FirewallMissingText), theme::type::kBody * 1.25, look.pal.textSecondary);
        if (!asking) {
            block(&text, &y, str(Str::FirewallMissingNote), theme::type::kBody * 0.9, look.pal.textMuted);
            kit::drawButton(&p, look, QRect(width() - margin - look.px(700), height() - margin - btnH, look.px(700), btnH), str(Str::FirewallButton), kit::ButtonKind::Primary, true);
        }
    } else if (st.network == N::Lan || st.network == N::Hotspot) {
        const int gap = look.px(theme::space::k6);
        const int qrSide = std::min(content.height(), content.width() * 2 / 5);
        const QRect qrArea(content.left(), content.top() + (content.height() - qrSide) / 2, qrSide, qrSide);
        // The text column stands beside «إغلاق», not above it, so it may run to the screen's bottom margin. Where it still does not fit (1366x768, large
        // text, after a pairing: the last line was cut), its sizes and gaps shrink a step at a time until it does.
        const QRect text(content.left() + qrSide + gap, content.top(), content.width() - qrSide - gap, textLimit() - content.top());
        auto column = [&](double k, bool draw) {
            int y = text.top();
            auto para = [&](const QString& s, double px, const QColor& c, bool head = false) {
                const text::TextStyle style = head ? kit::titleStyle(look, px * k, c, Qt::AlignRight) : kit::style(look, px * k, c, Qt::AlignRight);
                const int h = kit::blockHeight(s, style, text.width());
                if (draw) kit::drawBlock(&p, QRect(text.left(), y, text.width(), h), s, style);
                y += h + qRound(look.px(10) * k);
            };
            auto line = [&](const QRect& r, const QString& s, const text::TextStyle& style) {
                if (draw) kit::drawLine(&p, r, s, style);
            };
            para(str(Str::Title), theme::type::kHeading * 0.7, look.pal.textPrimary, true);
            // the camera first, in three steps; the address and the code, smaller, are for a camera that does not help
            for (const Str step : {Str::StepWifi, Str::StepCamera, Str::StepLink}) para(str(step), theme::type::kBody, look.pal.textSecondary);
            y += qRound(look.px(12) * k);
            para(str(Str::Fallback), kit::kNoteText, look.pal.textMuted);
            if (!st.addresses.isEmpty()) {
                const int lh = kit::linePitch(look, kit::kNoteText * k);
                line(QRect(text.left(), y, text.width(), lh), str(Str::AddressLabel), kit::style(look, kit::kNoteText * k, look.pal.textMuted, Qt::AlignRight));
                line(QRect(text.left(), y, text.width(), lh), text::ltrIsolate(st.addresses.first()), kit::style(look, kit::kNoteText * k, look.pal.accentBright, Qt::AlignLeft));
                y += lh + qRound(look.px(10) * k);
            }
            if (!st.code.isEmpty()) {
                const int lh = kit::linePitch(look, theme::type::kTitle * k);
                line(QRect(text.left(), y, text.width(), lh), str(Str::CodeLabel), kit::style(look, kit::kNoteText * k, look.pal.textMuted, Qt::AlignRight));
                // The code reads left to right like on the phone keyboard. Bidi puts the space between two Arabic-Indic digit groups at the
                // right-to-left level (UAX 9 N1), which swaps the groups; so each group of three is drawn on its own, left to right.
                text::TextStyle codeStyle = kit::style(look, theme::type::kTitle * k, look.pal.accentBright, Qt::AlignLeft);
                codeStyle.direction = Qt::LeftToRight;
                const QString g1 = text::toArabicIndic(st.code.left(3)), g2 = text::toArabicIndic(st.code.mid(3));
                const text::LaidText laid1 = text::layoutText(g1, codeStyle, 100000);
                const int w1 = static_cast<int>(std::ceil(laid1.lineWidth(0))) + qRound(look.px(28) * k);
                line(QRect(text.left(), y, text.width(), lh), g1, codeStyle);
                if (!g2.isEmpty()) line(QRect(text.left() + w1, y, text.width() - w1, lh), g2, codeStyle);
                y += lh + qRound(look.px(10) * k);
            }
            if (st.codeBlockedForMs > 0) para(str(Str::CodeLocked), kit::kNoteText, look.pal.dangerText);
            else if (st.attemptsLeft > 0 && st.attemptsLeft <= 2 && !st.code.isEmpty()) para(str(Str::AttemptsLeft).arg(text::toArabicIndic(QString::number(st.attemptsLeft))), kit::kNoteText, look.pal.textMuted);
            if (!st.lastPairedDevice.isEmpty()) para(str(Str::Paired).arg(st.lastPairedDevice), theme::type::kBody, look.pal.accentBright);
            if (hub_->firewallStatus() == FirewallStatus::Blocked && st.lastPairedDevice.isEmpty()) {   // a phone that was paired opened the page
                para(str(Str::FirewallBlocked), kit::kNoteText, look.pal.dangerText);
                para(shell::ErrorPresenter::contactLine(host_.config.config().supportContact, false), kit::kNoteText, look.pal.dangerText);
            }
            if (!error_.isEmpty()) para(error_, kit::kNoteText, look.pal.dangerText);
            return y - qRound(look.px(10) * k);   // without the gap under the last line
        };
        double k = 1.0;
        while (k > 0.65 && column(k, false) > textLimit()) k -= 0.05;
        textBottom_ = column(k, true);
        // the QR (dark on white), centred in its area, whole pixels per module
        if (const auto& q = qr()) {
            const int ms = q->moduleSizeFor(qrSide);
            const int side = q->pixelSide(ms);
            q->paint(&p, QPoint(qrArea.left() + (qrSide - side) / 2, qrArea.top() + (qrSide - side) / 2), ms);
        } else if (!st.pairingUrl.isEmpty()) {
            QRect r = qrArea;
            int yy = r.top();
            block(&r, &yy, str(Str::QrTooLong), kit::kNoteText, look.pal.dangerText, Qt::AlignHCenter);
        }
    } else if (st.network == N::Offline) {
        QRect text = content;
        int y = text.top();
        block(&text, &y, str(Str::OfflineTitle), theme::type::kTitle, look.pal.textPrimary, Qt::AlignRight, true);
        for (const QString& s : offlineParagraphs()) {
            const bool note = s == str(Str::HotspotNote);
            const bool firewall = s == str(Str::OfflineFirewall);
            block(&text, &y, s, note ? kit::kNoteText : theme::type::kBody, note ? look.pal.textFaint : firewall ? look.pal.textMuted : look.pal.textSecondary);
        }
        if (!error_.isEmpty()) block(&text, &y, error_, kit::kNoteText, look.pal.dangerText);
        if (hotspotOffered())
            kit::drawButton(&p, look, QRect(width() - margin - look.px(700), height() - margin - btnH, look.px(700), btnH), str(Str::HotspotButton), kit::ButtonKind::Primary, true);
    } else {
        QRect text = content;
        int y = text.top();
        block(&text, &y, str(Str::StoppedTitle), theme::type::kTitle, look.pal.textPrimary, Qt::AlignRight, true);
        block(&text, &y, str(Str::StoppedText), theme::type::kBody, look.pal.textSecondary);
        if (!error_.isEmpty()) block(&text, &y, error_, kit::kNoteText, look.pal.dangerText);
    }
    kit::drawButton(&p, look, closeBtn, str(Str::Close), kit::ButtonKind::Normal, false);
}

}  // namespace mithnah::pairing
