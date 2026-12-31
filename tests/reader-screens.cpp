#include "../cr3gui/src/mainwnd.h"
#include "../cr3gui/src/bmkdlg.h"
#include "../cr3gui/src/recentdlg.h"
#include "../cr3gui/src/selnavig.h"
#include "../cr3gui/src/numedit.h"
#include "../cr3gui/src/scrkbd.h"
#include "../cr3gui/src/readingpresets.h"
#include "cri18n.h"
#include "testutil.h"
#include <inkview.h>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <csignal>
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>
#undef CHECK
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#x); exit(1); } } while (0)
static const char *model = "PB629";
static std::string citationExportMessage;
static int citationExportIcon;
static std::string bookSwitchMessage;
static int bookSwitchIcon;
extern "C" void Message(int icon, const char *, const char *text, int) {
    bookSwitchIcon = icon;
    bookSwitchMessage = text;
}
extern "C" void Dialog(int icon, const char *, const char *text, const char *, const char *, void (*)(int)) {
    citationExportIcon = icon;
    citationExportMessage = text;
}
extern "C" char *GetDeviceModel() { return const_cast<char *>(model); }
extern "C" char *GetSoftwareVersion() { return const_cast<char *>("U629.6.11.2020"); }
class Screen : public CRGUIScreenBase {
public:
    Screen(int w,int h) : CRGUIScreenBase(w,h,false) { _canvas=LVRef<LVDrawBuf>(createCanvas(w,h)); }
    LVDrawBuf *createCanvas(int w,int h) { return new LVGrayDrawBuf(w,h,8); }
    void update(const lvRect &,bool) {}
    bool isTouchSupported() { return true; }
};
static void preview(Screen &screen,const std::string &path) {
    auto b=screen.getCanvas(); FILE *f=fopen(path.c_str(),"wb");CHECK(f);
    fprintf(f,"P5\n%d %d\n255\n",b->GetWidth(),b->GetHeight());
    for(int y=0;y<b->GetHeight();++y) for(int x=0;x<b->GetWidth();++x) fputc(b->GetPixel(x,y),f);
    fclose(f);
}

static void tap(CRGUIWindowManager &wm, int x, int y) {
    CHECK(wm.onTouch(x, y, CRTOUCH_DOWN));
    wm.processPostedEvents();
    CHECK(wm.onTouch(x, y, CRTOUCH_UP));
    wm.processPostedEvents();
}

static lString8 readCitationExport(const lString32 &path) {
    LVStreamRef stream = LVOpenFileStream(path.c_str(), LVOM_READ);
    CHECK(!stream.isNull());
    lString8 content;
    content.append(stream->GetSize(), ' ');
    lvsize_t read = 0;
    CHECK(stream->Read(content.modify(), content.length(), &read) == LVERR_OK &&
          read == static_cast<lvsize_t>(content.length()));
    return content;
}

