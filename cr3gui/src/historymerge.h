#ifndef CR_HISTORY_MERGE_H
#define CR_HISTORY_MERGE_H

#include "hist.h"
#include <map>
#include <vector>

namespace historymerge {

// Use the reader's history identity rules: prefer an exact path and content
// match, then matching content under a different path, then a legacy path.
class BookIndex {
    using Key = std::pair<lString32, lvpos_t>;
    struct KeyOrder {
        bool operator()(const Key &left, const Key &right) const
        {
            if (left.second != right.second)
                return left.second < right.second;
            return left.first.compare(right.first) < 0;
        }
    };
    std::map<Key, std::vector<CRFileHistRecord *>, KeyOrder> _paths;
    std::map<Key, CRFileHistRecord *, KeyOrder> _content;
public:
    explicit BookIndex(CRFileHist &history)
    {
        const auto &records = history.getRecords();
        for (int i = 0; i < records.length(); ++i)
            add(records[i]);
    }

    void add(CRFileHistRecord *record)
    {
        _paths[{record->getFilePathName(), record->getFileSize()}].push_back(record);
        if (!record->getFingerprint().empty())
            _content.emplace(Key{record->getFingerprint(), record->getFileSize()}, record);
    }

    CRFileHistRecord *find(CRFileHistRecord &book) const
    {
        auto path = _paths.find({book.getFilePathName(), book.getFileSize()});
        CRFileHistRecord *legacy = nullptr;
        if (path != _paths.end()) {
            for (auto *record : path->second) {
                if (!book.getFingerprint().empty() && record->getFingerprint() == book.getFingerprint())
                    return record;
                if (!legacy && (book.getFingerprint().empty() || record->getFingerprint().empty()))
                    legacy = record;
            }
        }
        if (!book.getFingerprint().empty()) {
            auto content = _content.find({book.getFingerprint(), book.getFileSize()});
            if (content != _content.end())
                return content->second;
        }
        return legacy;
    }
};

inline bool numberedBookmark(CRBookmark &bookmark)
{
    return bookmark.getType() == bmkt_pos && bookmark.getShortcut() > 0;
}

inline bool sameSlot(CRBookmark &a, CRBookmark &b)
{
    if (numberedBookmark(a) || numberedBookmark(b))
        return numberedBookmark(a) && numberedBookmark(b) && a.getShortcut() == b.getShortcut();
    return a.getType() == b.getType() && a.getStartPos() == b.getStartPos() &&
           a.getEndPos() == b.getEndPos() && a.getTimestamp() == b.getTimestamp();
}

inline bool sameBookmarkData(CRBookmark &a, CRBookmark &b)
{
    return sameSlot(a, b) && a.getStartPos() == b.getStartPos() &&
           a.getEndPos() == b.getEndPos() && a.getCommentText() == b.getCommentText() &&
           a.getTitleText() == b.getTitleText() && a.getPosText() == b.getPosText() &&
           a.getPercent() == b.getPercent() && a.getBookmarkPage() == b.getBookmarkPage();
}

inline bool sameBookmark(CRBookmark &a, CRBookmark &b)
{
    return sameBookmarkData(a, b) && a.getStartContext() == b.getStartContext() &&
           a.getEndContext() == b.getEndContext();
}

inline bool fillBookmarkContext(CRBookmark &to, CRBookmark &from)
{
    bool changed = false;
    if (to.getStartPos() == from.getStartPos() && to.getStartContext().empty() && !from.getStartContext().empty()) {
        to.setStartContext(from.getStartContext());
        changed = true;
    }
    if (to.getEndPos() == from.getEndPos() && to.getEndContext().empty() && !from.getEndContext().empty()) {
        to.setEndContext(from.getEndContext());
        changed = true;
    }
    return changed;
}

inline bool samePosition(CRFileHistRecord &a, CRFileHistRecord &b)
{
    // Saving stamps the last position on every checkpoint. The anchor is what
    // distinguishes a move from a stale session saving its unchanged page.
    return a.getLastPos()->getStartPos() == b.getLastPos()->getStartPos();
}

inline bool sameBookmarks(CRFileHistRecord &a, CRFileHistRecord &b)
{
    const auto &left = a.getBookmarks();
    const auto &right = b.getBookmarks();
    if (left.length() != right.length())
        return false;
    for (int i = 0; i < left.length(); ++i)
        if (!sameBookmark(*left[i], *right[i]))
            return false;
    return true;
}

using Bookmarks = LVPtrVector<CRBookmark>;

inline std::vector<int> matchBookmarks(const Bookmarks &base, const Bookmarks &side,
                                       std::vector<bool> &unused)
{
    // Match exact copies first, so repeated bookmarks at the same location
    // retain their own notes and can be removed individually.
    std::vector<int> matches(base.length(), -1);
    for (bool exact : {true, false}) {
        for (int i = 0; i < base.length(); ++i) {
            if (matches[i] >= 0)
                continue;
            for (int j = 0; j < side.length(); ++j) {
                if (unused[j] && (exact ? sameBookmark(*base[i], *side[j]) : sameSlot(*base[i], *side[j]))) {
                    matches[i] = j;
                    unused[j] = false;
                    break;
                }
            }
        }
    }
    return matches;
}

inline bool mergeBookmarks(const Bookmarks &base, const Bookmarks &local, Bookmarks &latest)
{
    std::vector<bool> newLocal(local.length(), true), newLatest(latest.length(), true);
    const auto localMatch = matchBookmarks(base, local, newLocal);
    const auto latestMatch = matchBookmarks(base, latest, newLatest);
    std::vector<bool> remove(latest.length(), false);
    bool changed = false;
    for (int i = 0; i < base.length(); ++i) {
        const int from = localMatch[i], to = latestMatch[i];
        if (to < 0)
            continue; // An edit to a previously known bookmark cannot undo a deletion.
        if (from < 0) {
            remove[to] = true;
            changed = true;
        } else if (!sameBookmark(*base[i], *local[from]) && !sameBookmark(*latest[to], *local[from])) {
            if (sameBookmarkData(*base[i], *local[from])) {
                // Filling recovery text can race with a user edit to the note.
                changed = fillBookmarkContext(*latest[to], *local[from]) || changed;
            } else {
                auto *updated = new CRBookmark(*local[from]);
                fillBookmarkContext(*updated, *latest[to]);
                latest.set(to, updated);
                changed = true;
            }
        }
    }
    for (int i = 0; i < local.length(); ++i) {
        if (!newLocal[i])
            continue;
        int j = 0;
        while (j < static_cast<int>(newLatest.size()) &&
               (!newLatest[j] || !(numberedBookmark(*local[i]) ? sameSlot(*local[i], *latest[j])
                                                               : sameBookmark(*local[i], *latest[j]))))
            ++j;
        if (j == static_cast<int>(newLatest.size())) {
            latest.add(new CRBookmark(*local[i]));
            changed = true;
        } else {
            newLatest[j] = false;
            if (!sameBookmark(*local[i], *latest[j])) {
                latest.set(j, new CRBookmark(*local[i]));
                changed = true;
            }
        }
    }
    for (int i = static_cast<int>(remove.size()) - 1; i >= 0; --i)
        if (remove[i])
            latest.erase(i, 1);
    return changed;
}

inline bool sameMetadata(CRFileHistRecord &a, CRFileHistRecord &b)
{
    return a.getFilePathName() == b.getFilePathName() && a.getFingerprint() == b.getFingerprint() &&
           a.getTitle() == b.getTitle() && a.getAuthor() == b.getAuthor() && a.getSeries() == b.getSeries();
}

inline void mergeMetadata(CRFileHistRecord *base, CRFileHistRecord &local, CRFileHistRecord &latest)
{
    if (!base || local.getFilePathName() != base->getFilePathName()) {
        latest.setFileName(local.getFileName());
        latest.setFilePath(local.getFilePath());
    }
    if (!local.getFingerprint().empty() && (!base || local.getFingerprint() != base->getFingerprint()))
        latest.setFingerprint(local.getFingerprint());
    if (!base || local.getTitle() != base->getTitle())
        latest.setTitle(local.getTitle());
    if (!base || local.getAuthor() != base->getAuthor())
        latest.setAuthor(local.getAuthor());
    if (!base || local.getSeries() != base->getSeries())
        latest.setSeries(local.getSeries());
}

inline bool merge(CRFileHist &base, CRFileHist &local, CRFileHist &latest, bool &changed)
{
    const BookIndex baseline(base), session(local);
    const auto &beforeBooks = base.getRecords();
    const auto &localBooks = local.getRecords();
    auto &diskBooks = latest.getRecords();
    for (int i = 0; i < beforeBooks.length(); ++i) {
        auto &before = *beforeBooks[i];
        if (session.find(before))
            continue;
        auto *removed = latest.getRecord(before.getFilePathName(), before.getFileSize(), before.getFingerprint());
        if (removed) {
            diskBooks.erase(diskBooks.indexOf(removed), 1);
            changed = true;
        }
    }
    // Applying oldest first keeps the session's most recently opened book first
    // without disturbing the order of records it did not touch.
    for (int i = localBooks.length() - 1; i >= 0; --i) {
        auto &book = *localBooks[i];
        auto *before = baseline.find(book);
        const bool positionChanged = !before || !samePosition(*before, book);
        const bool bookmarksChanged = !before || !sameBookmarks(*before, book);
        const bool contextAdded = !book.getLastPos()->getStartContext().empty() &&
                                  (!before || before->getLastPos()->getStartContext().empty());
        const bool versionChanged = before && before->getDOMversion() != book.getDOMversion();
        const bool metadataChanged = !before || !sameMetadata(*before, book);
        const bool opened = i == 0 && before && before != beforeBooks[0];
        if (!positionChanged && !contextAdded && !bookmarksChanged && !versionChanged && !metadataChanged && !opened)
            continue;
        auto *disk = latest.getRecord(book.getFilePathName(), book.getFileSize(), book.getFingerprint());
        if (!disk) {
            if (!before) {
                diskBooks.insert(0, new CRFileHistRecord(book));
                changed = true;
            }
            continue; // A book explicitly removed by a different session stays removed.
        }

        bool updated = false;
        if (versionChanged || disk->getDOMversion() != book.getDOMversion()) {
            // A migration changes the coordinate system for all anchors.
            // Publish it only if the disk still has the anchors it migrated.
            if (positionChanged || bookmarksChanged || versionChanged) {
                if (!before || disk->getDOMversion() != before->getDOMversion() ||
                        !samePosition(*before, *disk) || !sameBookmarks(*before, *disk))
                    return false;
                Bookmarks converted(book.getBookmarks());
                disk->getBookmarks().swap(converted);
                disk->setLastPos(book.getLastPos());
                disk->setDOMversion(book.getDOMversion());
                updated = true;
            }
        } else {
            if (positionChanged && !samePosition(*disk, book)) {
                disk->setLastPos(book.getLastPos()); // Last committed move wins.
                updated = true;
            }
            if (contextAdded && samePosition(*disk, book) && disk->getLastPos()->getStartContext().empty()) {
                disk->getLastPos()->setStartContext(book.getLastPos()->getStartContext());
                updated = true;
            }
            if (bookmarksChanged) {
                const Bookmarks empty;
                updated = mergeBookmarks(before ? before->getBookmarks() : empty,
                                         book.getBookmarks(), disk->getBookmarks()) || updated;
            }
        }
        if (metadataChanged) {
            mergeMetadata(before, book, *disk);
            updated = true;
        }
        if (updated || opened) {
            if (book.getLastTime() > disk->getLastTime())
                disk->setLastTime(book.getLastTime());
            diskBooks.move(diskBooks.indexOf(disk), 0);
            changed = true;
        }
    }
    return true;
}

} // namespace historymerge

#endif
