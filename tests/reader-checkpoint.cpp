#include "crengine.h"
#include "../cr3gui/src/readingstate.h"
#include "../cr3gui/src/readerbackup.h"
#include "../cr3gui/src/readingpresets.h"
#include "../cr3gui/src/dictionary_sources.h"
#include "../cr3gui/src/pbcheckpoint.h"
#include "../cr3gui/src/settings.h"
#include "testutil.h"
#include <string>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>
lString32 pbSkinFileName, openedCacheFile, currentCacheDir;
DECL_DEF_CR_FONT_SIZES;
static void configureFontSizes(LVDocView &view) {
    LVArray<int> sizes(cr_font_sizes, sizeof(cr_font_sizes) / sizeof(int));
    view.setFontSizes(sizes, true);
}

static lString8 contents(lString32 path) {
    LVStreamRef input = LVOpenFileStream(path.c_str(), LVOM_READ);
    if (input.isNull()) return lString8();
    lString8 result;
    for (lvsize_t i = 0; i < input->GetSize(); ++i) {
        char ch; input->Read(&ch, 1, NULL); result.append(1, ch);
    }
    return result;
}

static LVStreamRef historyTestBook(const char *title)
{
    lString8 text("<FictionBook><description><title-info><book-title>");
    text << title << "</book-title></title-info></description><body><section>";
    for (int i = 0; i < 160; ++i)
        text << "<p>Paragraph " << i << " in the shared history regression test.</p>";
    text << "</section></body></FictionBook>";
    return LVCreateStringStream(text);
}

static bool openHistoryTestBook(LVDocView &view, const char *book, int page)
{
    view.Resize(600, 800);
    configureFontSizes(view);
    view.setDefaultFontFace(lString8("DejaVu Sans"));
    lString32 path(book);
    path << U".fb2";
    return view.LoadDocument(historyTestBook(book), path.c_str()) && view.goToPage(page);
}

static CRFileHistRecord *historyTestRecord(LVDocView &view, const char *book)
{
    lString32 path(book);
    path << U".fb2";
    return view.getHistory()->getRecord(path, historyTestBook(book)->GetSize());
}

class HistoryChild {
    pid_t _pid = -1;
    int _channel = -1;
public:
    bool start(const lString32 &path, const char *book, int page, int shortcut, bool edit)
    {
        int channels[2];
        if (socketpair(AF_UNIX, SOCK_STREAM, 0, channels) != 0)
            return false;
        _pid = fork();
        if (_pid == 0) {
            close(channels[0]);
            LVDocView view(8, true);
            CRReadingStateWriter writer;
            writer.loadHistory(view, path);
            if (!openHistoryTestBook(view, book, page) || !view.saveCurrentPageShortcutBookmark(shortcut))
                _exit(1);
            if (edit && !view.saveCurrentPageShortcutBookmark(3))
                _exit(1);
            if (write(channels[1], "r", 1) != 1)
                _exit(1);
            char command;
            while (read(channels[1], &command, 1) == 1 && command == 's') {
                if (!writer.saveHistory(view, path) || write(channels[1], "r", 1) != 1)
                    _exit(1);
            }
            _exit(0);
        }
        close(channels[1]);
        _channel = channels[0];
        char reply;
        return _pid > 0 && read(_channel, &reply, 1) == 1 && reply == 'r';
    }

    bool requestSave()
    {
        return send(_channel, "s", 1, MSG_NOSIGNAL) == 1;
    }

    bool waitForSave()
    {
        char reply;
        return read(_channel, &reply, 1) == 1 && reply == 'r';
    }

    bool save() { return requestSave() && waitForSave(); }

    ~HistoryChild()
    {
        if (_channel >= 0)
            close(_channel);
        if (_pid > 0)
            waitpid(_pid, nullptr, 0);
    }
};