static void checkCitationExport(CRGUIWindowManager &wm, V3DocViewWin *reader, const char *scratch) {
    std::string temporary = std::string(scratch) + "/citations-test-XXXXXX";
    CHECK(mkdtemp(&temporary[0]) != nullptr);
    const lString32 directory = Utf8ToUnicode(temporary.c_str()) + U"/export";
    reader->setBookmarkDir(directory);
    auto openMenu = [&] {
        reader->showCitesMenu();
        auto *menu = dynamic_cast<CRCitesMenu *>(wm.getTopVisibleWindow());
        CHECK(menu && menu->isActionMenu());
        wm.update(true, true);
        CHECK(menu->getItems()[0]->getLabel() == lString32(_("Export citations")));
        return menu;
    };
    auto *menu = openMenu();
    CHECK(menu->onCommand(MCMD_SELECT_1, 0));
    CHECK(citationExportMessage == _("No citations to export."));
    CHECK(!LVDirectoryExists(directory));
    menu->closeMenu(0);

    LVDocView &view = *reader->getDocView();
    CRFileHistRecord *record = view.getCurrentFileHistRecord();
    CHECK(record);
    const auto location = view.getBookmark();
    CHECK(!location.isNull());
    auto *citation = new CRBookmark(location);
    citation->setType(bmkt_comment);
    citation->setTitleText(lString32(U"Глава #1"));
    citation->setPercent(4200);
    citation->setPosText(lString32(U"Цитата [1]\r\n\r\nقراءة"));
    citation->setCommentText(lString32(U"Моя заметка\n*Plain text*"));
    record->getBookmarks().add(citation);
    auto *correction = new CRBookmark(location);
    correction->setType(bmkt_correction);
    correction->setPosText(lString32(U"Correction quote"));
    correction->setCommentText(lString32(U"Correction note"));
    record->getBookmarks().add(correction);
    auto *shortcut = new CRBookmark(location);
    shortcut->setType(bmkt_pos);
    shortcut->setCommentText(lString32(U"Shortcut must stay out"));
    record->getBookmarks().add(shortcut);
    const int bookmarkCount = record->getBookmarks().length();
    const int page = view.getCurPage();

    menu = openMenu();
    lvRect client;
    CHECK(menu->getClientRect(client));
    tap(wm, client.left + client.width() / 2, client.top + menu->getMaxItemSize().y / 2);
    CHECK(wm.getTopVisibleWindow() == menu && citationExportIcon == ICON_INFORMATION);
    const std::string prefix = UnicodeToUtf8(directory + U"/").c_str();
    const size_t pathStart = citationExportMessage.find(prefix);
    CHECK(pathStart != std::string::npos);
    const lString32 path = Utf8ToUnicode(citationExportMessage.substr(pathStart).c_str());
    CHECK(path.endsWith(U".citations.md"));
    const lString8 saved = readCitationExport(path);
    CHECK(saved.startsWith("# Long title \\& \\<metadata\\> Привет\n\n"));
    CHECK(saved.pos(lString8("\n\n") + UnicodeToUtf8(view.getAuthors()) + "\n\n") >= 0);
    CHECK(saved.pos("## Глава \\#1 · 42%") >= 0);
    CHECK(saved.pos("> Цитата \\[1\\]\n> \n> قراءة\n\nМоя заметка\n\\*Plain text\\*") >= 0);
    CHECK(saved.pos("> Correction quote\n\nCorrection note") >= 0);
    CHECK(saved.pos("Shortcut must stay out") < 0);

    citation->setCommentText(lString32(U"Replacement note"));
    struct rlimit original, limited;
    struct sigaction ignore = {}, oldAction;
    ignore.sa_handler = SIG_IGN;
    sigemptyset(&ignore.sa_mask);
    CHECK(sigaction(SIGXFSZ, &ignore, &oldAction) == 0);
    CHECK(getrlimit(RLIMIT_FSIZE, &original) == 0);
    limited = original;
    limited.rlim_cur = 3;
    CHECK(setrlimit(RLIMIT_FSIZE, &limited) == 0);
    CHECK(menu->onCommand(MCMD_SELECT_1, 0));
    CHECK(setrlimit(RLIMIT_FSIZE, &original) == 0);
    CHECK(sigaction(SIGXFSZ, &oldAction, nullptr) == 0);
    CHECK(citationExportIcon == ICON_ERROR && citationExportMessage ==
          _("Could not save citations. Check free space and storage access."));
    CHECK(readCitationExport(path) == saved);
    CHECK(menu->onCommand(MCMD_SELECT_1, 0));
    CHECK(citationExportMessage.find(UnicodeToUtf8(path).c_str()) != std::string::npos);
    CHECK(readCitationExport(path).pos("Replacement note") >= 0);
    CHECK(view.getCurPage() == page && record->getBookmarks().length() == bookmarkCount);
    menu->closeMenu(0);
    CHECK(wm.getTopVisibleWindow() == reader);
    CHECK(LVDeleteFile(path));
    CHECK(rmdir(UnicodeToUtf8(directory).c_str()) == 0);
    CHECK(rmdir(temporary.c_str()) == 0);
}

static void checkModalInputs(CRGUIWindowManager &wm, V3DocViewWin *reader) {
    const int page = reader->getDocView()->getCurPage();
    auto *number = new CRNumberEditDialog(&wm, lString32("Go to percent"), lString32(),
                                          MCMD_GO_PERCENT_APPLY, 0, 100);
    wm.activateWindow(number);
    tap(wm, 4, 4);
    CHECK(wm.getTopVisibleWindow() == number);
    CHECK(number->onCommand(MCMD_OK, 0));
    wm.processPostedEvents();
    CHECK(wm.getTopVisibleWindow() == reader && reader->getDocView()->getCurPage() == page);

    lString32 buffer;
    lvRect rect = wm.getScreen()->getRect();
    rect.top = rect.height() / 2;
    auto *keyboard = new CRScreenKeyboard(&wm, MCMD_SEARCH_FINDFIRST, lString32("Search"), buffer, rect);
    wm.activateWindow(keyboard);
    tap(wm, 4, 4);
    CHECK(wm.getTopVisibleWindow() == keyboard && buffer.empty());
    CHECK(keyboard->onCommand(MCMD_CANCEL, 0));
    CHECK(wm.getTopVisibleWindow() == reader);
}

class ContextMenuProbe : public CRFullScreenMenu {
public:
    ContextMenuProbe(CRGUIWindowManager *wm, lvRect &rect)
        : CRFullScreenMenu(wm, 0, lString32("Context menu"), 4, rect) {}
    bool onCommand(int command, int) override {
        CHECK(command == MCMD_OK);
        closeMenu(0);
        return true;
    }
};

class TouchClosingWindow : public CRGUIWindowBase {
public:
    explicit TouchClosingWindow(CRGUIWindowManager *wm) : CRGUIWindowBase(wm) {}
    void draw() override {}
    bool onTouch(int, int, CRGUITouchEventType) override {
        _wm->closeWindow(this);
        return true;
    }
};

