#include "crengine.h"
#include "lvdocview.h"
#include "lvrend.h"
#include "lvstreamfragment.h"
#include "testutil.h"
#include <string>
lString32 pbSkinFileName, openedCacheFile, currentCacheDir;
// Fail exactly when the migrated history has been staged and the loader
// rewinds to parse the modern DOM, rather than failing a parser's normal seeks.
class FailModernRewind : public LVStreamFragment {
    CRFileHistRecord *record;
public:
    FailModernRewind(LVStreamRef source, CRFileHistRecord *rec)
        : LVStreamFragment(source, 0, source->GetSize()), record(rec) {}
    lverror_t Seek(lvoffset_t offset, lvseek_origin_t origin, lvpos_t *position) {
        if (record->getDOMversion() == gDOMVersionCurrent) return LVERR_FAIL;
        return LVStreamFragment::Seek(offset, origin, position);
    }
};
static int run(const char *font, const char *file, const char *zip) {
    CHECK(fontMan->RegisterFont(lString8(font)));
    lString32 path = Utf8ToUnicode(file);
    LVStreamRef source = LVOpenFileStream(file, LVOM_READ);
    CHECK(!source.isNull());
    LVDocView old(8);
    old.setDefaultFontFace(lString8("DejaVu Sans"));
    old.Resize(1072, 1448);
    CRPropRef prefs = LVCreatePropsContainer();
    prefs->setInt(PROP_REQUESTED_DOM_VERSION, 20171225);
    prefs->setInt(PROP_RENDER_BLOCK_RENDERING_FLAGS, BLOCK_RENDERING_FLAGS_LEGACY);
    old.propsApply(prefs);
    CHECK(old.LoadDocument(file));
    old.Render();
    ldomNode *paragraph = old.getDocument()->nodeFromXPath(U"/FictionBook/body/section/p[2]");
    CHECK(paragraph && paragraph->getChildCount() > 0);
    ldomXPointer saved(paragraph->getChildNode(0), 5);
    lString32 original = saved.toString();
    CHECK(!original.empty());
    for (int mode = 0; mode < 3; ++mode) {
        lString32 content = mode == 2 ? Utf8ToUnicode(zip) + U"@/migration.fb2" : path;
        for (int count = 0; count <= 2; ++count) {
            LVDocView view(8);
            view.setDefaultFontFace(lString8("DejaVu Sans"));
            view.Resize(1072, 1448);
            CRFileHistRecord *record = view.getHistory()->savePosition(content, source->GetSize(), U"Test", U"", U"", saved);
            record->setDOMversion(20171225);
            for (int i = 0; i < count; ++i) {
                CRBookmark *bmk = new CRBookmark(saved);
                bmk->setType(i == 0 ? bmkt_pos : bmkt_comment);
                if (i == 1) bmk->setEndPos(original);
                bmk->setCommentText(U"Preserve annotation");
                record->getBookmarks().add(bmk);
            }
            if (mode == 0) {
                source->SetPos(0);
                CHECK(view.LoadDocument(source, content.c_str()));
            } else CHECK(view.LoadDocument(content.c_str()));
            view.restorePosition();
            view.Render();
            CHECK(record->getDOMversion() == gDOMVersionCurrent);
            CHECK(view.getDocument()->getDOMVersionRequested() == gDOMVersionCurrent);
            CHECK(view.propsGetCurrent()->getIntDef(PROP_REQUESTED_DOM_VERSION, gDOMVersionCurrent) == gDOMVersionCurrent);
            CHECK(record->getBookmarks().length() == count);
            for (int i = -1; i < count; ++i) {
                CRBookmark *bmk = i < 0 ? record->getLastPos() : record->getBookmarks()[i];
                ldomXPointer ptr = view.getDocument()->createXPointer(bmk->getStartPos());
                CHECK(!ptr.isNull() && ptr.getNode()->isText());

                CHECK(ptr.getNode()->getText() == saved.getNode()->getText());
                CHECK(ptr.getOffset() == saved.getOffset());
                if (i == 1) CHECK(bmk->getEndPos() == bmk->getStartPos());
                if (i >= 0) CHECK(bmk->getCommentText() == lString32(U"Preserve annotation"));
            }
            CHECK(!view.getBookmark().isNull());
            // Persist migrated pointers and reopen with no conversion needed.
            LVStreamRef history = LVCreateMemoryStream(NULL, 0, false, LVOM_WRITE);
            CHECK(view.getHistory()->saveToStream(history.get()));
            history->SetPos(0);
            LVDocView reopened(8);
            reopened.setDefaultFontFace(lString8("DejaVu Sans"));
            reopened.Resize(1072, 1448);
            CHECK(reopened.getHistory()->loadFromStream(history));
            source->SetPos(0);
            CHECK(reopened.LoadDocument(source, content.c_str()));
            CRFileHistRecord *again = reopened.getHistory()->getRecord(content, source->GetSize());
            CHECK(again && again->getDOMversion() == gDOMVersionCurrent);
            ldomXPointer resumed = reopened.getDocument()->createXPointer(again->getLastPos()->getStartPos());
            CHECK(!resumed.isNull() && resumed.getNode()->getText() == saved.getNode()->getText());
            CHECK(resumed.getOffset() == 5);
        }
    }
    // Metadata-only scans must not migrate history. Failed reloads must roll
    // history back and restore both DOM and rendering preferences.
    for (int failure = 0; failure < 2; ++failure) {
        LVDocView view(8);
        view.setDefaultFontFace(lString8("DejaVu Sans"));
        CRFileHistRecord *rec = view.getHistory()->savePosition(path, source->GetSize(), U"Test", U"", U"", saved);
        rec->setDOMversion(20171225);
        int flags = view.propsGetCurrent()->getIntDef(PROP_RENDER_BLOCK_RENDERING_FLAGS, BLOCK_RENDERING_FLAGS_DEFAULT);
        source->SetPos(0);
        if (failure) {
            LVStreamRef broken(new FailModernRewind(source, rec));
            CHECK(!view.LoadDocument(broken, path.c_str()));
        } else CHECK(view.LoadDocument(source, path.c_str(), true));
        CHECK(rec->getDOMversion() == 20171225);
        CHECK(rec->getLastPos()->getStartPos() == original);
        CHECK(view.propsGetCurrent()->getIntDef(PROP_REQUESTED_DOM_VERSION, gDOMVersionCurrent) == gDOMVersionCurrent);
        CHECK(view.propsGetCurrent()->getIntDef(PROP_RENDER_BLOCK_RENDERING_FLAGS, BLOCK_RENDERING_FLAGS_DEFAULT) == flags);
    }
    // A broken annotation must leave every position and the version unchanged.
    CRFileHistRecord damaged;
    damaged.setDOMversion(20171225);
    damaged.getLastPos()->setStartPos(original);
    CRBookmark *bad = new CRBookmark();
    bad->setStartPos(U"/missing/node.999");
    damaged.getBookmarks().add(bad);
    CHECK(!damaged.convertBookmarks(old.getDocument(), gDOMVersionCurrent));
    CHECK(damaged.getDOMversion() == 20171225);
    CHECK(damaged.getLastPos()->getStartPos() == original);
    CHECK(bad->getStartPos() == lString32(U"/missing/node.999"));
    CHECK(old.getDocument()->getDOMVersionRequested() == 20171225);
    puts("PASS: saved position and 0/1/2 bookmarks migrate across stream/file/ZIP loads and reopening; invalid pointers preserve history");
    return 0;
}
static int checkBookMoves(const lString32 &directory, const lString32 &extension)
{
    const lString32 first = directory + U"/first/Book" + extension;
    const lString32 second = directory + U"/second/Book" + extension;
    const lString32 renamed = directory + U"/first/Renamed" + extension;
    const lString32 moved = directory + U"/moved/Renamed" + extension;
    const auto firstFile = LVOpenFileStream(first.c_str(), LVOM_READ);
    const auto secondFile = LVOpenFileStream(second.c_str(), LVOM_READ);
    CHECK(!firstFile.isNull() && !secondFile.isNull() && firstFile->GetSize() == secondFile->GetSize());

    LVStreamRef history = LVCreateMemoryStream(NULL, 0, false, LVOM_WRITE);
    lString32 firstAnchor, secondAnchor, firstBookmark, secondBookmark;
    const auto setup = [](LVDocView &view) {
        view.setDefaultFontFace(lString8("DejaVu Sans"));
        view.Resize(600, 800);
    };
    const auto recordPlace = [](LVDocView &view, int page, int shortcut,
                                lString32 &anchor, lString32 &bookmark) {
        if (!view.goToPage(page - 1))
            return false;
        auto *record = view.getCurrentFileHistRecord();
        if (!record || record->getFingerprint().empty())
            return false;
        auto *mark = record->setShortcutBookmark(shortcut, view.getBookmark());
        if (!mark || !view.goToPage(page))
            return false;
        bookmark = mark->getStartPos();
        anchor = view.getBookmark().toString();
        view.savePosition();
        return !anchor.empty() && !bookmark.empty() && anchor != bookmark;
    };

    {
        LVDocView view(8);
        setup(view);
        CHECK(view.LoadDocument(first.c_str()));
        CHECK(recordPlace(view, 2, 1, firstAnchor, firstBookmark));
        CHECK(view.LoadDocument(second.c_str()));
        view.restorePosition();
        CHECK(view.getCurPage() == 0);
        CHECK(recordPlace(view, 4, 2, secondAnchor, secondBookmark));
        CHECK(view.getHistory()->getRecords().length() == 2);
        CHECK(view.getHistory()->saveToStream(history.get()));
    }

    const auto checkPlace = [&](const lString32 &path, int page, int shortcut,
                                const lString32 &anchor, const lString32 &bookmark) {
        LVDocView view(8);
        setup(view);
        CHECK(history->SetPos(0) == LVERR_OK);
        CHECK(view.getHistory()->loadFromStream(history));
        CHECK(view.LoadDocument(path.c_str()));
        view.restorePosition();
        CHECK(view.getCurPage() == page && view.getBookmark().toString() == anchor);
        auto &records = view.getHistory()->getRecords();
        CHECK(records.length() == 2 && records[0]->getFilePathName() == path);
        auto *mark = records[0]->getShortcutBookmark(shortcut);
        CHECK(mark && mark->getStartPos() == bookmark && records[0]->getBookmarks().length() == 1);
        CHECK(!view.getDocument()->createXPointer(mark->getStartPos()).isNull());
        LVStreamRef updated = LVCreateMemoryStream(NULL, 0, false, LVOM_WRITE);
        CHECK(view.getHistory()->saveToStream(updated.get()));
        history = updated;
        return 0;
    };

    CHECK(LVRenameFile(first, renamed));
    CHECK(checkPlace(renamed, 2, 1, firstAnchor, firstBookmark) == 0);
    CHECK(LVRenameFile(renamed, moved));
    CHECK(checkPlace(moved, 2, 1, firstAnchor, firstBookmark) == 0);
    CHECK(checkPlace(second, 4, 2, secondAnchor, secondBookmark) == 0);
    CHECK(checkPlace(moved, 2, 1, firstAnchor, firstBookmark) == 0);
    printf("PASS: %s rename and move preserve the exact place, bookmark and Recent Books path; same-name/same-size books stay separate\n",
           LCSTR(extension));
    return 0;
}

