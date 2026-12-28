// What the operator's window says while no panel is open on it (ruling 902): what the worshippers have before them, and the buttons they do not see. The shell
// knows nothing of duas, prayers or the counter: each feature hands in a DeskSource for its screen (MainWindow::setDeskSource) that reads the same state as the
// screen itself, and whose buttons give the same commands. The page of a dua is handed over as the lines the wall draws, never cut or typed anew.
#pragma once

#include <QString>
#include <QStringList>
#include <QVector>

#include <functional>

namespace mithnah::shell {

struct DeskButton {
    QString id;               ///< what DeskSource::press is told
    QString label;
    bool chosen = false;
    bool list = false;        ///< the place of the list (DeskNow::list) in the row, no button
    bool operator==(const DeskButton& o) const { return id == o.id && label == o.label && chosen == o.chosen && list == o.list; }
};

struct DeskNow {
    QString title;            ///< the dua, the prayer, the mosque
    QString headline;         ///< the page's number, the rakah, the next prayer; large in the middle when there is no text
    QString heading;          ///< of the page
    QStringList text;         ///< the page's lines, in the reading font
    QStringList under;        ///< the page's smaller lines
    QString note;             ///< what the operator should know now
    QVector<QVector<DeskButton>> rows;   ///< each from right to left
    QStringList list;         ///< the entries of the one list a screen may have (the imams)
    int listIndex = 0;
    bool operator==(const DeskNow& o) const {
        return title == o.title && headline == o.headline && heading == o.heading && text == o.text && under == o.under && note == o.note && rows == o.rows &&
               list == o.list && listIndex == o.listIndex;
    }
};

struct DeskSource {
    std::function<DeskNow()> now;
    std::function<void(const QString& id)> press;
    std::function<void(int index)> choose;   ///< an entry of the list
};

}  // namespace mithnah::shell