class TouchOpeningWindow : public CRGUIWindowBase {
public:
    CRGUIWindow *opened = nullptr;
    explicit TouchOpeningWindow(CRGUIWindowManager *wm) : CRGUIWindowBase(wm) {}
    void draw() override {}
    bool onTouch(int x, int y, CRGUITouchEventType) override {
        if (!_rect.isPointInside(lvPoint(x, y)))
            return false;
        opened = new TouchClosingWindow(_wm);
        _wm->activateWindow(opened);
        return true;
    }
};

static void checkDismissal(CRGUIWindowManager &wm, V3DocViewWin *reader) {
    lvRect rect = wm.getScreen()->getRect();
    auto *menu = new ContextMenuProbe(&wm, rect);
    CHECK(menu->getCommandKeyName(MCMD_OK).empty());
    CHECK(!menu->getItemNumberKeysName().empty());
    wm.activateWindow(menu);
    menu->handleContextMenu(-1);
    CHECK(wm.getTopVisibleWindow() == menu);
    menu->handleContextMenu(MCMD_OK);
    CHECK(wm.getTopVisibleWindow() == reader);

    auto *closing = new TouchClosingWindow(&wm);
    wm.activateWindow(closing);
    CHECK(wm.onTouch(4, 4, CRTOUCH_UP));
    CHECK(wm.getTopVisibleWindow() == reader);

    auto *opener = new TouchOpeningWindow(&wm);
    auto *overlay = new TouchOpeningWindow(&wm);
    overlay->setRect(lvRect(10, 10, 20, 20));
    wm.activateWindow(opener);
    wm.activateWindow(overlay);
    // The tap misses the overlay. The lower window's new dialog should keep focus.
    CHECK(wm.onTouch(4, 4, CRTOUCH_UP));
    CHECK(opener->opened && wm.getTopVisibleWindow() == opener->opened);
    wm.closeWindow(opener->opened);
    wm.closeWindow(overlay);
    wm.closeWindow(opener);
}

static void checkSearchNavigation(CRGUIWindowManager &wm, Screen &screen, V3DocViewWin *reader) {
    wm.update(true, true);
    const lString32 query(U"Reader screen test");
    int first = reader->findPagesText(query, 0, 1);
    CHECK(first >= 0);
    auto *search = new CRSelNavigationDialog(&wm, reader, query);
    wm.activateWindow(search);
    wm.update(true, true);
    lvRect bar = search->getRect();
    CHECK(!bar.isEmpty() && bar.bottom == screen.getHeight());
    auto canvas = screen.getCanvas();
    auto frame = canvas->GetPixel(4, bar.top + 4);
    CHECK(frame != canvas->GetPixel(0, bar.top));

    reader->setDirty();
    wm.update(false, true);
    CHECK(canvas->GetPixel(4, bar.top + 4) == frame);
    tap(wm, screen.getWidth() / 2, bar.top - 1);
    CHECK(wm.getTopVisibleWindow() == search && reader->getDocView()->getCurPage() == first);

    int y = bar.top + bar.height() / 2;
    tap(wm, bar.right - bar.width() / 6, y);
    CHECK(wm.getTopVisibleWindow() == search && reader->getDocView()->getCurPage() > first);
    tap(wm, bar.left + bar.width() / 6, y);
    CHECK(wm.getTopVisibleWindow() == search && reader->getDocView()->getCurPage() == first);

    int portraitWidth = screen.getWidth();
    int portraitHeight = screen.getHeight();
    wm.reconfigure(portraitHeight, portraitWidth, CR_ROTATE_ANGLE_90);
    wm.processPostedEvents();
    bar = search->getRect();
    CHECK(bar.width() == portraitHeight && bar.bottom == portraitWidth);
    tap(wm, bar.left + bar.width() / 2, bar.top + bar.height() / 2);
    CHECK(wm.getTopVisibleWindow() == reader);
    CHECK(!reader->getDocView()->getMarkedRanges() || reader->getDocView()->getMarkedRanges()->length() == 0);
    wm.reconfigure(portraitWidth, portraitHeight, CR_ROTATE_ANGLE_0);
    wm.processPostedEvents();
}