static int checkEditionRecovery(const lString32 &directory, const lString32 &extension)
{
    const auto path = directory + U"/editions/original" + extension;
    const auto previous = directory + U"/editions/previous" + extension;
    const auto revised = directory + U"/editions/revised" + extension;
    LVStreamRef history = LVCreateMemoryStream();
    lString32 oldPointer, oldFingerprint, oldContext;
    constexpr int offset = 14;
    const auto setup = [](LVDocView &view) {
        view.setDefaultFontFace(lString8("DejaVu Sans"));
        view.Resize(600, 800);
    };
    {
        LVDocView view(8);
        setup(view);
        CHECK(view.LoadDocument(path.c_str()));
        view.Render();
        ldomXPointer place, note, repeated, deleted;
        ldomXPointerEx text(ldomXPointer(view.getDocument()->getRootNode(), 0));
        while (text.nextVisibleText()) {
            const auto value = text.getNode()->getText();
            if (value.startsWith(U"The lantern"))
                place = ldomXPointer(text.getNode(), offset);
            if (value.startsWith(U"The note spans"))
                note = ldomXPointer(text.getNode(), 4);
            if (value.startsWith(U"This paragraph appears"))
                repeated = ldomXPointer(text.getNode(), 0);
            if (value.startsWith(U"This paragraph was removed"))
                deleted = ldomXPointer(text.getNode(), 0);
        }
        CHECK(!place.isNull() && !note.isNull() && !repeated.isNull() && !deleted.isNull());
        view.goToBookmark(place);
        auto *record = view.getCurrentFileHistRecord();
        oldFingerprint = record->getFingerprint();
        oldPointer = place.toString();
        oldContext = record->getLastPos()->getStartContext();
        CHECK(!oldContext.empty() && record->getLastPos()->getStartPos() == oldPointer);
        CHECK(view.saveCurrentPageShortcutBookmark(4));
        // A numbered bookmark on the same text also needs to survive.
        auto *shortcut = record->getShortcutBookmark(4);
        shortcut->setStartPos(oldPointer);
        shortcut->setStartContext(oldContext);
        ldomXRange range(note, ldomXPointer(note.getNode(), 34));
        CHECK(view.saveRangeBookmark(range, bmkt_comment, U"Keep this note"));
        for (auto pointer : {repeated, deleted}) {
            auto *bookmark = new CRBookmark(pointer);
            bookmark->setType(bmkt_pos);
            bookmark->setStartContext(CRBookmark::captureContext(pointer));
            record->getBookmarks().add(bookmark);
        }
        CHECK(view.getHistory()->saveToStream(history.get()));
    }
    CHECK(LVRenameFile(path, previous) && LVRenameFile(revised, path));
    lString32 recoveredPath;
    {
        LVDocView view(8);
        setup(view);
        CHECK(history->SetPos(0) == LVERR_OK && view.getHistory()->loadFromStream(history));
        CHECK(view.LoadDocument(path.c_str()));
        view.restorePosition();
        auto *original = view.previousEdition(true);
        CHECK(original && original->getFingerprint() == oldFingerprint);
        CHECK(original->getLastPos()->getStartContext() == oldContext);
        const auto initialPage = view.getCurPage();
        const auto preview = view.previewEditionRecovery();
        CHECK(view.getCurPage() == initialPage && view.getHistory()->getRecords().length() == 1);
        CHECK(preview.entries.size() == 5);
        CHECK(preview.entries[0].status == LVDocView::EditionMatch::Matched);
        CHECK(preview.entries[1].status == LVDocView::EditionMatch::Matched);
        CHECK(preview.entries[2].status == LVDocView::EditionMatch::Matched);
        CHECK(preview.entries[3].status == LVDocView::EditionMatch::Ambiguous);
        CHECK(preview.entries[4].status == LVDocView::EditionMatch::Missing);
        auto place = preview.entries[0].start;
        recoveredPath = place.toString();
        CHECK(place.getNode()->getText().startsWith(U"The lantern & reading anchor"));
        CHECK(place.getOffset() == offset && recoveredPath != oldPointer);
        const auto page = view.getBookmarkPage(place);
        CHECK(page > initialPage);
        CHECK(view.applyEditionRecovery(preview));
        CHECK(view.getCurPage() == page);
        auto *current = view.getCurrentFileHistRecord();
        CHECK(current != original && current->getFingerprint() != oldFingerprint);
        CHECK(current->getLastPos()->getStartPos() == recoveredPath);
        auto *shortcut = current->getShortcutBookmark(4);
        CHECK(shortcut && shortcut->getStartPos() == recoveredPath && current->getBookmarks().length() == 2);
        auto *note = current->getBookmarks()[1];
        CHECK(note->getCommentText() == U"Keep this note");
        auto noteStart = view.getDocument()->createXPointer(note->getStartPos());
        auto noteEnd = view.getDocument()->createXPointer(note->getEndPos());
        CHECK(noteStart.getNode() != noteEnd.getNode());
        ldomXRange restoredNote(noteStart, noteEnd);
        CHECK(restoredNote.getRangeText() == note->getPosText());
        CHECK(view.applyEditionRecovery(preview) && current->getBookmarks().length() == 2);
        CHECK(original->getLastPos()->getStartPos() == oldPointer &&
              original->getLastPos()->getStartContext() == oldContext &&
              original->getShortcutBookmark(4)->getStartPos() == oldPointer &&
              original->getBookmarks().length() == 4);
        LVStreamRef updated = LVCreateMemoryStream();
        CHECK(view.getHistory()->saveToStream(updated.get()));
        history = updated;
    }

    LVDocView reopened(8);
    setup(reopened);
    CHECK(history->SetPos(0) == LVERR_OK && reopened.getHistory()->loadFromStream(history));
    CHECK(reopened.LoadDocument(path.c_str()));
    reopened.restorePosition();
    CHECK(!reopened.previousEdition(true));
    CHECK(reopened.getCurrentFileHistRecord()->getLastPos()->getStartPos() == recoveredPath);
    CHECK(LVRenameFile(path, revised) && LVRenameFile(previous, path));
    CHECK(reopened.LoadDocument(path.c_str()));
    reopened.restorePosition();
    auto *original = reopened.getCurrentFileHistRecord();
    CHECK(original->getFingerprint() == oldFingerprint && original->getBookmarks().length() == 4);
    CHECK(original->getLastPos()->getStartPos() == oldPointer);
    printf("PASS: %s replacement previews shifted text offsets, ambiguous and missing bookmarks, and preserves both editions after restart\n",
           LCSTR(extension));
    return 0;
}

int main(int argc, char **argv) {
    if (argc != 5) return 1;
    InitFontManager(lString8::empty_str);
    int result = run(argv[1], argv[2], argv[3]);
    if (!result)
        result = checkBookMoves(Utf8ToUnicode(argv[4]), U".fb2");
    if (!result)
        result = checkBookMoves(Utf8ToUnicode(argv[4]), U".epub");
    if (!result)
        result = checkEditionRecovery(Utf8ToUnicode(argv[4]), U".fb2");
    if (!result)
        result = checkEditionRecovery(Utf8ToUnicode(argv[4]), U".epub");
    ShutdownFontManager();
    return result;
}
