#ifndef CR_PROGRESS_IMPORT_H
#define CR_PROGRESS_IMPORT_H

#include "readerbackup.h"
#include "historymerge.h"
#include <set>
#include <vector>

namespace progressimport {

enum class Result { Applied, NoChanges, ReviewAgain, Failed };

struct Conflict {
    int incoming;
    lString32 title, path;
    CRBookmark local, backup;
    bool useBackup = false;
};

struct Preview {
    int books = 0;
    int unlinked = 0;
    int bookmarks = 0;
    int skipped = 0;
    std::vector<Conflict> conflicts;
};

class Plan {
    CRFileHist _incoming;
    int _skipped = 0;
    Preview _preview;

    static bool compatible(CRFileHistRecord &local, CRFileHistRecord &incoming) {
        // A legacy path match alone is insufficient to identify a copy on
        // another device. Anchors also have to use the same DOM coordinates.
        return local.getFingerprint() == incoming.getFingerprint() &&
               local.getDOMversion() == incoming.getDOMversion();
    }

    struct BookmarkKey {
        int type;
        std::array<lString32, 3> text;

        explicit BookmarkKey(CRBookmark &bookmark)
            : type(bookmark.getType()),
              text{{bookmark.getStartPos(), bookmark.getEndPos(), bookmark.getCommentText()}} {}

        bool operator<(const BookmarkKey &other) const {
            if (type != other.type)
                return type < other.type;
            for (size_t i = 0; i < text.size(); ++i) {
                const int order = text[i].compare(other.text[i]);
                if (order)
                    return order < 0;
            }
            return false;
        }
    };

    static int mergeBookmarks(CRFileHistRecord &local, CRFileHistRecord &source, bool apply) {
        auto &bookmarks = local.getBookmarks();
        const auto &incoming = source.getBookmarks();
        int added = 0;
        // Include additions in the lookup even during a read-only preview.
        std::set<BookmarkKey> seen;
        for (int i = 0; i < bookmarks.length(); ++i)
            seen.emplace(*bookmarks[i]);
        for (int i = 0; i < incoming.length(); ++i) {
            auto *bookmark = incoming[i];
            if (!bookmark->isValid() || bookmark->getType() == bmkt_lastpos)
                continue;
            if (!seen.emplace(*bookmark).second)
                continue;
            ++added;
            if (apply) {
                auto *copy = new CRBookmark(*bookmark);
                if (copy->getType() == bmkt_pos && copy->getShortcut() > 0 &&
                        local.getShortcutBookmark(copy->getShortcut())) {
                    const int free = local.getFirstFreeShortcutBookmark();
                    copy->setShortcut(free < 0 ? 0 : free);
                }
                bookmarks.add(copy);
            }
        }
        return added;
    }

    Preview inspect(CRFileHist &local) {
        Preview result;
        result.skipped = _skipped;
        const historymerge::BookIndex localBooks(local);
        const auto &books = _incoming.getRecords();
        for (int i = 0; i < books.length(); ++i) {
            auto &incoming = *books[i];
            auto *current = localBooks.find(incoming);
            if (!current) {
                ++result.books;
                ++result.unlinked;
                result.bookmarks += incoming.getBookmarks().length();
                continue;
            }
            if (!compatible(*current, incoming)) {
                ++result.skipped;
                continue;
            }
            const auto &backupPosition = incoming.getLastPos()->getStartPos();
            const auto &localPosition = current->getLastPos()->getStartPos();
            const bool different = !backupPosition.empty() && backupPosition != localPosition;
            const int additions = mergeBookmarks(*current, incoming, false);
            if (different || additions)
                ++result.books;
            result.bookmarks += additions;
            if (different && !localPosition.empty()) {
                auto title = current->getTitle();
                if (title.empty()) title = incoming.getTitle();
                result.conflicts.push_back({i, title, current->getFilePathName(),
                                            *current->getLastPos(), *incoming.getLastPos()});
            }
        }
        return result;
    }

public:
    bool load(const readerbackup::Bundle &bundle) {
        CRFileHist source;
        if (!bundle.readHistory(source))
            return false;
        _incoming.clear();
        _skipped = 0;
        _preview = Preview();
        auto &books = source.getRecords();
        historymerge::BookIndex incomingBooks(_incoming);
        for (int i = 0; i < books.length(); ++i) {
            auto &book = *books[i];
            if (book.getFingerprint().empty()) {
                ++_skipped;
                continue;
            }
            auto *existing = incomingBooks.find(book);
            if (existing && !compatible(*existing, book)) {
                ++_skipped;
                continue;
            }
            if (!existing) {
                existing = new CRFileHistRecord(book);
                existing->getBookmarks().clear();
                if (existing->getTitle().empty())
                    existing->setTitle(book.getFileName());
                _incoming.getRecords().add(existing);
                incomingBooks.add(existing);
            } else if (existing->getLastPos()->getStartPos().empty()) {
                existing->setLastPos(book.getLastPos());
            }
            mergeBookmarks(*existing, book, true);
        }
        return true;
    }

    void review(CRFileHist &local) { _preview = inspect(local); }
    const Preview &preview() const { return _preview; }
    void choose(size_t index, bool useBackup) { _preview.conflicts[index].useBackup = useBackup; }

    Result apply(CRFileHist &local) {
        Preview refreshed = inspect(local);
        if (refreshed.books != _preview.books || refreshed.unlinked != _preview.unlinked ||
                refreshed.bookmarks != _preview.bookmarks || refreshed.skipped != _preview.skipped ||
                refreshed.conflicts.size() != _preview.conflicts.size())
            return Result::ReviewAgain;
        for (size_t i = 0; i < refreshed.conflicts.size(); ++i) {
            auto &now = refreshed.conflicts[i];
            auto &then = _preview.conflicts[i];
            if (now.incoming != then.incoming || now.path != then.path ||
                    now.local.getStartPos() != then.local.getStartPos())
                return Result::ReviewAgain;
        }

        bool changed = false;
        size_t conflict = 0;
        const historymerge::BookIndex localBooks(local);
        const auto &books = _incoming.getRecords();
        for (int i = 0; i < books.length(); ++i) {
            auto &incoming = *books[i];
            auto *current = localBooks.find(incoming);
            if (!current) {
                auto *unlinked = new CRFileHistRecord(incoming);
                // A path from another device cannot be used to open a book.
                // The normal fingerprint lookup binds it when a copy is opened.
                unlinked->setFileName(lString32());
                unlinked->setFilePath(lString32());
                local.getRecords().add(unlinked);
                changed = true;
                continue;
            }
            if (!compatible(*current, incoming))
                continue;
            bool takePosition = current->getLastPos()->getStartPos().empty();
            if (conflict < _preview.conflicts.size() && _preview.conflicts[conflict].incoming == i)
                takePosition = _preview.conflicts[conflict++].useBackup;
            if (takePosition && !incoming.getLastPos()->getStartPos().empty()) {
                current->setLastPos(incoming.getLastPos());
                changed = true;
            }
            changed = mergeBookmarks(*current, incoming, true) || changed;
        }
        return changed ? Result::Applied : Result::NoChanges;
    }
};

} // namespace progressimport

#endif