static void checkReadingPresetScopes(const char *skin, const char *scratch) {
    using namespace readingpresets;
    std::string folder = std::string(scratch) + "/presets-scopes-XXXXXX";
    CHECK(mkdtemp(&folder[0]));
    const lString32 dir = Utf8ToUnicode(folder.c_str()) + U"/";
    const lString32 store = dir + U"presets.ini", settings = dir + U"cr3.ini";
    const lString32 a = dir + U"a.fb2", b = dir + U"b.fb2", c = dir + U"c.txt";
    const lString8 book("<FictionBook><body><section><p>A book to test scoped reading presets.</p></section></body></FictionBook>");
    for (const auto &path : {a, b})
        CHECK(LVWriteFileAtomic(path, LVCreateStringStream(book), false));
    CHECK(LVWriteFileAtomic(c, LVCreateStringStream(lString8("A plain text reading preset fixture.\n\nAnother paragraph.\n")), false));
    CHECK(LVWriteFileAtomic(settings, LVCreateStringStream(lString8(PROP_FONT_SIZE "=40\r\n")), false));

    Screen screen(1072, 1448);
    CRGUIWindowManager wm(&screen);
    CHECK(wm.loadSkin(lString32(skin)));
    auto *reader = new V3DocViewWin(&wm, lString32(), true);
    reader->setRect(screen.getRect());
    reader->setReadingPresetFile(store);
    reader->getDocView()->setCallback(nullptr);
    CHECK(reader->loadSettings(settings));
    reader->loadHistory(dir + U"history.txt");
    CHECK(reader->loadDocument(a));
    wm.activateWindow(reader);

    Edit library(store, Context());
    for (const auto &entry : {std::make_pair(U"Book style", 48), std::make_pair(U"Format style", 56),
                              std::make_pair(U"Default style", 60)}) {
        auto props = appearance(reader->getProps());
        props->setInt(PROP_FONT_SIZE, entry.second);
        props->setInt(PROP_INTERLINE_SPACE, 130);
        props->setInt(PROP_PAGE_MARGIN_LEFT, 35);
        CHECK(library.savePreset(lString32(entry.first), props));
    }
    CHECK(library.commit(reader->getProps()));

    auto apply = [&](const lString32 &name, int scope, bool done) {
        reader->showSettingsMenu();
        auto *root = dynamic_cast<CRSettingsMenu *>(wm.getTopVisibleWindow());
        CHECK(root && root->getItems()[1]->getLabel() == U"Reading presets");
        CHECK(root->getItems()[1]->onSelect() == 1);
        auto *presets = dynamic_cast<CRMenu *>(wm.getTopVisibleWindow());
        CHECK(presets);
        int index = 1;
        while (index < presets->getItems().length() && presets->getItems()[index]->getLabel() != name) ++index;
        CHECK(index < presets->getItems().length());
        CHECK(presets->onCommand(MCMD_SELECT_1 + index));
        auto *scopes = dynamic_cast<CRMenu *>(wm.getTopVisibleWindow());
        CHECK(scopes && scopes->onCommand(MCMD_SELECT_1 + scope));
        CHECK(wm.getTopVisibleWindow() == root);
        CHECK(root->onCommand(DCMD_BUTTON_PRESSED, done ? BTN_SETTINGS_DONE : BTN_CLOSE));
        wm.processPostedEvents();
        CHECK(wm.getTopVisibleWindow() == reader);
    };
    auto fontSize = [&] { return reader->getDocView()->getRequestedFontSize(); };
    apply(lString32(U"Book style"), 0, false);
    CHECK(fontSize() == 40);
    apply(lString32(U"Book style"), 0, true);
    CHECK(fontSize() == 48 && reader->getProps()->getIntDef(PROP_PAGE_MARGIN_LEFT) == 35);
    apply(lString32(U"Format style"), 1, true);
    apply(lString32(U"Default style"), 2, true);
    CHECK(fontSize() == 48);
    CHECK(reader->loadDocument(b) && fontSize() == 56);
    CHECK(reader->loadDocument(c) && fontSize() == 60);
    CHECK(reader->loadDocument(a) && fontSize() == 48);
    auto legacy = load(settings);
    CHECK(legacy->getIntDef(PROP_FONT_SIZE) == 40);
    wm.closeWindow(reader);
    for (const auto &path : {a, b, c, store, settings, settings + U".bak", dir + U"history.txt", dir + U"history.txt.bak"})
        LVDeleteFile(path);
    CHECK(rmdir(folder.c_str()) == 0);
    puts("PASS: preset settings preview, scoped commits, reopen precedence and clean legacy settings");
}

static void writeText(const lString32 &path, const lString8 &text)
{
    CHECK(LVWriteFileAtomic(path, LVCreateStringStream(text), false));
}