static int checkSharedHistory(const char *scratch)
{
    auto directory = std::string(scratch) + "/shared-history-XXXXXX";
    CHECK(mkdtemp(&directory[0]));
    const lString32 history = Utf8ToUnicode(directory.c_str()) + U"/history.xml";
    {
        HistoryChild other;
        CHECK(other.start(history, "Beta", 4, 2, false));
        LVDocView local(8, true);
        CRReadingStateWriter writer;
        CHECK(!writer.loadHistory(local, history));
        CHECK(openHistoryTestBook(local, "Alpha", 2));
        CHECK(local.saveCurrentPageShortcutBookmark(1));
        const auto anchor = local.getBookmark().toString();
        CHECK(writer.saveHistory(local, history));
        CHECK(other.save());

        LVDocView reopened(8, true);
        CRReadingStateWriter reader;
        CHECK(reader.loadHistory(reopened, history));
        auto *alpha = historyTestRecord(reopened, "Alpha");
        auto *beta = historyTestRecord(reopened, "Beta");
        CHECK(alpha && beta);
        CHECK(alpha->getLastPos()->getStartPos() == anchor && alpha->getShortcutBookmark(1));
        CHECK(beta->getShortcutBookmark(2) &&
              beta->getLastPos()->getStartPos() == beta->getShortcutBookmark(2)->getStartPos());
    }

    {
        HistoryChild other;
        CHECK(other.start(history, "Alpha", 6, 1, true));
        LVDocView local(8, true);
        CRReadingStateWriter writer;
        CHECK(writer.loadHistory(local, history) && openHistoryTestBook(local, "Alpha", 5));
        auto *alpha = local.getCurrentFileHistRecord();
        CHECK(alpha && alpha->getShortcutBookmark(1));
        CHECK(local.removeBookmark(alpha->getShortcutBookmark(1)));
        CHECK(local.saveCurrentPageShortcutBookmark(4));
        CHECK(writer.saveHistory(local, history));
        CHECK(other.save());
        CHECK(writer.saveHistory(local, history)); // An unchanged checkpoint is stale.

        LVDocView reopened(8, true);
        CRReadingStateWriter reader;
        CHECK(reader.loadHistory(reopened, history));
        alpha = historyTestRecord(reopened, "Alpha");
        CHECK(alpha && !alpha->getShortcutBookmark(1));
        CHECK(alpha->getShortcutBookmark(3) && alpha->getShortcutBookmark(4));
        CHECK(alpha->getLastPos()->getStartPos() == alpha->getShortcutBookmark(3)->getStartPos());
        CHECK(openHistoryTestBook(reopened, "Alpha", 0));
        reopened.restorePosition();
        CHECK(reopened.getCurPage() == 6);
    }

    {
        HistoryChild other;
        CHECK(other.start(history, "Beta", 7, 2, false));
        LVDocView local(8, true);
        CRReadingStateWriter writer;
        CHECK(writer.loadHistory(local, history) && openHistoryTestBook(local, "Alpha", 3));
        CHECK(local.saveCurrentPageShortcutBookmark(4));
        CHECK(other.requestSave());
        CHECK(writer.saveHistory(local, history));
        CHECK(other.waitForSave());

        LVDocView reopened(8, true);
        CRReadingStateWriter reader;
        CHECK(reader.loadHistory(reopened, history));
        auto *alpha = historyTestRecord(reopened, "Alpha");
        auto *beta = historyTestRecord(reopened, "Beta");
        CHECK(alpha && beta && !alpha->getShortcutBookmark(1));
        CHECK(alpha->getShortcutBookmark(3) && alpha->getShortcutBookmark(4));
        CHECK(beta->getShortcutBookmark(2));
        CHECK(alpha->getLastPos()->getStartPos() == alpha->getShortcutBookmark(4)->getStartPos());
        CHECK(beta->getLastPos()->getStartPos() == beta->getShortcutBookmark(2)->getStartPos());
    }
    puts("PASS: independent reader processes merge different books and same-book changes; stale saves and edits leave bookmarks deleted");
    return 0;
}

