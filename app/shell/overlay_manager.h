// The overlay manager: the stack of open overlays over the wall, in ONE place (DIRECTOR-VERDICT: "one overlay manager, one keyboard owner,
// one Esc order"). Replaces the old app's thirteen independent components, each with its own document key listener.
//
//   top()        the keyboard owner: the open overlay with the highest level (ties: the one opened last)
//   closeTop()   what Esc does: asks the top overlay to close, exactly one layer per call
//   toggle(id)   what an F-key does: closes the overlay when open, otherwise creates it from its factory and opens it
// Overlays of one exclusive group replace each other (opening settings while the library is open closes the library first); an overlay that
// refuses to close (requestClose() false) keeps the newcomer out. Overlays are created lazily from factories (cold start: nothing is built
// until it is asked for) and deleted when closed. Everything runs on the main thread.
#pragma once

#include <QObject>
#include <QPointer>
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

    /// Sizes every overlay to the host rectangle (the window calls it on resize).
    void relayout();

signals:
    void opened(const QString& id);
    void closed(const QString& id);

private:
    struct Entry {
        QPointer<Overlay> overlay;
        quint64 seq = 0;
    };
    void sortAndRaise();
    void remove(Overlay* overlay);
    void giveFocusToTop();
    std::vector<Entry>::iterator findEntry(const QString& id);
    std::vector<Entry>::const_iterator findEntry(const QString& id) const;

    QWidget* host_;
    std::vector<Entry> stack_;   ///< sorted bottom -> top
    std::map<QString, Factory> factories_;
    quint64 nextSeq_ = 1;
};

}  // namespace mithnah::shell
