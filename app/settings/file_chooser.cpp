#include "settings/file_chooser.h"

#include <QDir>
#include <QFileInfo>
#include <QStorageInfo>

#include <memory>

#include "settings/strings_ar.h"

namespace mithnah::settings {

namespace {

constexpr int kMaxEntries = 300;

struct Entry {
    enum class Kind { Roots, Parent, UseFolder, Folder, File } kind = Kind::File;
    QString path;
};

struct State {
    FileRequest request;
    QString current;  ///< empty: the list of roots
    QVector<Entry> entries;
    std::function<void(const QString&)> picked;
};

QString display(const QString& path) { return QDir::toNativeSeparators(path); }

void fill(ListDialog* dialog, State& st) {
    QVector<ListItem> items;
    st.entries.clear();
    auto add = [&](Entry::Kind k, const QString& path, const QString& label, const QString& detail = QString()) {
        st.entries.push_back({k, path});
        ListItem it;
        it.label = label;
        it.detail = detail;
        items.push_back(it);
    };
    if (st.current.isEmpty()) {
        dialog->setFooter(str(Str::FcRoots));
        for (const QString& r : st.request.roots) add(Entry::Kind::Folder, r, display(r));
        if (items.isEmpty()) {
            ListItem none;
            none.label = str(Str::FcNoRoots);
            none.enabled = false;
            st.entries.push_back({Entry::Kind::Roots, QString()});
            items.push_back(none);
        }
        dialog->setItems(items, 0);
        return;
    }
    dialog->setFooter(display(st.current));
    add(Entry::Kind::Parent, QString(), str(Str::FcParent));
    if (st.request.mode == FileRequest::Mode::PickFolder) add(Entry::Kind::UseFolder, st.current, str(Str::FcUseFolder));
    const QDir dir(st.current);
    int count = 0;
    for (const QFileInfo& fi : dir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::Readable, QDir::Name | QDir::IgnoreCase)) {
        if (++count > kMaxEntries) break;
        add(Entry::Kind::Folder, fi.absoluteFilePath(), fi.fileName(), str(Str::FcFolder));
    }
    if (st.request.mode == FileRequest::Mode::OpenFile) {
        for (const QFileInfo& fi : dir.entryInfoList(QDir::Files | QDir::Readable, QDir::Name | QDir::IgnoreCase)) {
            if (!st.request.extensions.contains(fi.suffix().toLower())) continue;
            if (++count > kMaxEntries) break;
            add(Entry::Kind::File, fi.absoluteFilePath(), fi.fileName());
        }
        if (st.entries.size() == 1) {
            ListItem none;
            none.label = str(Str::FcEmpty);
            none.enabled = false;
            st.entries.push_back({Entry::Kind::Roots, QString()});
            items.push_back(none);
        }
    }
    // the first row after "parent" is the natural place to start
    dialog->setItems(items, items.size() > 1 ? 1 : 0);
}

bool isRoot(const State& st, const QString& path) {
    const QString clean = QDir::cleanPath(path);
    for (const QString& r : st.request.roots)
        if (QDir::cleanPath(r) == clean) return true;
    return QFileInfo(path).isRoot();
}

}  // namespace

QStringList defaultFileRoots(const QStringList& extra) {
    QStringList roots;
    for (const QStorageInfo& v : QStorageInfo::mountedVolumes()) {
        if (!v.isValid() || !v.isReady()) continue;
        const QString p = v.rootPath();
        // Linux mounts many pseudo file systems; the operator's media are under /media, /mnt, /run/media (and every drive letter on Windows)
#ifndef Q_OS_WIN
        if (!(p.startsWith(QLatin1String("/media")) || p.startsWith(QLatin1String("/mnt")) || p.startsWith(QLatin1String("/run/media")))) continue;
#endif
        if (!roots.contains(p)) roots << p;
    }
    for (const QString& e : extra)
        if (!e.isEmpty() && !roots.contains(e)) roots << e;
    return roots;
}

ListDialog* openFileChooser(shell::OverlayManager* overlays, theme::ThemeController* theme, const FileRequest& request,
                            std::function<void(const QString&)> onPicked) {
    auto st = std::make_shared<State>();
    st->request = request;
    st->picked = std::move(onPicked);
    auto* dialog = new ListDialog(QString::fromLatin1(dialog_ids::kFiles), theme, request.title, nullptr);
    fill(dialog, *st);
    dialog->onChoose = [dialog, st](int index) {
        if (index < 0 || index >= st->entries.size()) return false;
        const Entry e = st->entries[index];
        switch (e.kind) {
            case Entry::Kind::Roots: return false;
            case Entry::Kind::Parent: {
                if (isRoot(*st, st->current)) {
                    st->current.clear();
                } else {
                    QDir d(st->current);
                    st->current = d.cdUp() ? d.absolutePath() : QString();
                }
                fill(dialog, *st);
                return false;
            }
            case Entry::Kind::Folder:
                st->current = e.path;
                fill(dialog, *st);
                return false;
            case Entry::Kind::UseFolder:
            case Entry::Kind::File:
                if (st->picked) st->picked(e.path);
                return true;
        }
        return false;
    };
    return qobject_cast<ListDialog*>(overlays->open(dialog));
}

}  // namespace mithnah::settings