#ifdef POCKETBOOK_FW6
static int checkProgressImport(const lString32 &directory, const readerbackup::Paths &source,
                               LVDocView &sourceView, CRReadingStateWriter &sourceWriter,
                               const lString8 &text, const lString32 &backupPosition,
                               const lString32 &backupBookmark)
{
    using progressimport::Result;
    const auto second = [] { return historyTestBook("An unlinked book"); };
    CHECK(sourceView.LoadDocument(second(), U"other-pocketbook.fb2") && sourceView.goToPage(3));
    CHECK(sourceView.saveCurrentPageShortcutBookmark(1));
    const auto secondAnchor = sourceView.getBookmark().toString();
    auto *legacy = new CRFileHistRecord();
    legacy->setFileName(U"legacy-no-fingerprint.fb2");
    sourceView.getHistory()->getRecords().add(legacy);
    CHECK(sourceWriter.saveHistory(sourceView, source[readerbackup::History]));

    const auto file = directory + U"/progress-import.cr3backup";
    readerbackup::Bundle backup, reopenedBackup;
    CHECK(backup.capture(source) && backup.save(file) && reopenedBackup.load(file));
    progressimport::Plan plan;
    CHECK(plan.load(reopenedBackup));

    const auto target = directory + U"/progress-target/";
    const auto history = target + U"history.xml";
    const lString32 otherFiles[] = {target + U"cr3.ini", target + U"presets.ini",
                                   target + U"dictionary-sources.ini"};
    const lString8 settings[] = {lString8(PROP_FONT_FACE "=DejaVu Sans\n" PROP_FONT_SIZE "=40\nlocal.only=1\n"),
                                lString8("preset.local.name=Local\n"), lString8("0=Local\n")};
    for (int i = 0; i < 3; ++i)
        CHECK(LVWriteFileAtomic(otherFiles[i], LVCreateStringStream(settings[i]), false));

    LVDocView local(8);
    local.Resize(600, 800);
    local.setDefaultFontFace(lString8("DejaVu Sans"));
    configureFontSizes(local);
    CRReadingStateWriter writer;
    auto prefs = LVCreatePropsContainer();
    CHECK(writer.loadSettings(otherFiles[0], prefs));
    local.propsUpdateDefaults(prefs);
    local.propsApply(prefs);
    CHECK(local.LoadDocument(LVCreateStringStream(text), U"renamed-on-this-device.fb2"));
    CHECK(local.goToPage(1) && local.saveCurrentPageShortcutBookmark(1));
    const auto localBookmark = local.getBookmark().toString();
    CHECK(local.goToPage(2));
    const auto localPosition = local.getBookmark().toString();
    CHECK(writer.saveHistory(local, history));
    const auto beforePreview = contents(history);

    CHECK(writer.reviewProgressImport(history, plan));
    const auto &preview = plan.preview();
    CHECK(preview.books == 2 && preview.unlinked == 1 && preview.bookmarks == 2 && preview.skipped == 1);
    CHECK(preview.conflicts.size() == 1);
    CHECK(preview.conflicts[0].path == U"renamed-on-this-device.fb2");
    auto conflict = preview.conflicts[0];
    CHECK(conflict.local.getStartPos() == localPosition && conflict.backup.getStartPos() == backupPosition);
    CHECK(contents(history) == beforePreview && local.getCurPage() == 2);

    plan.choose(0, false);
    CHECK(writer.importProgress(local, history, plan) == Result::Applied);
    CHECK(local.getCurPage() == 2 && local.getBookmark().toString() == localPosition);
    auto *current = local.getCurrentFileHistRecord();
    CHECK(current && current->getFilePathName() == U"renamed-on-this-device.fb2");
    CHECK(current->getBookmarks().length() == 2);
    CHECK(current->getShortcutBookmark(1)->getStartPos() == localBookmark);
    CHECK(current->getShortcutBookmark(2)->getStartPos() == backupBookmark);
    const auto &records = local.getHistory()->getRecords();
    CHECK(records.length() == 2 && records[1]->getFileName().empty());

    CHECK(writer.reviewProgressImport(history, plan));
    CHECK(plan.preview().conflicts.size() == 1 && plan.preview().bookmarks == 0);
    const auto afterFirstImport = contents(history);
    CHECK(writer.importProgress(local, history, plan) == Result::NoChanges);
    CHECK(contents(history) == afterFirstImport);

    plan.choose(0, true);
    CHECK(local.goToPage(3) && writer.saveHistory(local, history));
    const auto changedDuringReview = contents(history);
    CHECK(writer.importProgress(local, history, plan) == Result::ReviewAgain);
    CHECK(contents(history) == changedDuringReview && local.getCurPage() == 3);

    CHECK(writer.reviewProgressImport(history, plan) && plan.preview().conflicts.size() == 1);
    plan.choose(0, true);
    CHECK(writer.importProgress(local, history, plan) == Result::Applied);
    auto imported = local.getDocument()->createXPointer(backupPosition);
    CHECK(!imported.isNull() && local.getCurPage() == local.getBookmarkPage(imported));
    const auto afterChoosingBackup = contents(history);
    CHECK(writer.saveHistory(local, history) && contents(history) == afterChoosingBackup);
    CRFileHist persisted;
    CHECK(persisted.loadFromStream(LVOpenFileStream(history.c_str(), LVOM_READ)));
    auto *persistedBook = persisted.getRecord(U"renamed-on-this-device.fb2", LVCreateStringStream(text)->GetSize());
    CHECK(persistedBook && persistedBook->getLastPos()->getStartPos() == backupPosition);
    CHECK(writer.reviewProgressImport(history, plan));
    CHECK(plan.preview().books == 0 && plan.preview().bookmarks == 0 && plan.preview().conflicts.empty());
    CHECK(writer.importProgress(local, history, plan) == Result::NoChanges);
    for (int i = 0; i < 3; ++i)
        CHECK(contents(otherFiles[i]) == settings[i]);

    LVDocView reopened(8);
    reopened.Resize(600, 800);
    configureFontSizes(reopened);
    reopened.propsApply(prefs);
    CRReadingStateWriter next;
    CHECK(next.loadHistory(reopened, history));
    CHECK(reopened.LoadDocument(second(), U"new-local-name.fb2"));
    reopened.restorePosition();
    const auto unlinkedAnchor = reopened.getDocument()->createXPointer(secondAnchor);
    CHECK(!unlinkedAnchor.isNull() && reopened.getCurPage() == reopened.getBookmarkPage(unlinkedAnchor));
    auto *linked = reopened.getCurrentFileHistRecord();
    CHECK(linked && linked->getFilePathName() == U"new-local-name.fb2" && linked->getBookmarks().length() == 1);
    CHECK(next.saveHistory(reopened, history) && next.reviewProgressImport(history, plan));
    CHECK(plan.preview().books == 0 && plan.preview().bookmarks == 0);

    puts("PASS: progress import matches renamed and unlinked books, previews and applies either position, rejects stale choices, preserves local data and deduplicates repeat imports");
    return 0;
}
#endif

