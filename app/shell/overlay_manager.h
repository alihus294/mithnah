// The overlay manager: the stack of open overlays over the wall, in ONE place (DIRECTOR-VERDICT: "one overlay manager, one keyboard owner,
// one Esc order"). Replaces the old app's thirteen independent components, each with its own document key listener.
//
//   top()        the keyboard owner: the open overlay with the highest level (ties: the one opened last)
//   closeTop()   what Esc does: asks the top overlay to close, exactly one layer per call
//   toggle(id)   what an F-key does: closes the overlay when open, otherwise creates it from its factory and opens it
// Overlays of one exclusive group replace each other (opening settings while the library is open closes the library first); an overlay that
// refuses to close (requestClose() false) keeps the newcomer out. Overlays are created lazily from factories (cold start: nothing is built
// until it is asked for) and deleted when closed. Everything runs on the main thread.
//
// Idle close (ruling 146): a panel left open would block updates and the weekly restart for ever, so every overlay closes itself (through
// requestClose(), like Esc) after 10 minutes without a key press or mouse input; slideshow and tracker (wall content, not panels) after 3 hours.
// An unfinished PIN entry goes with its overlay. One timer, set to the earliest deadline and re-set when it wakes (input only moves a time stamp,
// so there is no per-event timer work). Never while Overlay::idleCloseBlocked() or the global blocker (a Windows consent prompt, the place
// confirmation: installed by the integration) says no; then, or when requestClose() refuses, the overlay is asked again a minute later.
//
// Two screens (ruling 902): while there is a desk (setDesk) a dua and the counter live in the host, before the worshippers, and every other overlay in the desk,
// before the operator. It stays one stack with one keyboard owner: what is open on the desk is above what is on the wall, whatever the levels say.
#pragma once

#include <QObject>
#include <QElapsedTimer>
#include <QPointer>
#include <QTimer>
#include <QString>
#include <QStringList>

#include <functional>
#include <map>
#include <vector>

#include "shell/overlay.h"

namespace mithnah::shell {

class OverlayManager : public QObject {
    Q_OBJECT
public:
    using Factory = std::function<Overlay*(QWidget* parent)>;

    /// `host` is the window the overlays live in (their parent); they are sized to its rectangle.
    explicit OverlayManager(QWidget* host, QObject* parent = nullptr);

    void registerFactory(const QString& id, Factory factory);
    bool hasFactory(const QString& id) const { return factories_.count(id) != 0; }

    /// Opens the overlay with this id (creating it); returns the open overlay, or nullptr when there is no factory or a replaced overlay
    /// refused to close. Already open: it is returned unchanged.
    Overlay* open(const QString& id);
    /// Adopts an overlay created by the caller (the manager owns and deletes it). Same rules; on refusal the overlay is deleted.
    Overlay* open(Overlay* overlay);
    /// Closes when open (through requestClose()), opens when closed. Returns true when the overlay is open afterwards.
    bool toggle(const QString& id);
    /// Asks the overlay to close; true when it is gone.
    bool close(const QString& id);
    /// Esc: asks the top overlay to close. True when an overlay was closed; false when none was open or it refused.
    bool closeTop();
    /// Removes without asking (the feature saw the state change elsewhere, e.g. the phone closed the slideshow). No-op when not open.
    void forceClose(const QString& id);

    bool isOpen(const QString& id) const;
    Overlay* find(const QString& id) const;
    Overlay* top() const;
    int count() const;
    /// Ids from the bottom of the stack to the top.
    QStringList openIds() const;

    /// Sizes every overlay to the rectangle of its host (the windows call it on resize).
    void relayout();

    /// ---- two screens (ruling 902) ----
    /// The operator's window, or null when there is one screen and everything is in the host. What is open moves to its place as it is: nothing is closed and
    /// nothing typed is lost, except the menu's list where it would end under a dua.
    void setDesk(QWidget* desk);
    QWidget* desk() const { return desk_; }
    /// The top overlay of the desk; null: none, or no desk.
    Overlay* topOnDesk() const;
    /// The top overlay of the worshippers' screen while there is a desk; without one, of those that would stay there.
    Overlay* topOnWall() const;
    /// The dua or the counter under the menu's list on the desk: it gets the keys the list has no use for, or a presenter remote would be dead while the list stands open.
    Overlay* underMenu() const;

    /// ---- idle close (ruling 146) ----
    struct IdlePolicy {
        qint64 panelMs = 10 * 60 * 1000;           ///< settings, library, favourites, pairing, help, dialogs, the quit dialog, the time panel
        qint64 wallContentMs = 3 * 60 * 60 * 1000; ///< slideshow and tracker
        qint64 retryMs = 60 * 1000;                ///< when an overlay is blocked or refuses: ask again after this
    };
    void setIdlePolicy(const IdlePolicy& policy);
    IdlePolicy idlePolicy() const { return policy_; }
    /// The clock the deadlines use (milliseconds, monotonic). Default: a steady clock. Tests inject a fake one and call idleCheck().
    void setIdleClock(std::function<qint64()> nowMs);
    /// A reason not to close anything now (a running Windows consent prompt, the place confirmation). Called from the idle timer only.
    void setIdleBlocker(std::function<bool()> blocked);
    /// Counts as input now (key, mouse and touch events are noticed by themselves; only the phone commands that act on the open slideshow or tracker call this; other phone commands do not).
    void noteActivity();
    /// Closes every overlay whose idle time is up (and not blocked), then sets the timer for the next deadline. The timer calls it.
    void idleCheck();
    /// The idle time of this kind of overlay now (what idleCloseAfterMs() = -1 means for it); 0 = never.
    qint64 idleTimeoutFor(const Overlay* overlay) const;

signals:
    void opened(const QString& id);
    void closed(const QString& id);
    /// An overlay was closed because nobody touched the screen (after closed()).
    void idleClosed(const QString& id);
    /// noteActivity() was called: somebody drove the open slideshow or tracker from a phone (a source that is no input event of the wall; UX-B4, ruling 822).
    void activityNoted();

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    struct Entry {
        QPointer<Overlay> overlay;
        quint64 seq = 0;
        qint64 openedAtMs = 0;
        qint64 retryAtMs = 0;   ///< blocked or refused: not before this instant
    };
    qint64 nowMs() const;
    qint64 deadlineOf(const Entry& e) const;   ///< -1 = never
    void scheduleIdle();
    void sortAndRaise();
    void remove(Overlay* overlay);
    void giveFocusToTop();
    void giveFocusOnTwoScreens();
    static bool forTheWorshippers(const QString& id);
    QWidget* hostFor(const QString& id) const { return desk_ && !forTheWorshippers(id) ? desk_ : host_; }
    std::vector<Entry>::iterator findEntry(const QString& id);
    std::vector<Entry>::const_iterator findEntry(const QString& id) const;

    QWidget* host_;
    QWidget* desk_ = nullptr;
    std::vector<Entry> stack_;   ///< sorted bottom -> top
    std::map<QString, Factory> factories_;
    quint64 nextSeq_ = 1;

    IdlePolicy policy_;
    std::function<qint64()> clock_;
    std::function<bool()> blocker_;
    QElapsedTimer steady_;
    qint64 lastInputMs_ = 0;
    QTimer idleTimer_;
};

}  // namespace mithnah::shell