static void checkHistoryRetention(const char *skin, const char *scratch, bool reopen)
{
    const lString32 directory = Utf8ToUnicode(scratch) + U"/";
    const lString32 original = directory + U"original.fb2";
    const lString32 settings = directory + U"cr3.ini";
    const lString32 history = directory + U"history.xml";
    const auto otherBook = [&](int number) { return directory + U"other-" + lString32::itoa(number) + U".fb2"; };

    Screen screen(758, 1024);
    CRGUIWindowManager wm(&screen);
    CHECK(wm.loadSkin(lString32(skin)));
    auto *reader = new V3DocViewWin(&wm, lString32(), true);
    reader->setRect(screen.getRect());
    auto &view = *reader->getDocView();
    view.setCallback(nullptr);
    if (!reopen)
        writeText(settings, lString8(PROP_FONT_FACE "=DejaVu Sans\n" PROP_FONT_SIZE "=32\n"));
    CHECK(reader->loadSettings(settings));
    const bool loaded = reader->loadHistory(history);
    CHECK(loaded == reopen);
    if (!reopen) {
        lString8 text("<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
                      "<FictionBook><description><title-info><author><first-name>Émile</first-name>"
                      "<last-name>Forest</last-name></author><book-title>The Hidden Harbor</book-title>"
                      "</title-info></description><body><section>");
        for (int i = 0; i < 180; ++i)
            text << "<p>Paragraph " << i << ". This book will fall out of Recent Books.</p>";
        text << "</section></body></FictionBook>";
        writeText(original, text);
        CHECK(reader->loadDocument(original));
        wm.activateWindow(reader);
        wm.update(true);
        CHECK(view.getPageCount() > 5);
        CHECK(view.goToPage(1));
        CHECK(view.saveCurrentPageShortcutBookmark(1));
        CHECK(view.goToPage(3));
        CHECK(view.saveCurrentPageShortcutBookmark(2));
        CHECK(view.goToPage(5));
        ldomXPointer exactPlace;
        ldomXPointerEx textNode(ldomXPointer(view.getDocument()->getRootNode(), 0));
        while (textNode.nextVisibleText()) {
            if (!textNode.getNode()->getText().startsWith(U"Paragraph "))
                continue;
            const ldomXPointer candidate(textNode.getNode(), 13);
            if (view.getBookmarkPage(candidate) == 5) {
                exactPlace = candidate;
                break;
            }
        }
        CHECK(!exactPlace.isNull());
        view.goToBookmark(exactPlace);
        CHECK(reader->saveHistory(history, false));
        CHECK(view.getCurrentFileHistRecord()->getLastPos()->getStartPos() == exactPlace.toString());

        for (int i = 1; i <= 50; ++i) {
            const auto path = otherBook(i);
            lString8 filler("<FictionBook><description><title-info><book-title>Later book ");
            filler << i << "</book-title></title-info></description>"
                "<body><section><p>A later book.</p></section></body></FictionBook>";
            writeText(path, filler);
            CHECK(reader->loadDocument(path));
            CHECK(reader->saveHistory(history, false));
        }
        LVStreamRef exported = LVCreateMemoryStream();
        CRFileHist parsed;
        CHECK(reader->saveHistory(exported));
        exported->SetPos(0);
        CHECK(parsed.loadFromStream(exported));
        CHECK(parsed.getRecords().length() == 51);
        puts("PASS: saved reading history after opening 50 other books");
    } else {
        CHECK(view.getHistory()->getRecords().length() == 51);
        CHECK(reader->loadDocument(otherBook(50)));
        wm.activateWindow(reader);
        wm.update(true);
        auto &records = reader->getDocView()->getHistory()->getRecords();
        records.insert(1, new CRFileHistRecord()); // Imported progress without a local copy.
        reader->showRecentBooksMenu();
        auto *recent = dynamic_cast<CRRecentBooksMenu *>(wm.getTopVisibleWindow());
        CHECK(recent && recent->getItems().length() == 32);
        for (int i = 0; i < recent->getItems().length(); ++i) {
            const int index = recent->getItems()[i]->getId();
            CHECK(index == i + 2 && records[index]->getFilePathName() == otherBook(49 - i));
        }
        const int olderIndex = records.length() - 1;
        CHECK(records[olderIndex]->getFilePathName() == original);
        const auto savedPlace = records[olderIndex]->getLastPos()->getStartPos();
        CHECK(!savedPlace.empty());
        auto *firstBookmark = records[olderIndex]->getShortcutBookmark(1);
        auto *secondBookmark = records[olderIndex]->getShortcutBookmark(2);
        CHECK(firstBookmark && secondBookmark);
        const auto savedFirst = firstBookmark->getStartPos();
        const auto savedSecond = secondBookmark->getStartPos();

        for (const auto *query : {U"  hIdDeN hAr  ", U"ÉMILE FORE", U"GINAL.FB2"}) {
            recent->setSearchQuery(lString32(query));
            CHECK(recent->getItems().length() == 1);
            CHECK(recent->getItems()[0]->getId() == olderIndex);
        }
        recent->setSearchQuery(U"Later book");
        CHECK(recent->getItems().length() == 49);
        CHECK(recent->getItems()[0]->getId() == 2);
        CHECK(recent->getItems()[48]->getId() == olderIndex - 1);
        recent->setSearchQuery(U"No title should match this");
        CHECK(recent->getItems().empty());
        CHECK(recent->onCommand(MCMD_NEXT_ITEM, 0));
        recent->setSearchQuery(lString32());
        CHECK(recent->getItems().length() == 32);
        CHECK(recent->getItems()[31]->getId() == 33);

        recent->setSearchQuery(U"hidden harbor");
        lvRect list;
        CHECK(recent->getClientRect(list));
        tap(wm, list.left + list.width() / 2, list.top + recent->getMaxItemSize().y / 2);
        CHECK(wm.getTopVisibleWindow() == reader);
        auto &reopenedView = *reader->getDocView();
        reader->setDirty();
        wm.update(true);
        CHECK(reopenedView.getTitle() == U"The Hidden Harbor");
        CHECK(reopenedView.getCurPage() == 5);
        auto *record = reopenedView.getCurrentFileHistRecord();
        CHECK(record && record->getBookmarks().length() == 2);
        CHECK(record->getLastPos()->getStartPos() == savedPlace);
        const auto position = reopenedView.getDocument()->createXPointer(savedPlace);
        CHECK(!position.isNull() && position.getOffset() == 13 && reopenedView.getBookmarkPage(position) == 5);
        for (int i = 1; i <= 2; ++i) {
            auto *bookmark = record->getShortcutBookmark(i);
            CHECK(bookmark && bookmark->getStartPos() == (i == 1 ? savedFirst : savedSecond));
            const auto anchor = reopenedView.getDocument()->createXPointer(bookmark->getStartPos());
            CHECK(!anchor.isNull() && reopenedView.getBookmarkPage(anchor) == 2 * i - 1);
        }
        puts("PASS: 32 Recent Books rows, full history search by title, author or filename after restart, and exact position and bookmarks reopened by touch");
    }
    wm.closeWindow(reader);
}