static int checkPortableBackup(const lString32 &directory)
{
    const auto paths = [&](const char *name) -> readerbackup::Paths {
        const lString32 base = directory + lString32(name);
        return {{base + U"/history.xml", base + U"/cr3.ini",
                 base + U"/presets.ini", base + U"/dictionary-sources.ini"}};
    };
    const auto source = paths("/backup-source");
    const auto fresh = paths("/backup-fresh");
    for (const auto &path : fresh) {
        LVDeleteFile(path);
        LVDeleteFile(path + U".bak");
        CHECK(!LVFileExists(path));
    }

    lString8 text("<FictionBook><body><section>");
    for (int i = 0; i < 160; ++i)
        text << "<p>Saved paragraph " << i << ". Reading position and bookmarks travel with the backup.</p>";
    text << "</section></body></FictionBook>";
    const auto book = [&]() { return LVCreateStringStream(text); };
    LVDocView view(8);
    view.Resize(600, 800);
    view.setDefaultFontFace(lString8("DejaVu Sans"));
    configureFontSizes(view);
    auto prefs = LVCreatePropsContainer();
    prefs->setString(PROP_FONT_FACE, "DejaVu Sans");
    prefs->setInt(PROP_FONT_SIZE, 32);
    view.propsUpdateDefaults(prefs);
    view.propsApply(prefs);
    CHECK(view.LoadDocument(book(), U"portable.fb2") && view.goToPage(2));
    CHECK(view.saveCurrentPageShortcutBookmark(1));
    const auto bookmark = view.getBookmark().toString();
    CHECK(view.goToPage(4));
    view.getPageImage(0);
    const auto position = view.getBookmark().toString();
    CRReadingStateWriter writer;
    CHECK(writer.saveHistory(view, source[readerbackup::History]));
    CHECK(writer.saveSettings(view, prefs, source[readerbackup::Settings]));

    const readingpresets::Context context;
    readingpresets::Edit edit(source[readerbackup::Presets], context);
    CHECK(edit.savePreset(U"Evening", prefs));
    CHECK(readingpresets::save(source[readerbackup::Presets], edit.changes));
    DictionarySources dictionaries;
    const std::vector<lString32> installed = {U"Alpha", U"Beta"};
    dictionaries.refresh(installed);
    dictionaries.toggle(0);
    dictionaries.swap(0, 1);
    CHECK(dictionaries.save(source[readerbackup::Dictionaries]));

    const lString32 file = directory + U"/CoolReader-backup.cr3backup";
    const lString32 journal = directory + U"/backup-fresh/restore-pending.cr3backup";
    readerbackup::Bundle backup;
    CHECK(backup.capture(source) && backup.save(file));
    readerbackup::Bundle preview;
    CHECK(preview.load(file));
    const auto &summary = preview.summary();
    CHECK(summary.books == 1 && summary.bookmarks == 1 && summary.settings > 0 &&
          summary.presets == 1 && summary.dictionaries == 2);
    for (const auto &path : fresh) CHECK(!LVFileExists(path));
    CHECK(preview.save(journal));
    CHECK(readerbackup::restorePending(journal, fresh) == readerbackup::RestoreResult::Restored);
    CHECK(!LVFileExists(journal));

    LVDocView reopened(8);
    reopened.Resize(600, 800);
    reopened.setDefaultFontFace(lString8("DejaVu Sans"));
    configureFontSizes(reopened);
    CRReadingStateWriter freshWriter;
    auto loaded = LVCreatePropsContainer();
    CHECK(freshWriter.loadSettings(fresh[readerbackup::Settings], loaded));
    CHECK(loaded->getIntDef(PROP_FONT_SIZE) == 32);
    reopened.propsUpdateDefaults(loaded);
    reopened.propsApply(loaded);
    CHECK(freshWriter.loadHistory(reopened, fresh[readerbackup::History]));
    const auto sourceSize = book()->GetSize();
    auto *record = reopened.getHistory()->getRecord(U"portable.fb2", sourceSize);
    CHECK(record && record->getLastPos()->getStartPos() == position);
    CHECK(record->getShortcutBookmark(1) && record->getShortcutBookmark(1)->getStartPos() == bookmark);
    CHECK(reopened.LoadDocument(book(), U"portable.fb2"));
    reopened.restorePosition();
    reopened.getPageImage(0);
    CHECK(reopened.getCurPage() == 4 && reopened.getBookmark().toString() == position);
    auto presets = readingpresets::load(fresh[readerbackup::Presets]);
    CHECK(!presets.isNull() && readingpresets::Edit::names(presets) == std::vector<lString32>{U"Evening"});
    dictionaries.load(fresh[readerbackup::Dictionaries]);
    dictionaries.refresh(installed);
    CHECK(dictionaries.order(false) == (std::vector<int>{1, 0}));
    CHECK(dictionaries.order(true) == std::vector<int>{1});

    std::array<lString8, readerbackup::SectionCount> before;
    for (int i = 0; i < readerbackup::SectionCount; ++i) before[i] = contents(fresh[i]);
    std::string damaged;
    CHECK(readerbackup::read(LVOpenFileStream(file.c_str(), LVOM_READ), readerbackup::maxSize, damaged));
    damaged.back() ^= 1;
    CHECK(LVWriteFileAtomic(journal, readerbackup::view(damaged), false));
    CHECK(readerbackup::restorePending(journal, fresh) == readerbackup::RestoreResult::Invalid);
    for (int i = 0; i < readerbackup::SectionCount; ++i) {
        CHECK(contents(fresh[i]) == before[i]);
        CHECK(!LVFileExists(fresh[i] + U".bak"));
    }
    CHECK(LVDeleteFile(journal));

    // Interrupt a valid restore after its first section, then retry from the journal.
    const auto blocked = fresh[readerbackup::Settings] + U".blocked";
    LVDeleteFile(blocked);
    CHECK(LVWriteFileAtomic(blocked, LVCreateStringStream(lString8("not a directory")), false));
    auto interrupted = fresh;
    interrupted[readerbackup::Settings] = blocked + U"/cr3.ini";
    CHECK(preview.save(journal));
    CHECK(readerbackup::restorePending(journal, interrupted) == readerbackup::RestoreResult::WriteFailed);
    CHECK(LVFileExists(journal));
    CHECK(readerbackup::restorePending(journal, fresh) == readerbackup::RestoreResult::Restored);
    CHECK(!LVFileExists(journal) && LVDeleteFile(blocked));
    puts("PASS: portable backup preview, fresh-install restore, all four sections, corrupt backup rejection and resumable writes");
#ifdef POCKETBOOK_FW6
    return checkProgressImport(directory, source, view, writer, text, position, bookmark);
#else
    return 0;
#endif
}

