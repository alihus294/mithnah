// The help screen (F1): the support contact, what to do for the five things people come for, and the keys of the screen that is open under it
// (help_content.h: from that screen's own key map). «إغلاق» stands at the top left (ruling 888); a click anywhere closes too. Non-modal so F1
// closes it again; it closes itself when another screen opens (that screen would otherwise be hidden behind it).
#pragma once

#include "help/help_content.h"
#include "settings/kit.h"
#include "shell/feature_host.h"
#include "shell/overlay.h"

namespace mithnah::help {

class HelpOverlay : public shell::Overlay {
    Q_OBJECT
public:
    HelpOverlay(shell::FeatureHost& host, QWidget* parent);

    const HelpContent& content() const { return content_; }
    void refresh();   ///< rebuilds the content from the live key maps and config
    QRect closeButton() const;   ///< «إغلاق», fixed at the top left whatever the page is scrolled to
    int scroll() const { return scroll_; }
    /// Width of the key-cap column on a page `pageWidth` wide: every key name stands on one line inside it (ruling 208; tests check that).
    /// The key caps of one row: ONE cap per key, never two keys in a cap (ruling 208); a row of two keys shows two caps one under the other.
    static QStringList keyCaps(const QString& keys);
    /// The support line at the head of the page. Line 1: the title and the contact the operator typed (digits in the wall's script, each
    /// digit run left to right: text::contactText), or, with none written, «اتصل بمن ثبّت الجهاز.» (ruling 559). Line 2 (quieter, drawn
    /// under line 1): the sentence about where to write a contact; empty when one is written. Public so a test can lay the very same strings out.
    static QString supportText(const QString& contact);
    static QString supportNote(const QString& contact);
    int keyColumnWidth(int pageWidth, const settings::kit::Look& look) const;

    const shell::KeyMap* keyMap() const override { return &keys_; }
    bool onAction(const QString& action) override;
    void aboutToOpen() override { refresh(); }

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void wheelEvent(QWheelEvent*) override;

private:
    struct Line {
        enum class Kind { Title, Support, Heading, Task, Keys, Section, Key } kind = Kind::Key;
        QString a, b;  ///< Key: keys + description; Support: the line + the note; others: text in a
        int height = 0;
    };
    QVector<Line> lines(int width, const settings::kit::Look& look) const;
    void scrollBy(int delta);

    shell::FeatureHost& host_;
    HelpContent content_;
    shell::KeyMap keys_;
    int scroll_ = 0;
    int maxScroll_ = 0;
};

}  // namespace mithnah::help