static void checkBookSwitch(const char *skin, const char *scratch)
{
    std::string temp = std::string(scratch) + "/book-switch-XXXXXX";
    CHECK(mkdtemp(&temp[0]));
    const auto dir = Utf8ToUnicode(temp.c_str()) + U"/";
    const auto first = dir + U"first.fb2";
    const auto second = dir + U"second.fb2";
    const auto missing = dir + U"missing.fb2";
    const auto corrupt = dir + U"broken.epub";
    const auto truncated = dir + U"truncated.fb2";
    const auto unreadable = dir + U"unreadable.fb2";
    const auto makeBook = [&](const lString32 &path, const char *title) {
        lString8 xml("<FictionBook><description><title-info><book-title>");
        xml << title << "</book-title></title-info></description><body><section>";
        for (int i = 0; i < 180; ++i)
            xml << "<p>Paragraph " << i << ". Reading position must survive a failed switch.</p>";
        xml << "</section></body></FictionBook>";
        writeText(path, xml);
    };
    makeBook(first, "First book");
    makeBook(second, "Second book");
    const lString8 unreadablePath = UnicodeToUtf8(unreadable);
    if (geteuid() == 0) {
        // A privileged runner can read a chmod-000 file. Give it an entry
        // whose path exists but cannot be opened as an ebook.
        CHECK(mkdir(unreadablePath.c_str(), 0700) == 0);
    } else {
        makeBook(unreadable, "Inaccessible book");
        CHECK(chmod(unreadablePath.c_str(), 0) == 0);
        CHECK(LVOpenFileStream(unreadable.c_str(), LVOM_READ).isNull());
    }
    writeText(corrupt, lString8("This is text placed in a broken EPUB file."));
    writeText(truncated, lString8("<FictionBook><body><section><p>This FB2 ends unexpectedly."));

    Screen screen(758, 1024);
    CRGUIWindowManager wm(&screen);
    CHECK(wm.loadSkin(lString32(skin)));
    const int keys[] = {0, 0, 0, 0};
    for (const char *name : {"menu", "bookmarks", "browse", "dialog"})
        wm.getAccTables().add(name, keys);
    auto *reader = new V3DocViewWin(&wm, lString32(), true);
    reader->setRect(screen.getRect());
    writeText(dir + U"reader.ini", lString8(PROP_FONT_FACE "=DejaVu Sans\n" PROP_FONT_SIZE "=32\n"));
    CHECK(reader->loadSettings(dir + U"reader.ini"));
    reader->loadHistory(dir + U"history.xml");
    wm.activateWindow(reader);

    CHECK(reader->loadDocument(second));
    auto *view = reader->getDocView();
    CHECK(view->goToPage(5));
    CHECK(view->saveCurrentPageShortcutBookmark(2));
    const auto destinationAnchor = view->getBookmark().toString();
    CHECK(reader->loadDocument(first));
    view = reader->getDocView();
    CHECK(view->goToPage(2));
    CHECK(view->saveCurrentPageShortcutBookmark(1));
    CHECK(view->goToPage(4));
    const auto originalAnchor = view->getBookmark().toString();
    auto *originalDocument = view->getDocument();
    auto *originalRecord = view->getCurrentFileHistRecord();
    CHECK(originalRecord && originalRecord->getShortcutBookmark(1));
    const auto originalBookmark = originalRecord->getShortcutBookmark(1)->getStartPos();
    auto &records = view->getHistory()->getRecords();

    for (const auto &path : {missing, corrupt, truncated, unreadable}) {
        auto *record = new CRFileHistRecord();
        record->setFilePath(dir);
        record->setFileName(LVExtractFilename(path));
        records.add(record);
        bookSwitchMessage.clear();
        CHECK(reader->onCommand(MCMD_OPEN_RECENT_BOOK, records.length() - 1));
        CHECK(bookSwitchIcon == ICON_WARNING && bookSwitchMessage == _("Could not open this book."));
        CHECK(reader->getDocView() == view && view->getDocument() == originalDocument);
        CHECK(view->getCurPage() == 4 && view->getBookmark().toString() == originalAnchor);
        CHECK(originalRecord->getBookmarks().length() == 1);
        CHECK(originalRecord->getShortcutBookmark(1)->getStartPos() == originalBookmark);
    }

    bookSwitchMessage.clear();
    CHECK(reader->onCommand(MCMD_SWITCH_TO_RECENT_BOOK, 0));
    view = reader->getDocView();
    CHECK(bookSwitchMessage.empty() && view->getTitle() == U"Second book");
    CHECK(view->getCurPage() == 5 && view->getBookmark().toString() == destinationAnchor);
    CHECK(view->getCurrentFileHistRecord()->getShortcutBookmark(2));
    CHECK(reader->onCommand(MCMD_OPEN_RECENT_BOOK, 1));
    view = reader->getDocView();
    CHECK(view->getTitle() == U"First book" && view->getCurPage() == 4);
    CHECK(view->getBookmark().toString() == originalAnchor);
    CHECK(view->getCurrentFileHistRecord()->getShortcutBookmark(1)->getStartPos() == originalBookmark);
    wm.closeWindow(reader);
    puts("PASS: missing, corrupt and unreadable book switches preserve the active anchor and bookmarks; successful switches resume the destination");
}