static int run(const char *directory) {
    lString32Collection faces;
    fontMan->getFaceList(faces);
    lString32 alternative;
    for (int i = 0; i < faces.length(); ++i)
        if (faces[i] != lString32("DejaVu Sans")) alternative = faces[i];
    CHECK(!alternative.empty());
    lString32 settings = Utf8ToUnicode(directory) + "/checkpoint.ini";
    lString32 history = Utf8ToUnicode(directory) + "/checkpoint-history.xml";
    std::string xml = "<FictionBook><body><section>";
    for (int i = 0; i < 200; ++i) xml += "<p>Remember the current reading position and the selected font after sleep or task switching.</p>";
    xml += "</section></body></FictionBook>";
    auto book = [&]() { return LVCreateStringStream(lString8(xml.c_str())); };
    LVDocView view(8); view.Resize(600, 800);
    configureFontSizes(view);
    view.setDefaultFontFace(lString8("DejaVu Sans"));
    CRPropRef props = LVCreatePropsContainer();
    props->setString(PROP_FONT_FACE, "DejaVu Sans"); props->setInt(PROP_FONT_SIZE, 32);
    props->setString(PROP_FONT_WEIGHT_EMBOLDEN, "0.25");
    view.propsUpdateDefaults(props); view.propsApply(props);
    CHECK(view.LoadDocument(book(), U"checkpoint.fb2"));
    view.Render(); CHECK(view.getPageCount() > 4);
    view.goToPage(2); view.getPageImage(0);
    CRFileHistRecord bookmarks;
    ldomXPointer firstPosition = view.getBookmark();
    auto *annotation = new CRBookmark(firstPosition);
    annotation->setType(bmkt_comment);
    annotation->setShortcut(1);
    bookmarks.getBookmarks().add(annotation);
    CRBookmark *shortcut = bookmarks.setShortcutBookmark(1, firstPosition);
    CHECK(shortcut != annotation && bookmarks.getBookmarks().length() == 2);
    CHECK(annotation->getType() == bmkt_comment);
    LVRef<LVDrawBuf> previousImage = view.getPageImage(0)->getDrawBufRef();
    CRPropRef highlight = LVCreatePropsContainer();
    highlight->setColor(PROP_HIGHLIGHT_BOOKMARK_COLOR_CORRECTION, 0x223344);
    view.propsApply(highlight);
    CHECK(view.getPageImage(0)->getDrawBuf() != previousImage.get());
    CRReadingStateWriter writer;
    CHECK(writer.saveHistory(view, history)); CHECK(writer.saveSettings(view, props, settings));
    CRPropRef changes = LVCreatePropsContainer();
    changes->setString(PROP_FONT_FACE, alternative); changes->setInt(PROP_FONT_SIZE, 28);
    changes->setString(PROP_FONT_WEIGHT_EMBOLDEN, "1.25"); view.propsApply(changes);
    view.getPageImage(0); view.goToPage(3); view.getPageImage(0);
    lString32 position = view.getBookmark().toString();
    CHECK(bookmarks.setShortcutBookmark(1, view.getBookmark()) == shortcut);
    CHECK(shortcut->getStartPos() == position && bookmarks.getBookmarks().length() == 2);
    // The frontend's older copy must not overwrite engine-side font shortcuts.
    props->setString(PROP_FONT_FACE, "DejaVu Sans"); props->setInt(PROP_FONT_SIZE, 18);
    props->setString(PROP_FONT_WEIGHT_EMBOLDEN, "0");
    CHECK(writer.saveHistory(view, history)); CHECK(writer.saveSettings(view, props, settings));
    CHECK(props->getStringDef(PROP_FONT_FACE) == alternative);
    CHECK(props->getIntDef(PROP_FONT_SIZE) == 28 && props->getStringDef(PROP_FONT_WEIGHT_EMBOLDEN) == lString32("1.25"));
    {
        LVDocView reopened(8); reopened.Resize(600, 800);
        configureFontSizes(reopened);
        reopened.setDefaultFontFace(lString8("DejaVu Sans"));
        CRReadingStateWriter fresh;
        CRPropRef loaded = LVCreatePropsContainer(); loaded->setString("packaged.default", "preserved");
        CHECK(fresh.loadSettings(settings, loaded));
        CHECK(loaded->getStringDef("packaged.default") == lString32("preserved"));
        reopened.propsUpdateDefaults(loaded); reopened.propsApply(loaded);
        CHECK(fresh.loadHistory(reopened, history));
        CHECK(reopened.LoadDocument(book(), U"checkpoint.fb2"));
        reopened.restorePosition(); reopened.getPageImage(0);
        CHECK(reopened.getBookmark().toString() == position && reopened.getCurPage() == view.getCurPage());
        CHECK(loaded->getStringDef(PROP_FONT_FACE) == alternative);
    }
    // A blocked destination must remain retryable, then succeed once writable.
    lString32 blocked = Utf8ToUnicode(directory) + "/checkpoint-blocked";
    rmdir(UnicodeToUtf8(blocked).c_str());
    CHECK(LVWriteFileAtomic(blocked, LVCreateStringStream(lString8("not a directory")), false));
    CHECK(!writer.saveSettings(view, props, blocked + "/reader.ini"));
    CHECK(!writer.saveHistory(view, blocked + "/history.xml"));
    CHECK(LVDeleteFile(blocked) && LVCreateDirectory(blocked));
    CHECK(writer.saveSettings(view, props, blocked + "/reader.ini"));
    CHECK(writer.saveHistory(view, blocked + "/history.xml"));
    LVDeleteFile(blocked + "/reader.ini"); LVDeleteFile(blocked + "/history.xml");
    rmdir(UnicodeToUtf8(blocked).c_str());
    // Recover both files from backups without replacing the good backup with
    // the damaged primary when the first repaired file is written.
    lString8 savedSettingsBackup = contents(settings + ".bak");
    lString8 savedHistoryBackup = contents(history + ".bak");
    CHECK(!savedSettingsBackup.empty() && !savedHistoryBackup.empty());
    CHECK(LVWriteFileAtomic(settings, LVCreateStringStream(lString8("broken settings")), false));
    CHECK(LVWriteFileAtomic(history, LVCreateStringStream(
        lString8("<?xml version=\"1.0\"?><FictionBookMarks><file>")), false));
    CRReadingStateWriter recovery;
    CRPropRef recovered = LVCreatePropsContainer();
    CHECK(recovery.loadSettings(settings, recovered));
    CHECK(recovered->getStringDef(PROP_FONT_WEIGHT_EMBOLDEN) == lString32("0.25"));
    CHECK(recovery.loadHistory(view, history));
    CHECK(recovery.saveSettings(view, recovered, settings) && recovery.saveHistory(view, history));
    CHECK(contents(settings + ".bak") == savedSettingsBackup && contents(history + ".bak") == savedHistoryBackup);
    CRPropRef dpi = LVCreatePropsContainer();
    dpi->setInt(PROP_RENDER_DPI, 144); dpi->setInt(PROP_RENDER_SCALE_FONT_WITH_DPI, 1);
    view.propsApply(dpi); view.setFontSize(30);
    CRReadingStateWriter::syncFontSettings(view, props);
    CHECK(props->getIntDef(PROP_FONT_SIZE) == view.getRequestedFontSize());
    CHECK(view.getFontSize() != props->getIntDef(PROP_FONT_SIZE));

    PBCheckpointPolicy policy;
    policy.observe(&view, 0, 0); CHECK(policy.delay(0) == 1500);
    policy.saved(); CHECK(policy.delay(2000) == -1);
    policy.observe(&view, 0, 2000); CHECK(policy.delay(2000) == -1);
    policy.observe(&view, 1, 3000);
    for (int i = 1; i < 15; ++i) policy.observe(&view, i + 1, 3000 + i * 1000);
    CHECK(policy.delay(17500) == 500 && policy.delay(18000) == 1);
    policy.saved(); policy.observe(&view, 15, 20000, true);
    CHECK(policy.delay(20000) == 1500); // Failed settings writes also retry with no page change.
    puts("PASS: current-position checkpoints, actual font settings, reopened reader, failed-write retries, backup recovery and bounded save deferral");
    return 0;
}

int main(int argc, char **argv) {
    if (argc != 5) return 1;
    InitFontManager(lString8::empty_str);
    for (int i = 1; i <= 3; ++i) CHECK(fontMan->RegisterFont(lString8(argv[i])));
    int result = run(argv[4]);
    if (!result) result = checkPortableBackup(Utf8ToUnicode(argv[4]));
    if (!result) result = checkSharedHistory(argv[4]);
    ShutdownFontManager();
    return result;
}