int main(int argc,char **argv) {
    CHECK(argc==6 || argc==7);InitFontManager(lString8());
    CHECK(fontMan->RegisterFont(lString8(argv[1])));CHECK(fontMan->RegisterFont(lString8(argv[2])));
    if (argc == 7) {
        const std::string mode(argv[6]);
        CHECK(mode == "save-history" || mode == "reopen-history");
        checkHistoryRetention(argv[3], argv[5], mode == "reopen-history");
        ShutdownFontManager();
        return 0;
    }
    auto *russian=new CRMoFileTranslator();CHECK(russian->openMoFile(Utf8ToUnicode(lString8(argv[4]))));
    CRI18NTranslator::setTranslator(russian);
    for(int size=0;size<2;++size) {
        int w=size?1072:758,h=size?1448:1024;model=size?"PB632":"PB629";
#ifdef CR3_SHARED_PACKAGE
        const int documentFontSize = size ? 36 : 25;
#else
        const int documentFontSize = 36;
#endif
        Screen screen(w,h);CRGUIWindowManager wm(&screen);CHECK(wm.loadSkin(lString32(argv[3])));
        const int keys[]={0,0,0,0};
        for (const char *name : {"menu","bookmarks","browse","dialog"}) wm.getAccTables().add(name,keys);
        const bool directLaunch = size == 1;
        auto *reader = new V3DocViewWin(&wm, lString32(), directLaunch);
        reader->setRect(screen.getRect());
        CHECK((reader->getDocView()->getDocument() == nullptr) == directLaunch);
        if (directLaunch) {
            const auto missingBook = Utf8ToUnicode(lString8(argv[5])) + U"/missing-direct-launch.fb2";
            CHECK(!reader->loadDocument(missingBook));
            CHECK(reader->getDocView()->getDocument() == nullptr);
        }
        reader->getDocView()->setCallback(NULL);
        lString8 xml("<FictionBook><description><title-info><book-title>Long title &amp; &lt;metadata&gt; Привет</book-title><author><first-name>Test</first-name><last-name>Author</last-name></author></title-info></description><body><section>");
        for(int i=0;i<70;++i) xml << "<p>Reader screen test. Книга для проверки оформления.</p>";
        xml << "</section></body></FictionBook>";
        CHECK(reader->getDocView()->LoadDocument(LVCreateStringStream(xml),U"reader-screens.fb2"));
        reader->getDocView()->getDocProps()->setString(DOC_PROP_FILE_PATH,lString32("/books/Very long folder & metadata/<literal>/another folder/"));
        wm.activateWindow(reader);
        checkSearchNavigation(wm, screen, reader);
        checkModalInputs(wm, reader);
        checkDismissal(wm, reader);
        reader->showAboutDialog();
        auto *info=dynamic_cast<CRViewDialog *>(wm.getTopVisibleWindow());CHECK(info && info!=reader);
        CHECK(info->getSkinName()==U"#settings");
        CHECK(info->getDocView()->getFontSize()==documentFontSize);
        lString32 content=info->getDocView()->getDocument()->getRootNode()->getText();
        CHECK(content.pos(lString32("Long title & <metadata> Привет"))>=0);
        CHECK(content.pos(lString32("/books/Very long folder & metadata/<literal>/another folder/"))>=0);
        for(int landscape=0;landscape<2;++landscape) {
            wm.reconfigure(landscape?h:w,landscape?w:h,landscape?CR_ROTATE_ANGLE_90:CR_ROTATE_ANGLE_0);
            wm.update(true,true);
            lvRect title,client,status;CHECK(info->getTitleRect(title));CHECK(info->getClientRect(client));CHECK(info->getStatusRect(status));
            CHECK(title.bottom<=client.top && client.bottom<=status.top && status.bottom==screen.getRect().bottom);
            CHECK(title.height()>70 && status.height()>40 && client.height()>200);
            preview(screen,std::string(argv[5])+"/book-info-"+(size?"632":"629")+(landscape?"-landscape.pgm":"-portrait.pgm"));
        }
        CHECK(info->getDocView()->getPageCount()>1);
        int page=info->getDocView()->getCurPage();
        lvRect footer;info->getStatusRect(footer);
        info->onTouchEvent(footer.right-25,(footer.top+footer.bottom)/2,CRTOUCH_DOWN);
        info->onTouchEvent(footer.right-25,(footer.top+footer.bottom)/2,CRTOUCH_UP);wm.processPostedEvents();
        CHECK(info->getDocView()->getCurPage()>page);
        lvRect header;info->getTitleRect(header);
        info->onTouchEvent(header.right-25,(header.top+header.bottom)/2,CRTOUCH_DOWN);
        info->onTouchEvent(header.right-25,(header.top+header.bottom)/2,CRTOUCH_UP);wm.processPostedEvents();CHECK(wm.getTopVisibleWindow()==reader);
        reader->showHelpDialog();
        auto *help=dynamic_cast<CRViewDialog *>(wm.getTopVisibleWindow());CHECK(help && help!=reader && help->getSkinName()==U"#settings");
        CHECK(help->getDocView()->getFontSize()==documentFontSize);wm.update(true,true);
        help->onCommand(DCMD_BUTTON_PRESSED,BTN_CLOSE);CHECK(wm.getTopVisibleWindow()==reader);
        reader->setAccelerators(wm.getAccTables().get("browse"));reader->showKeymapDialog();
        auto *shortcuts=dynamic_cast<CRViewDialog *>(wm.getTopVisibleWindow());CHECK(shortcuts && shortcuts!=reader && shortcuts->getSkinName()==U"#settings");
        wm.update(true,true);shortcuts->onCommand(DCMD_BUTTON_PRESSED,BTN_SETTINGS_DONE);CHECK(wm.getTopVisibleWindow()==reader);
        reader->getDocView()->doCommand(DCMD_BOOKMARK_SAVE_N, 1);
        lvRect rc=screen.getRect();
        auto *bookmarks=new CRBookmarkMenu(&wm,reader->getDocView(),8,rc,true);
        wm.activateWindow(bookmarks);wm.update(true,true);CHECK(bookmarks->isActionMenu() && bookmarks->getSkinName()==U"#settings");
        preview(screen,std::string(argv[5])+"/bookmarks-"+(size?"632":"629")+".pgm");
        bookmarks->onCommand(DCMD_BUTTON_PRESSED,BTN_SETTINGS_DONE);wm.processPostedEvents();CHECK(wm.getTopVisibleWindow()==reader);
        checkCitationExport(wm, reader, argv[5]);
        auto *previous=new CRFileHistRecord();previous->setTitle(lString32(U"Previous book · Предыдущая книга"));previous->setAuthor(lString32("Test Author"));
        reader->getDocView()->getHistory()->getRecords().add(previous);
        auto *recent=new CRRecentBooksMenu(&wm,reader->getDocView(),8,rc);
        wm.activateWindow(recent);wm.update(true,true);CHECK(recent->isActionMenu() && recent->getSkinName()==U"#settings");
        preview(screen,std::string(argv[5])+"/recent-books-"+(size?"632":"629")+".pgm");
        recent->onCommand(DCMD_BUTTON_PRESSED,BTN_CLOSE);wm.processPostedEvents();CHECK(wm.getTopVisibleWindow()==reader);
        reader->showSettingsMenu();
        auto *settings=dynamic_cast<CRMenu *>(wm.getTopVisibleWindow());CHECK(settings && !settings->isActionMenu());
        auto *controls=static_cast<CRMenu *>(settings->getItems()[3]);controls->onSelect();
        CRMenuItem *tap=NULL;
        for(int i=0;i<controls->getItems().length();++i)
            if(controls->getItems()[i]->getLabel()==lString32(_("Tap action"))) tap=controls->getItems()[i];
        CHECK(tap);tap->onSelect();
        auto *zones=dynamic_cast<CRMenu *>(wm.getTopVisibleWindow());CHECK(zones && zones->settingsRoot()==settings && zones->getSkinName()==U"#settings");
        wm.update(true,true);preview(screen,std::string(argv[5])+"/tap-zones-"+(size?"632":"629")+".pgm");
        lvRect cells;zones->getClientRect(cells);
        lvPoint cell(cells.left+cells.width()/6,cells.top+cells.height()/6);
        CHECK(zones->onClientTouch(cell,CRTOUCH_UP));
        auto *actions=dynamic_cast<CRMenu *>(wm.getTopVisibleWindow());CHECK(actions && actions->settingsRoot()==settings && !actions->isActionMenu());
        wm.update(true,true);actions->onCommand(DCMD_BUTTON_PRESSED,BTN_CLOSE);
        zones->onCommand(DCMD_BUTTON_PRESSED,BTN_CLOSE);CHECK(wm.getTopVisibleWindow()==controls);
        settings->onCommand(DCMD_BUTTON_PRESSED,BTN_CLOSE);CHECK(wm.getTopVisibleWindow()==reader);
        wm.closeWindow(reader);
    }
    CRI18NTranslator::setTranslator(NULL);
    checkReadingPresetScopes(argv[3], argv[5]);
    checkBookSwitch(argv[3], argv[5]);
    ShutdownFontManager();
    puts("PASS: actual Book info, escaped metadata, Russian text, portrait/landscape, paging, Back/Read, bookmarks and recent-book shared design");
}
