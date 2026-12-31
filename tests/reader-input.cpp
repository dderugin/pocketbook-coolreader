// Exercise the PocketBook event handler without opening an InkView session.
#define main cr3_application_main
#define CR3_DICTIONARY_SOURCES_PATH CR3_DICTIONARY_STORAGE "/dictionary-sources.ini"
#include "../cr3gui/src/cr3pocketbook.cpp"
#undef main

#include "../cr3gui/src/recentdlg.h"

#include <chrono>
#include <limits>
#include <map>
#include <vector>

#define CHECK(condition) do { if (!(condition)) { \
    std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); std::exit(1); \
} } while (0)

using Clock = std::chrono::steady_clock;
static Clock::time_point releaseTime;
static double firstSubmissionMs;
static int nowMs;
static int panelOrientation = ROTATE0;
static int globalOrientation = -1;
static int fullUpdates, softUpdates, pageEvents, pointLookups;
static int noMatchMessages;
static iv_keyboardhandler keyboardCallback;
static iv_pageselecthandler screenPageCallback;
static int keyboardFlags;
static std::string keyboardTitle, lastMessage;
static std::string keyboardInitialText;
static bool active = true;
static std::map<iv_timerproc, int> timers;
static iv_timerproc dictionaryLookupTimer;
static int panelType = PANEL_DISABLED;
static bool recordPagePreview;
static std::vector<unsigned char> previewPixels;
static int previewPaints;
static lvPoint previewSize, previewCancelButton, previewJumpButton;
static int frontlightEnabled, frontlightBrightness, frontlightColor, frontlightColorWrites;
static std::function<void()> pumpBookLoadInput;

static int testGetFrontlightColor() { return frontlightColor; }
static void testSetFrontlightColor(int value) { frontlightColor = value; ++frontlightColorWrites; }

static void recordRefresh(int &count)
{
    ++count;
    if (releaseTime != Clock::time_point{} && firstSubmissionMs < 0)
        firstSubmissionMs = std::chrono::duration<double, std::milli>(Clock::now() - releaseTime).count();
}

extern "C" {
int GetOrientation() { return panelOrientation; }
void SetOrientation(int angle) { panelOrientation = angle; }
int GetGlobalOrientation() { return globalOrientation; }
void SetGlobalOrientation(int angle) { globalOrientation = angle; }
int ScreenWidth() { return panelOrientation == ROTATE90 || panelOrientation == ROTATE270 ? 1448 : 1072; }
int ScreenHeight() { return ScreenWidth() == 1072 ? 1448 : 1072; }
int IsTaskActive() { return active; }
int QueryTouchpanel() { return 1; }
void ProcessEventLoopQuick() {
    if (pumpBookLoadInput)
        pumpBookLoadInput();
}
int GetFrontlightEnabled() { return frontlightEnabled; }
int GetFrontlightState() { return frontlightBrightness; }
void SetFrontlightEnabled(int enabled) { frontlightEnabled = enabled; }
void SetFrontlightState(int brightness) { frontlightBrightness = brightness; }
int GetBatteryPower() { return 100; }
int IsCharging() { return 0; }
int GetPanelType() { return panelType; }
void SetPanelType(int type) { panelType = type; }
int PanelHeight() { return 56; }
// Loading the firmware theme can block on the device IPC server under QEMU.
const char *GetThemeString(const char *, const char *fallback) { return fallback; }
ibitmap *GetResource(const char *, const ibitmap *) { return nullptr; }
ibitmap *NewBitmap(int width, int height)
{
    auto *bitmap = static_cast<ibitmap *>(std::calloc(1, sizeof(ibitmap) + size_t(width) * height));
    CHECK(bitmap);
    bitmap->width = width;
    bitmap->height = height;
    bitmap->depth = 8;
    bitmap->scanline = width;
    return bitmap;
}
int DrawPanel(const ibitmap *, const char *, const char *, int) { return 0; }
iv_handler GetEventHandler() { return main_handler; }
void SetAutoPowerOff(bool) {}
void SetWeakTimer(const char *name, iv_timerproc callback, int delay) {
    if (name && std::strcmp(name, "DictionaryLookup") == 0)
        dictionaryLookupTimer = callback;
    timers[callback] = nowMs + delay;
}
void SetHardTimer(const char *, iv_timerproc callback, int delay) { timers[callback] = nowMs + delay; }
void ClearTimer(iv_timerproc callback) { timers.erase(callback); }
void SendEvent(iv_handler callback, int type, int a, int b) {
    if (type == EVT_NEXTPAGE || type == EVT_PREVPAGE)
        ++pageEvents;
    callback(type, a, b);
}
void Stretch(const unsigned char *pixels, int format, int width, int height, int stride,
             int x, int y, int, int, int) {
    if (recordPagePreview && format == IMAGE_GRAY8 && x > 0 && y > 0 &&
            width < ScreenWidth() && height < ScreenHeight()) {
        previewPixels.assign(pixels, pixels + stride * height);
        previewSize = lvPoint(width, height);
        ++previewPaints;
    }
}
void SetFont(const ifont *, int) {}
int StringWidth(const char *text) { return std::strlen(text) * 8; }
void DrawString(int, int, const char *) {}
char *DrawTextRect(int x, int y, int width, int height, const char *text, int) {
    if (recordPagePreview && std::strcmp(text, "Cancel") == 0)
        previewCancelButton = lvPoint(x + width / 2, y + height / 2);
    if (recordPagePreview && std::strcmp(text, "Go to page") == 0)
        previewJumpButton = lvPoint(x + width / 2, y + height / 2);
    return nullptr;
}
void DimArea(int, int, int, int, int) {}
void FullUpdate() { recordRefresh(fullUpdates); }
void SoftUpdate() { recordRefresh(softUpdates); }
void PartialUpdate(int, int, int, int) { SoftUpdate(); }
void PartialUpdateBW(int, int, int, int) { SoftUpdate(); }
void BookReady(const char *) {}
void OpenPageSelector(iv_pageselecthandler callback) { screenPageCallback = callback; }
void OpenKeyboard(const char *title, char *text, int, int flags, iv_keyboardhandler callback) {
    keyboardTitle = title;
    keyboardFlags = flags;
    keyboardInitialText = text;
    keyboardCallback = callback;
}
int IsKeyboardOpened() { return keyboardCallback != nullptr; }
void GetKeyboardRect(irect *rect) { *rect = irect{}; }
void Message(int, const char *, const char *text, int) {
    lastMessage = text;
    if (std::strcmp(text, "@No_more_matches") == 0)
        ++noMatchMessages;
}
iconfig *OpenConfig(const char *, iconfigedit *) { return nullptr; }
void CloseConfig(iconfig *) {}
int ReadInt(iconfig *, const char *, int fallback) { return fallback; }
const char *ReadString(iconfig *, const char *, const char *fallback) { return fallback; }

// The ARM regression link uses --wrap for this entry point.
ldomXPointer __real__ZN9LVDocView14getNodeByPointE7lvPointb(LVDocView *, lvPoint, bool);
ldomXPointer __wrap__ZN9LVDocView14getNodeByPointE7lvPointb(LVDocView *view, lvPoint point, bool strict) {
    ++pointLookups;
    return __real__ZN9LVDocView14getNodeByPointE7lvPointb(view, point, strict);
}
}

static void advanceRotation(int time)
{
    nowMs = time;
    auto timer = timers.find(paused_rotate_timer);
    if (timer != timers.end() && timer->second <= nowMs) {
        timers.erase(timer);
        paused_rotate_timer();
    }
}

static void checkPageTurns(CRPocketBookWindowManager &wm, LVDocView &view)
{
    const int first = view.getCurPage();
    const int y = wm.getScreen()->getHeight() / 2;
    const int x = wm.getScreen()->getWidth() - 150;
    std::vector<double> samples;
    int startFull = fullUpdates;
    int startSoft = softUpdates;
    int startLookups = pointLookups;
    // Keep the selected full-refresh interval across tap, swipe and boundary turns.
    wm.getScreen()->setFullUpdateInterval(3);
    for (int i = 0; i < 12; ++i) {
        int before = fullUpdates + softUpdates;
        main_handler(EVT_POINTERDOWN, x, y);
        CHECK(fullUpdates + softUpdates == before);
        firstSubmissionMs = -1;
        releaseTime = Clock::now();
        main_handler(EVT_POINTERUP, x, y);
        releaseTime = {};
        CHECK(firstSubmissionMs >= 0);
        samples.push_back(firstSubmissionMs);
        CHECK(fullUpdates + softUpdates == before + 1);
        CHECK(view.getCurPage() == first + i + 1);
    }
    std::sort(samples.begin(), samples.end());
    printf("12 taps: release-to-refresh median %.2f ms, p95 %.2f ms, full %d, soft %d, point lookups %d\n",
           (samples[5] + samples[6]) / 2, samples[10], fullUpdates - startFull,
           softUpdates - startSoft, pointLookups - startLookups);
    CHECK(fullUpdates == startFull + 4 && softUpdates == startSoft + 8);
    CHECK(pointLookups == startLookups);

    const int before = fullUpdates + softUpdates;
    const int events = pageEvents;
    main_handler(EVT_POINTERDOWN, 150, y);
    main_handler(EVT_POINTERUP, x, y);
    CHECK(view.getCurPage() == first + 11);
    CHECK(fullUpdates + softUpdates == before + 1);
    CHECK(pageEvents == events);

    CHECK(view.goToPage(0));
    main_win->setDirty();
    wm.update(false);
    const int firstPageUpdates = fullUpdates + softUpdates;
    main_handler(EVT_POINTERDOWN, 150, y);
    main_handler(EVT_POINTERUP, 150, y);
    CHECK(view.getCurPage() == 0 && fullUpdates + softUpdates == firstPageUpdates);
}

static void checkQuickMenuPagePreview(CRPocketBookWindowManager &wm, CRPocketBookDocView &reader,
                                     LVDocViewMode mode, int visiblePages)
{
    auto &view = *reader.getDocView();
    const auto originalViewMode = view.getViewMode();
    const int originalPages = view.getPagesVisibleSetting();
    view.setViewMode(mode, visiblePages);
    if (visiblePages == 2)
        view.overrideVisiblePageCount(2);
    CHECK(view.goToPage(2));
    reader.setDirty();
    wm.update(true);
    CHECK(view.getVisiblePageCount() == visiblePages);

    const int originalPage = view.getCurPage();
    const int originalY = view.GetPos();
    const auto anchor = view.getBookmark().toString();
    auto &history = view.getNavigationHistory();
    const int backCount = history.backCount();
    const int forwardCount = history.forwardCount();
    const auto checkOriginalPlace = [&] {
        CHECK(view.getCurPage() == originalPage && view.GetPos() == originalY);
        CHECK(view.getBookmark().toString() == anchor);
        CHECK(history.backCount() == backCount && history.forwardCount() == forwardCount);
    };

    icanvas canvas{};
    canvas.width = canvas.scanline = ScreenWidth();
    canvas.height = ScreenHeight();
    canvas.depth = 8;
    std::vector<unsigned char> pixels(canvas.scanline * canvas.height, 255);
    canvas.addr = pixels.data();
    icanvas *oldCanvas = GetCanvas();
    SetCanvas(&canvas);
    SetClip(0, 0, canvas.width, canvas.height);
    const auto oldSkin = pbSkinFileName;
    const int oldFontSize = pbCrFontSize;
    pbSkinFileName = U"pb631fw5.cr3skin";
    pbCrFontSize = 18;
    recordPagePreview = true;
    previewPaints = 0;
    previewPixels.clear();
    previewCancelButton = previewJumpButton = lvPoint();

    const int scrubY = canvas.height - PanelHeight() * 3 / 2;
    const lvPoint first(canvas.width / 2, scrubY);
    const lvPoint second(canvas.width * 4 / 5, scrubY);
    const auto tap = [](const lvPoint &point) {
        main_handler(EVT_POINTERDOWN, point.x, point.y);
        main_handler(EVT_POINTERUP, point.x, point.y);
    };
    const auto openMenu = [&] {
        wm.activateWindow(new CRPocketBookQuickMenuWindow(&wm, nullptr, nullptr));
        CHECK(isTouchMenuVisible);
    };

    openMenu();
    main_handler(EVT_POINTERDOWN, 0, scrubY);
    main_handler(EVT_POINTERDRAG, first.x, first.y);
    CHECK(previewPaints == 0);
    checkOriginalPlace();
    main_handler(EVT_POINTERUP, first.x, first.y);
    CHECK(previewPaints == 1 && !previewPixels.empty());
    CHECK(*std::min_element(previewPixels.begin(), previewPixels.end()) < 128);
    CHECK(previewCancelButton.x > 0 && previewJumpButton.x > previewCancelButton.x);
    checkOriginalPlace();
    const auto firstImage = previewPixels;
    tap(first);
    CHECK(previewPaints == 1);
    tap(second);
    CHECK(previewPaints == 2 && previewPixels != firstImage);
    checkOriginalPlace();
    tap(previewCancelButton);
    CHECK(wm.getTopVisibleWindow() == &reader && !isTouchMenuVisible);
    checkOriginalPlace();

    openMenu();
    tap(first);
    main_handler(EVT_KEYPRESS, IV_KEY_BACK, 0);
    main_handler(EVT_KEYRELEASE, IV_KEY_BACK, 0);
    CHECK(wm.getTopVisibleWindow() == &reader && !isTouchMenuVisible);
    checkOriginalPlace();

    openMenu();
    const lvPoint jump = previewJumpButton;
    // Releasing a scrub gesture over the confirmation button still only selects a preview.
    main_handler(EVT_POINTERDOWN, first.x, first.y);
    main_handler(EVT_POINTERUP, jump.x, jump.y);
    CHECK(CRPocketBookQuickMenuWindow::instance && CRPocketBookQuickMenuWindow::instance->hasPagePreview());
    checkOriginalPlace();
    tap(second);
    int target = pbQuickMenuPageAt(second.x, canvas.width * 0.05, canvas.width * 0.9, view.getPageCount()) - 1;
    if (visiblePages == 2)
        target &= ~1;
    CHECK(target != originalPage);
    const auto selectedPixels = previewPixels;
    const auto selectedSize = previewSize;
    tap(previewJumpButton);
    CHECK(wm.getTopVisibleWindow() == &reader && !isTouchMenuVisible);
    CHECK(view.getCurPage() == target && history.backCount() == backCount + 1);
    LVGrayDrawBuf destination(0, 0, 8);
    view.Draw(destination, view.GetPos(), view.getCurPage(), true, true, false);
    LVGrayDrawBuf scaled(selectedSize.x, selectedSize.y, 8);
    scaled.DrawRescaled(&destination, 0, 0, selectedSize.x, selectedSize.y, 0);
    CHECK(selectedPixels.size() == size_t(scaled.GetRowSize() * scaled.GetHeight()));
    CHECK(std::equal(selectedPixels.begin(), selectedPixels.end(), scaled.GetScanLine(0)));
    CHECK(view.goBack() && view.getBookmark().toString() == anchor);

    recordPagePreview = false;
    SetCanvas(oldCanvas);
    pbSkinFileName = oldSkin;
    pbCrFontSize = oldFontSize;
    history.clear();
    if (visiblePages == 2)
        view.overrideVisiblePageCount(0);
    view.setViewMode(originalViewMode, originalPages);
    reader.setDirty();
    wm.update(true);
    printf("PASS: quick-menu page previews, cancel and confirm (%s)\n",
           mode == DVM_SCROLL ? "scroll" : visiblePages == 2 ? "two-page spread" : "single page");
}

static void checkTouchScreen(CRPocketBookWindowManager &wm, CRPocketBookDocView &reader)
{
    LVDocView &view = *reader.getDocView();
    CRPropRef props = reader.getProps();
    const int page = view.getCurPage();
    const int width = wm.getScreen()->getWidth();
    const int x = width - 150;
    const int y = wm.getScreen()->getHeight() / 2;
    const int lookups = pointLookups;
    const auto tap = [](int x, int y, bool longTap = false) {
        main_handler(EVT_POINTERDOWN, x, y);
        if (longTap) main_handler(EVT_POINTERLONG, x, y);
        main_handler(EVT_POINTERUP, x, y);
    };

    const char *shortAction = PROP_TAP_ZONE_ACTION "3";
    const char *longAction = PROP_TAP_ZONE_ACTION_LONG "5";
    const auto oldShort = props->getStringDef(shortAction);
    const auto oldLong = props->getStringDef(longAction);
    props->setString(shortAction, "PB_TOGGLE_TOUCH_INPUT");
    props->setString(longAction, "PB_TOGGLE_TOUCH_INPUT");

    auto statusPixels = [&] {
        lvRect header;
        view.getPageHeaderRectangle(page, header);
        CHECK(!header.isEmpty());
        LVGrayDrawBuf strip(header.width(), header.height(), 8);
        strip.Clear(0xffffff);
        view.drawPageHeader(&strip, lvRect(0, 0, strip.GetWidth(), strip.GetHeight()),
                            page, PGHDR_PAGE_NUMBER, view.getPageCount());
        return std::string(reinterpret_cast<const char *>(strip.GetScanLine(0)),
                           strip.GetRowSize() * strip.GetHeight());
    };
    const auto enabledStatus = statusPixels();
    tap(width / 2, y, true);
    CHECK(statusPixels() != enabledStatus);
    tap(x, y);
    main_handler(EVT_POINTERDOWN, 150, y);
    main_handler(EVT_POINTERUP, x, y);
    main_handler(EVT_POINTERDOWN, x, 150);
    main_handler(EVT_MTSYNC, 0, 2);
    main_handler(EVT_POINTERUP, x, 150);
    tap(x, y, true);
    CHECK(view.getCurPage() == page && pointLookups == lookups);
    CHECK(touchPointing == 0 && wm.getTopVisibleWindow() == &reader);

    tap(width / 2, y, true);
    CHECK(statusPixels() == enabledStatus);
    tap(width / 2, y, true);
    main_handler(EVT_NEXTPAGE, 0, 0);
    CHECK(view.getCurPage() == page + 1);
    tap(width / 2, y, true);
    tap(x, y);
    CHECK(view.getCurPage() == page + 2);

    tap(x, 150);
    tap(x, y);
    CHECK(view.getCurPage() == page + 2);
    tap(x, 150);
    tap(x, y);
    CHECK(view.getCurPage() == page + 3);
    props->setString(shortAction, oldShort);
    props->setString(longAction, oldLong);
}

static void checkRotation(CRPocketBookWindowManager &wm, CRPocketBookDocView &reader)
{
    reader.getProps()->setInt(PROP_POCKETBOOK_ROTATE_MODE, PB_ROTATE_MODE_360);
    const int before = fullUpdates;
    const int softBefore = softUpdates;
    main_handler(EVT_ORIENTATION, ROTATE90, 0);
    advanceRotation(300);
    main_handler(EVT_ORIENTATION, ROTATE90, 0);
    advanceRotation(399);
    CHECK(panelOrientation == ROTATE0 && fullUpdates == before);
    advanceRotation(400);
    CHECK(panelOrientation == ROTATE90 && wm.getScreen()->getWidth() == 1448);
    wm.processPostedEvents();
    CHECK(fullUpdates == before + 1 && softUpdates == softBefore);
    puts("Repeated landscape event at 300 ms: rotation at 400 ms, one full refresh");

    const int rotated = fullUpdates;
    main_handler(EVT_ORIENTATION, ROTATE0, 0);
    advanceRotation(799);
    main_handler(EVT_ORIENTATION, ROTATE90, 0);
    advanceRotation(800);
    CHECK(panelOrientation == ROTATE90 && fullUpdates == rotated);

    main_handler(EVT_ORIENTATION, ROTATE0, 0);
    advanceRotation(1000);
    main_handler(EVT_ORIENTATION, ROTATE180, 0);
    advanceRotation(1200);
    CHECK(panelOrientation == ROTATE90 && fullUpdates == rotated);
    active = false;
    advanceRotation(1400);
    active = true;
    CHECK(panelOrientation == ROTATE90 && fullUpdates == rotated);

    main_handler(EVT_ORIENTATION, ROTATE0, 0);
    reader.covered();
    advanceRotation(1800);
    CHECK(panelOrientation == ROTATE90 && fullUpdates == rotated);
    CHECK(timers.count(paused_rotate_timer) == 0);
    puts("Canceled rotations for transient and superseded orientations, inactive task and covered reader");

    const int submissions = fullUpdates + softUpdates;
    main_handler(EVT_ORIENTATION, ROTATE270, 0);
    CHECK(panelOrientation == ROTATE270 && wm.getScreen()->getWidth() == 1448);
    wm.processPostedEvents();
    CHECK(fullUpdates + softUpdates == submissions + 1);
}

static void checkTouchFeedback(CRPocketBookWindowManager &wm, CRPocketBookDocView &reader)
{
    auto &view = *reader.getDocView();
    auto props = reader.getProps();
    const char *action = PROP_TAP_ZONE_ACTION "5";
    const auto oldAction = props->getStringDef(action);
    const auto oldStatus = props->getStringDef(PROP_STATUS_LINE);
    props->setString(action, "PB_TOGGLE_TOUCH_INPUT");
    view.propApply(lString8(PROP_STATUS_LINE), lString32(U"2"));
    CHECK(view.getPageHeaderHeight() == 0);

    const auto pixels = [&] {
        auto canvas = wm.getScreen()->getCanvas();
        return std::string(reinterpret_cast<const char *>(canvas->GetScanLine(0)),
                           canvas->GetRowSize() * canvas->GetHeight());
    };
    const auto tap = [&](int x) {
        const int y = wm.getScreen()->getHeight() / 2;
        main_handler(EVT_POINTERDOWN, x, y);
        main_handler(EVT_POINTERUP, x, y);
    };
    const auto toggle = [&] {
        tap(wm.getScreen()->getWidth() / 2);
        CHECK(timers.count(touch_feedback_timer) == 1);
    };
    const auto expire = [&] {
        nowMs = timers.at(touch_feedback_timer);
        timers.erase(touch_feedback_timer);
        touch_feedback_timer();
    };

    reader.dismissTouchFeedback();
    reader.setDirty();
    wm.update(false);
    const auto landscape = pixels();
    const int page = view.getCurPage();
    toggle();
    CHECK(pixels() != landscape);
    tap(wm.getScreen()->getWidth() - 150);
    CHECK(view.getCurPage() == page);
    expire();
    CHECK(pixels() == landscape);

    main_handler(EVT_ORIENTATION, ROTATE0, 0);
    advanceRotation(nowMs + 400);
    CHECK(panelOrientation == ROTATE0 && view.getPageHeaderHeight() == 0);
    const auto portrait = pixels();
    toggle();
    const auto unlocked = pixels();
    CHECK(unlocked != portrait);
    expire();
    CHECK(pixels() == portrait);
    toggle();
    CHECK(pixels() != portrait && pixels() != unlocked);
    enterStandByMode();
    CHECK(isStandByMode && timers.count(touch_feedback_timer) == 0);
    main_handler(EVT_POINTERUP, 0, 0);
    CHECK(!isStandByMode && pixels() == portrait);
    const int wakePage = view.getCurPage();
    tap(wm.getScreen()->getWidth() - 150);
    CHECK(view.getCurPage() == wakePage);
    toggle();
    CHECK(pixels() == unlocked);
    expire();
    CHECK(pixels() == portrait);

    view.propApply(lString8(PROP_STATUS_LINE), oldStatus);
    props->setString(action, oldAction);
    reader.setDirty();
    wm.update(false);
    puts("Touch lock feedback clears with the status bar hidden and the gesture unlocks after rotation and wake");
}

static double submitSearch(CRPocketBookDocView &reader, const char *query)
{
    CHECK(reader.onCommand(MCMD_SEARCH, 0));
    CHECK(keyboardCallback);
    auto callback = keyboardCallback;
    keyboardCallback = nullptr;
    char text[64];
    std::snprintf(text, sizeof(text), "%s", query);
    const auto start = Clock::now();
    callback(text);
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

static bool searchPending()
{
    return timers.count(CRPocketBookSearchWindow::searchTimer) != 0;
}

static int finishSearch(double *longestPendingSlice = nullptr)
{
    int slices = 0;
    while (searchPending()) {
        CHECK(++slices < 1500);
        auto timer = timers.find(CRPocketBookSearchWindow::searchTimer);
        nowMs = timer->second;
        timers.erase(timer);
        const int submissions = fullUpdates + softUpdates;
        const auto start = Clock::now();
        CRPocketBookSearchWindow::searchTimer();
        if (searchPending()) {
            CHECK(fullUpdates + softUpdates == submissions);
            if (longestPendingSlice)
                *longestPendingSlice = std::max(*longestPendingSlice,
                    std::chrono::duration<double, std::milli>(Clock::now() - start).count());
        }
    }
    return slices;
}

static void tapSearchButton(int index)
{
    auto *window = CRPocketBookSearchWindow::top();
    CHECK(window);
    const lvRect bar = window->getRect();
    const int x = bar.left + bar.width() * (2 * index + 1) / 6;
    const int y = bar.top + bar.height() / 2;
    main_handler(EVT_POINTERDOWN, x, y);
    main_handler(EVT_POINTERUP, x, y);
}

static void checkSearch(CRPocketBookWindowManager &wm, CRPocketBookDocView &reader, const char *epub)
{
    auto &view = *reader.getDocView();
    CHECK(view.LoadDocument(epub));
    CHECK(view.getDocFormat() == doc_format_epub);
    reader.setDirty();
    wm.update(true);
    CHECK(view.getPageCount() >= 500);
    const int startPage = view.getCurPage();
    const auto &highlights = view.getDocument()->getSelections();
    const double submission = submitSearch(reader, "absent from this EPUB");
    CHECK(searchPending() && CRPocketBookSearchWindow::top());
    CHECK(view.getCurPage() == startPage && highlights.empty());
    double longestPendingSlice = 0;
    const int missSlices = finishSearch(&longestPendingSlice);
    CHECK(missSlices > 1);
    CHECK(wm.getTopVisibleWindow() == &reader && noMatchMessages == 1);
    CHECK(view.getCurPage() == startPage && highlights.empty());

    submitSearch(reader, "absent from this EPUB");
    CHECK(searchPending());
    tapSearchButton(2); // Cancel while the original page is still displayed.
    CHECK(!searchPending() && wm.getTopVisibleWindow() == &reader);
    CRPocketBookSearchWindow::searchTimer(); // A stale timer must have no effect.
    CHECK(view.getCurPage() == startPage && highlights.empty() && noMatchMessages == 1);

    submitSearch(reader, "absent from this EPUB");
    CHECK(searchPending());
    main_handler(EVT_KEYPRESS, IV_KEY_BACK, 0);
    CHECK(!searchPending() && wm.getTopVisibleWindow() == &reader && noMatchMessages == 1);
    submitSearch(reader, "absent from this EPUB");
    CHECK(searchPending());
    main_handler(EVT_HIDE, 0, 0);
    CHECK(!searchPending() && wm.getTopVisibleWindow() == &reader && noMatchMessages == 1);
    submitSearch(reader, "absent from this EPUB");
    CHECK(searchPending());
    view.requestRender();
    CHECK(finishSearch() == 1); // The saved cursor belongs to the old layout.
    CHECK(wm.getTopVisibleWindow() == &reader && noMatchMessages == 1);

    submitSearch(reader, "search beacon");
    finishSearch();
    CHECK(CRPocketBookSearchWindow::top() && highlights.length() == 1);
    const int first = view.getCurPage();
    const auto firstMatch = highlights[0]->getStart();
    tapSearchButton(2); // Next, across the book.
    CHECK(searchPending() && view.getCurPage() == first && highlights.length() == 1);
    tapSearchButton(2); // Cancel the next-match scan, keeping the previous hit.
    CHECK(!searchPending() && CRPocketBookSearchWindow::top());
    CHECK(view.getCurPage() == first && highlights[0]->getStart() == firstMatch);
    tapSearchButton(2);
    CHECK(finishSearch() > 1);
    const int last = view.getCurPage();
    CHECK(last > first + 100 && highlights.length() == 1);
    tapSearchButton(0);
    CHECK(finishSearch() > 1);
    CHECK(view.getCurPage() == first && highlights[0]->getStart() == firstMatch);
    tapSearchButton(0); // Wrap backward from the first hit to the last.
    finishSearch();
    CHECK(view.getCurPage() == last && noMatchMessages == 1);
    tapSearchButton(1);
    CHECK(wm.getTopVisibleWindow() == &reader && highlights.empty());
    printf("%d-page EPUB: no-match submit %.2f ms with simulated keyboard and display, "
           "%d timer slices, longest pending slice %.2f ms. "
           "Touch/key cancellation, hide, reflow, forward/reverse and wrap passed.\n",
           view.getPageCount(), submission, missSlices, longestPendingSlice);
}

static void checkSearchResults(CRPocketBookWindowManager &wm, CRPocketBookDocView &reader)
{
    lString8 book("<FictionBook><body><section><title><p>First chapter</p></title>"
                  "<p>The river lantern lit the landing.</p>");
    for (int i = 0; i < 80; ++i)
        book << "<p>The keeper walked the length of the shore and marked the tide.</p>";
    book << "</section><section><title><p>Second chapter</p></title>";
    for (int i = 0; i < 36; ++i)
        book << "<p>Watch " << lString8::itoa(i) << ". A distant river lantern marked the bridge.</p>";
    book << "</section></body></FictionBook>";
    auto &view = *reader.getDocView();
    CHECK(view.LoadDocument(LVCreateStringStream(book), U"search-results.fb2"));
    reader.setDirty();
    wm.update(true);
    submitSearch(reader, "river lantern");
    finishSearch();
    const int first = view.getCurPage();
    const auto anchor = view.getBookmark().toString();
    auto &selection = view.getDocument()->getSelections();
    CHECK(selection.length() == 1);
    const auto highlight = selection[0]->getStart();
    const int history = view.getNavigationHistory().backCount();
    const auto tap = [](int x, int y) {
        main_handler(EVT_POINTERDOWN, x, y);
        main_handler(EVT_POINTERUP, x, y);
    };
    const auto openResults = [&] {
        auto *window = CRPocketBookSearchWindow::top();
        CHECK(window);
        const lvRect bar = window->getRect();
        tap(bar.left + bar.width() * 3 / 8, bar.top + bar.height() / 2);
        auto *results = CRPocketBookSearchResultsWindow::top();
        CHECK(results && timers.count(CRPocketBookSearchResultsWindow::resultsTimer));
        CHECK(view.getCurPage() == first && view.getBookmark().toString() == anchor);
        return results;
    };
    const auto advance = [] {
        auto timer = timers.find(CRPocketBookSearchResultsWindow::resultsTimer);
        CHECK(timer != timers.end());
        nowMs = timer->second;
        timers.erase(timer);
        CRPocketBookSearchResultsWindow::resultsTimer();
    };
    auto *results = openResults();
    for (int i = 0; i < 100 && results->getItems()[0]->getLabel() != U"First chapter"; ++i)
        advance();
    CHECK(results->getItems()[0]->getLabel() == U"First chapter");
    CHECK(results->getItems()[0]->getSubmenuValue().pos(U"river lantern lit the landing") >= 0);
    CHECK(results->getItems().length() < 37); // The first batch is visible before the full scan.
    lvRect title;
    CHECK(results->getTitleRect(title));
    tap(title.left + 45, title.top + title.height() / 2);
    CHECK(CRPocketBookSearchWindow::top() && !timers.count(CRPocketBookSearchResultsWindow::resultsTimer));
    CRPocketBookSearchResultsWindow::resultsTimer();
    CHECK(view.getCurPage() == first && view.getBookmark().toString() == anchor);
    CHECK(selection.length() == 1 && selection[0]->getStart() == highlight);
    CHECK(view.getNavigationHistory().backCount() == history);

    results = openResults();
    for (int i = 0; timers.count(CRPocketBookSearchResultsWindow::resultsTimer); ++i) {
        CHECK(i < 100);
        advance();
    }
    CHECK(results->getItems().length() == 37);
    auto *second = dynamic_cast<CRSearchResultItem *>(results->getItems()[1]);
    CHECK(second && second->getLabel() == U"Second chapter");
    CHECK(second->getSubmenuValue().pos(U"river lantern marked the bridge") >= 0);
    CHECK(second->result().page > first && view.getCurPage() == first);
    const int destination = second->result().page;
    const lString32 position = second->result().position;
    lvRect client;
    CHECK(results->getClientRect(client));
    tap(client.left + client.width() / 2, client.top + results->getMaxItemSize().y * 3 / 2);
    CHECK(CRPocketBookSearchWindow::top() && view.getCurPage() == destination);
    CHECK(selection.length() == 1 && selection[0]->getStart().toString() == position);
    tapSearchButton(0);
    finishSearch();
    CHECK(view.getCurPage() == first);
    tapSearchButton(1);
    CHECK(wm.getTopVisibleWindow() == &reader);
    puts("PASS: progressive in-book results, chapter names and snippets, touch jump, Previous, and position-preserving cancel");
}

class TestDictionaryDialog : public CRPbDictionaryDialog {
public:
    using CRPbDictionaryDialog::CRPbDictionaryDialog;
    CRPbDictionaryView &dictionary() { return *_dictView; }
    ldomXPointer selectedWord() const
    {
        auto *word = _wordSelector ? _wordSelector->getSelectedWord() : nullptr;
        return word ? word->getWord().getStartXPointer() : ldomXPointer();
    }
};

static void checkDictionaryPanelSize(CRPocketBookWindowManager &wm, CRPocketBookDocView &reader,
                                     const lString32 &folder, const std::string &mode)
{
    const auto settings = folder + U"/dictionary-panel.ini";
    const bool first = mode == "expand-dictionary";
    if (first)
        CHECK(LVWriteFileAtomic(settings, LVCreateStringStream(lString8(
            PROP_FONT_FACE "=DejaVu Sans\n" PROP_FONT_SIZE "=34\n")), false));
    CHECK(reader.loadSettings(settings));
    auto props = reader.getProps();
    props->setString(PROP_POCKETBOOK_DICT, U"Test dictionary (StarDict)");
    props->setBool(PROP_POCKETBOOK_DICT_TOOLBAR, false);
    props->setInt(PROP_POCKETBOOK_ROTATE_MODE, PB_ROTATE_MODE_360);

    lString8 book("<FictionBook><body><section><p>The harbor at dusk.</p>"
                  "<p>anchor holds the ship fast when the wind blows.</p>");
    for (int i = 0; i < 80; ++i)
        book << "<p>There are boats along both sides of the quay.</p>";
    book << "</section></body></FictionBook>";
    auto &view = *reader.getDocView();
    view.setCallback(nullptr);
    CHECK(view.LoadDocument(LVCreateStringStream(book), U"dictionary-panel-size.fb2"));
    wm.activateWindow(&reader);
    wm.update(true);

    ldomXPointerEx text(ldomXPointer(view.getDocument()->getRootNode(), 0));
    while (text.nextVisibleText() && !text.getNode()->getText().startsWith(U"anchor holds")) {}
    CHECK(!text.isNull() && text.getNode()->getText().startsWith(U"anchor holds"));
    const ldomXPointer word(text.getNode(), 0);
    auto point = ldomXPointer(text.getNode(), 3).toPoint();

    TestDictionaryDialog panel(&wm, &reader, lString8());
    auto &dictionary = panel.dictionary();
    auto *proxy = new CRPbDictionaryProxyWindow(&panel);
    wm.activateWindow(proxy);
    proxy->startWordSelection(point);
    wm.processPostedEvents();
    auto &article = *dictionary.getDocView();
    CHECK(article.getDocument()->getRootNode()->getText().startsWith(U"anchor"));

    const auto wordIsVisible = [&] {
        lvRect position;
        CHECK(panel.selectedWord() == word && view.getCursorRect(word, position));
        const auto bounds = dictionary.getRect();
        CHECK(bounds.top >= position.bottom || bounds.bottom <= position.top);
        CHECK(bounds.left == 0 && bounds.right == wm.getScreen()->getWidth());
        CHECK(bounds.top >= 0 && bounds.bottom <= wm.getScreen()->getHeight());
    };
    const auto tapResize = [&] {
        lvRect title;
        CHECK(dictionary.getTitleRect(title));
        const auto button = dictview::Header(title, false, true).buttons[PB_DICT_RESIZE];
        const auto point = lvPoint((button.left + button.right) / 2, (button.top + button.bottom) / 2);
        CHECK(wm.onTouch(point.x, point.y, CRTOUCH_DOWN));
        wm.processPostedEvents();
        CHECK(wm.onTouch(point.x, point.y, CRTOUCH_UP));
        wm.processPostedEvents();
        CHECK(wm.getTopVisibleWindow() == proxy);
        wordIsVisible();
    };
    wordIsVisible();
    CHECK(dictionary.isExpanded() == (mode == "collapse-dictionary"));
    CHECK((dictionary.getRect().height() > wm.getScreen()->getHeight() / 2) == dictionary.isExpanded());
    if (first) {
        const int compactHeight = dictionary.getRect().height();
        article.setFontSize(42);
        article.checkRender();
        CHECK(article.getPageCount() >= 4);
        CHECK(article.goToPage(2));
        const auto definition = article.getBookmark();
        CHECK(!definition.isNull());
        const auto samePassage = [&] {
            const int page = article.getCurPage();
            const int anchor = article.getBookmarkPage(definition);
            CHECK(anchor >= page && anchor < page + article.getVisiblePageCount());
            CHECK(article.getDocument()->getRootNode()->getText().startsWith(U"anchor"));
            wordIsVisible();
        };
        tapResize();
        CHECK(dictionary.isExpanded() && dictionary.getRect().height() > compactHeight);
        samePassage();
        main_handler(EVT_ORIENTATION, ROTATE270, 0);
        advanceRotation(nowMs + 400);
        CHECK(wm.getScreen()->getWidth() > wm.getScreen()->getHeight());
        samePassage();
        main_handler(EVT_ORIENTATION, ROTATE0, 0);
        advanceRotation(nowMs + 400);
        CHECK(wm.getScreen()->getWidth() < wm.getScreen()->getHeight());
        samePassage();
        tapResize();
        CHECK(!dictionary.isExpanded() && dictionary.getRect().height() == compactHeight);
        CHECK(article.getBookmark() == definition);
        tapResize();
        CHECK(dictionary.isExpanded());
        puts("PASS: Expand and Collapse keep the same selected word and definition passage through resizing and rotation");
    } else if (mode == "collapse-dictionary") {
        tapResize();
        CHECK(!dictionary.isExpanded());
        puts("PASS: dictionary panel opens expanded in an independent process");
    } else {
        puts("PASS: dictionary panel opens compact after restart");
    }
    CHECK(proxy->onCommand(MCMD_CANCEL, 0));
}

static void checkDictionaryScrolling(CRPocketBookWindowManager &wm, CRPocketBookDocView &reader)
{
    reader.getProps()->setString(PROP_POCKETBOOK_DICT, U"Test dictionary (StarDict)");
    reader.getProps()->setBool(PROP_POCKETBOOK_DICT_TOOLBAR, false);
    TestDictionaryDialog panel(&wm, &reader, lString8());
    auto &dictionary = panel.dictionary();
    lvRect bounds = wm.getScreen()->getRect();
    bounds.top = bounds.bottom - 330;
    dictionary.setRect(bounds);
    dictionary.reconfigure(0);
    dictionary.translate(U"anchor");
    dictionary.getDocView()->setFontSize(34);
    dictionary.draw();

    lvRect title, client;
    CHECK(dictionary.getTitleRect(title) && dictionary.getClientRect(client));
    const dictview::Header header(title, false, true);
    const int rows = dictview::Entries(client).count;
    CHECK(rows > 1 && rows < 8);
    const auto tap = [&](const lvRect &rect) {
        const int x = (rect.left + rect.right) / 2, y = (rect.top + rect.bottom) / 2;
        CHECK(!rect.isEmpty());
        CHECK(panel.onTouchEvent(x, y, CRTOUCH_DOWN));
        CHECK(panel.onTouchEvent(x, y, CRTOUCH_UP));
    };
    const auto swipe = [&](bool forward) {
        const int x = client.left + 40;
        const int top = client.top + 30, bottom = client.bottom - 30;
        CHECK(panel.onTouchEvent(x, forward ? bottom : top, CRTOUCH_DOWN));
        CHECK(panel.onTouchEvent(x, forward ? top : bottom, CRTOUCH_MOVE));
        CHECK(panel.onTouchEvent(x, forward ? top : bottom, CRTOUCH_UP));
    };
    auto &article = *dictionary.getDocView();
    CHECK(article.getPageMargins().right >= dictview::Scrollbar::gutterWidth);
    CHECK(article.getPageCount() > 1 && article.getCurPage() == 0);
    swipe(true);
    CHECK(article.getCurPage() == 1 && !dictionary.isArticleListActive());
    const dictview::Scrollbar secondPage(client, 1, article.getPageCount(), 1);
    tap(lvRect(secondPage.hitArea.left, client.top, secondPage.hitArea.right, secondPage.track.top));
    CHECK(article.getCurPage() == 0);
    const dictview::Scrollbar firstPage(client, 0, article.getPageCount(), 1);
    const int thumbX = (firstPage.thumb.left + firstPage.thumb.right) / 2;
    const int thumbY = (firstPage.thumb.top + firstPage.thumb.bottom) / 2;
    CHECK(panel.onTouchEvent(thumbX, thumbY, CRTOUCH_DOWN));
    CHECK(article.getCurPage() == 0);
    CHECK(panel.onTouchEvent(thumbX, firstPage.hitArea.bottom, CRTOUCH_MOVE));
    CHECK(panel.onTouchEvent(thumbX, firstPage.hitArea.bottom, CRTOUCH_UP));
    CHECK(article.getCurPage() == article.getPageCount() - 1);
    CHECK(!dictionary.hasCapturedTouch());

    const lvRect firstRow = dictview::Entries(client).row(0);
    const auto checkWord = [&](int index) {
        char expected[16];
        std::snprintf(expected, sizeof(expected), "word%02d", index);
        CHECK(!dictionary.isArticleListActive());
        CHECK(article.getDocument()->getRootNode()->getText().startsWith(Utf8ToUnicode(expected)));
    };
    tap(header.buttons[PB_DICT_ARTICLE_LIST]);
    CHECK(dictionary.isArticleListActive());
    swipe(true);
    tap(firstRow);
    checkWord(rows - 1);

    dictionary.translate(U"anchor");
    tap(header.buttons[PB_DICT_ARTICLE_LIST]);
    CHECK(panel.onCommand(DCMD_PAGEDOWN, 0));
    const dictview::Scrollbar entries(client, true, true);
    tap(lvRect(entries.hitArea.left, client.top, entries.hitArea.right, entries.track.top));
    tap(firstRow);
    CHECK(!dictionary.isArticleListActive());
    CHECK(article.getDocument()->getRootNode()->getText().startsWith(U"anchor"));

    const auto dragScrollbar = [&](const dictview::Scrollbar &bar, int targetY) {
        const int x = (bar.thumb.left + bar.thumb.right) / 2;
        const int y = (bar.thumb.top + bar.thumb.bottom) / 2;
        CHECK(panel.onTouchEvent(x, y, CRTOUCH_DOWN));
        CHECK(panel.onTouchEvent(x, targetY, CRTOUCH_MOVE));
        CHECK(panel.onTouchEvent(x, targetY, CRTOUCH_UP));
        CHECK(!dictionary.hasCapturedTouch());
    };
    tap(header.buttons[PB_DICT_ARTICLE_LIST]);
    const dictview::Scrollbar firstEntries(client, false, true);
    dragScrollbar(firstEntries, firstEntries.track.bottom);
    tap(firstRow);
    checkWord(rows - 1);

    dictionary.translate(U"word");
    CHECK(dictionary.isArticleListActive());
    const dictview::Scrollbar suggestions(client, 0, 8, rows);
    dragScrollbar(suggestions, suggestions.hitArea.bottom);
    tap(firstRow);
    checkWord((8 - 1) / rows * rows);

    dictionary.translate(U"word");
    const dictview::Scrollbar secondSuggestions(client, rows, 8, rows);
    tap(secondSuggestions.thumb);
    swipe(false);
    tap(firstRow);
    checkWord(0);
    puts("PASS: definition scrolling, entry browsing, and suggestion scrolling open the expected words");
}

class TestDictionaryReader : public CRPocketBookDocView {
public:
    using CRPocketBookDocView::CRPocketBookDocView;
    void setBookForDictionary(const lString32 &name) { _fileName = name; }
};

static void checkProgressiveDictionaryLookup(CRPocketBookWindowManager &wm, TestDictionaryReader &reader)
{
    reader.getProps()->setString(PROP_POCKETBOOK_DICT, U"Preferred definitions (StarDict)");
    TestDictionaryDialog panel(&wm, &reader, lString8());
    auto &dictionary = panel.dictionary();
    const auto text = [&] { return dictionary.getDocView()->getDocument()->getRootNode()->getText(); };
    dictionary.translate(U"combined");
    const auto complete = text();
    CHECK(complete.pos(U"Preferred definition.") >= 0);
    CHECK(complete.pos(U"Second definition.") > complete.pos(U"Preferred definition."));

    auto *proxy = new CRPbDictionaryProxyWindow(&panel);
    wm.activateWindow(proxy);
    const auto tick = [&] {
        CHECK(timers.count(dictionaryLookupTimer) == 1);
        nowMs = timers.at(dictionaryLookupTimer);
        timers.erase(dictionaryLookupTimer);
        dictionaryLookupTimer();
    };
    const auto finish = [&] {
        int slices = 0;
        while (timers.count(dictionaryLookupTimer)) {
            CHECK(++slices < 32);
            tick();
        }
        CHECK(slices > 0);
    };
    dictionary.translate(U"combined");
    const auto preview = text();
    CHECK(preview.pos(U"Preferred definition.") >= 0 && preview.pos(U"Second definition.") < 0);
    CHECK(timers.count(dictionaryLookupTimer) == 1);
    active = false;
    tick();
    active = true;
    CHECK(text() == preview);
    finish();
    CHECK(text() == complete);

    dictionary.translate(U"secondary");
    CHECK(text().pos(U"Searching...") >= 0);
    dictionary.translate(U"primary");
    CHECK(text().pos(U"Only in the preferred dictionary.") >= 0);
    finish();
    CHECK(text().pos(U"Only in the preferred dictionary.") >= 0);
    CHECK(text().pos(U"Only in the other dictionary.") < 0);

    dictionary.translate(U"combined");
    dictionary.setCurItem(PB_DICT_SELECT);
    CHECK(dictionary.onCommand(MCMD_OK, 0));
    auto *chooser = dynamic_cast<CRMenu *>(wm.getTopVisibleWindow());
    CHECK(chooser);
    tick();
    CHECK(wm.getTopVisibleWindow() == chooser && text() == preview);
    chooser->closeMenu(0);
    finish();
    CHECK(text() == complete);

    dictionary.translate(U"primary");
    dictionary.translate(U"combined");
    CHECK(timers.count(dictionaryLookupTimer) == 1);
    CHECK(proxy->onCommand(MCMD_CANCEL, 0));
    CHECK(timers.count(dictionaryLookupTimer) == 0 && wm.getTopVisibleWindow() == &reader);
    puts("PASS: early dictionary definition, ordered completion, replacement query and cancellation");
}

static void checkMergedDictionaryLookup(CRPocketBookWindowManager &wm, TestDictionaryReader &reader)
{
    reader.getProps()->setString(PROP_POCKETBOOK_DICT, U"Preferred definitions (StarDict)");
    TestDictionaryDialog panel(&wm, &reader, lString8());
    auto &dictionary = panel.dictionary();
    dictionary.translate(U"combined");
    auto text = [&] { return dictionary.getDocView()->getDocument()->getRootNode()->getText(); };
    const lString32 combined = text();
    const int first = combined.pos(U"Preferred definition.");
    const int firstLabel = combined.pos(U"Preferred definitions (StarDict)");
    const int second = combined.pos(U"Second definition.");
    const int secondLabel = combined.pos(U"Other <dictionary> & notes (StarDict)");
    CHECK(firstLabel >= 0 && first > firstLabel && secondLabel > first && second > secondLabel);
    LVDocView *article = dictionary.getDocView();
    article->setFontSize(34);
    dictionary.draw();
    CHECK(article->getPageCount() > 1);
    const auto firstPage = article->getPageDocumentRange(0);
    CHECK(!firstPage.isNull() && firstPage->getRangeText().pos(U"Preferred definitions (StarDict)") >= 0);
    auto tapEntries = [&](bool toolbar) {
        reader.getProps()->setBool(PROP_POCKETBOOK_DICT_TOOLBAR, toolbar);
        dictionary.setRect(dictionary.getRect());
        dictionary.reconfigure(0);
        dictionary.draw();
        lvRect title;
        CHECK(dictionary.getTitleRect(title));
        const auto button = dictview::Header(title, toolbar, true).buttons[PB_DICT_ARTICLE_LIST];
        const int x = (button.left + button.right) / 2;
        const int y = (button.top + button.bottom) / 2;
        CHECK(!dictionary.isArticleListActive());
        CHECK(panel.onTouchEvent(x, y, CRTOUCH_DOWN));
        CHECK(panel.onTouchEvent(x, y, CRTOUCH_UP));
        CHECK(dictionary.isArticleListActive());
    };
    tapEntries(false);
    CHECK(dictionary.onCommand(PB_CMD_DOWN, 0));
    CHECK(dictionary.onCommand(MCMD_OK, 0));
    CHECK(text().pos(U"Only in the preferred dictionary.") >= 0);

    dictionary.translate(U"combined");
    tapEntries(true);
    // Two rows from the preferred dictionary, followed by the other dictionary's previous word.
    CHECK(dictionary.onCommand(PB_CMD_DOWN, 0));
    CHECK(dictionary.onCommand(PB_CMD_DOWN, 0));
    CHECK(dictionary.onCommand(MCMD_OK, 0));
    CHECK(text().pos(U"Previous word in the other dictionary.") >= 0);

    dictionary.translate(U"combined");
    tapEntries(false);
    for (int i = 0; i < 3; ++i)
        CHECK(dictionary.onCommand(PB_CMD_DOWN, 0));
    CHECK(dictionary.onCommand(MCMD_OK, 0));
    CHECK(text().pos(U"Second definition.") >= 0 && text().pos(U"Preferred definition.") < 0);

    dictionary.translate(U"secondary");
    CHECK(text().pos(U"Only in the other dictionary.") >= 0);
    tapEntries(true);
    CHECK(dictionary.onCommand(PB_CMD_UP, 1));
    CHECK(dictionary.onCommand(MCMD_OK, 0));
    CHECK(text().pos(U"Second definition.") >= 0);

    dictionary.translate(U"primary");
    CHECK(text().pos(U"Only in the preferred dictionary.") >= 0);
    dictionary.translate(U"combined");
    const auto restored = text();
    const int preferred = restored.pos(U"Preferred definition.");
    CHECK(preferred >= 0 && preferred < restored.pos(U"Second definition."));

    dictionary.translate(U"missing");
    CHECK(!dictionary.isArticleListActive());

    reader.setBookForDictionary(lString32(U"dictionary-source-test.fb2"));
    reader.getProps()->setString(reader.bookDictionaryKey().c_str(), U"Preferred definitions (StarDict)");
    dictionary.prepareBookDictionary();
    dictionary.translate(U"combined");
    dictionary.setCurItem(PB_DICT_SELECT);
    CHECK(dictionary.onCommand(MCMD_OK, 0));
    auto *chooser = dynamic_cast<CRMenu *>(wm.getTopVisibleWindow());
    CHECK(chooser && chooser->getItems()[0]->getLabel() == U"Dictionary sources");
    CHECK(chooser->onCommand(MCMD_SELECT_1, 0));
    auto *sources = dynamic_cast<CRMenu *>(wm.getTopVisibleWindow());
    CHECK(sources && sources != chooser);
    const auto selectSource = [&](const lString32 &name) {
        int position = 0;
        auto &items = sources->getItems();
        while (position < items.length() && items[position]->getLabel() != name) ++position;
        CHECK(position < items.length() && position < 8);
        CHECK(sources->onCommand(MCMD_SELECT_1 + position, 0));
        auto *actions = dynamic_cast<CRMenu *>(wm.getTopVisibleWindow());
        CHECK(actions && actions != sources);
        return actions;
    };
    const lString32 otherName = dictview::name(lString32(U"Other <dictionary> & notes (StarDict)"));
    const lString32 preferredName = dictview::name(lString32(U"Preferred definitions (StarDict)"));
    for (int move = 0; move < sources->getItems().length() && sources->getItems()[0]->getLabel() != otherName; ++move) {
        auto *actions = selectSource(otherName);
        CHECK(actions->onCommand(MCMD_SELECT_2, 0)); // Move up.
        CHECK(wm.getTopVisibleWindow() == sources);
    }
    CHECK(sources->getItems()[0]->getLabel() == otherName);
    CHECK(text().pos(U"Preferred definition.") >= 0 &&
          text().pos(U"Preferred definition.") < text().pos(U"Second definition."));
    auto *actions = selectSource(preferredName);
    CHECK(actions->onCommand(MCMD_SELECT_1, 0)); // Disable the preferred source.
    CHECK(text().pos(U"Preferred definition.") < 0 && text().pos(U"Second definition.") >= 0);
    actions = selectSource(preferredName);
    CHECK(actions->onCommand(MCMD_SELECT_1, 0)); // Re-enable without reselecting it for the book.
    CHECK(text().pos(U"Preferred definition.") >= 0 &&
          text().pos(U"Preferred definition.") < text().pos(U"Second definition."));
    chooser->closeMenu(0);
    reader.setBookForDictionary(lString32());
    CHECK(unlink(dictionarySourcesPath) == 0);
    puts("PASS: dictionary source menu ordering, disabled lookup and restored book preference");
    reader.getProps()->setBool(PROP_POCKETBOOK_DICT_TOOLBAR, false);
}

static void checkCustomTapActions(CRPocketBookWindowManager &wm, CRPocketBookDocView &reader)
{
    LVDocView &view = *reader.getDocView();
    lString8 book("<FictionBook><body>");
    for (int chapter = 1; chapter <= 3; ++chapter) {
        book << "<section><title><p>Chapter " << chapter << "</p></title>";
        for (int paragraph = 0; paragraph < 80; ++paragraph)
            book << "<p>Text of paragraph " << paragraph << ".</p>";
        book << "</section>";
    }
    book << "</body></FictionBook>";
    CHECK(view.LoadDocument(LVCreateStringStream(book), U"navigation-taps.fb2"));
    reader.setDirty();
    wm.update(true);

    CRPropRef props = reader.getProps();
    props->setString(PROP_TAP_ZONE_ACTION "6", "NEXT_CHAPTER");
    props->setString(PROP_TAP_ZONE_ACTION_LONG "4", "PREVIOUS_CHAPTER");
    props->setString(PROP_TAP_ZONE_ACTION "5", "HISTORY_BACK");
    const int width = wm.getScreen()->getWidth();
    const int y = wm.getScreen()->getHeight() / 2;
    auto tap = [y](int x, bool longTap = false) {
        main_handler(EVT_POINTERDOWN, x, y);
        if (longTap)
            main_handler(EVT_POINTERLONG, x, y);
        main_handler(EVT_POINTERUP, x, y);
    };

    tap(width - 150);
    const int secondChapter = view.getCurPage();
    CHECK(secondChapter > 1);
    tap(width - 150);
    const int thirdChapter = view.getCurPage();
    CHECK(thirdChapter > secondChapter + 1 && thirdChapter < view.getPageCount() - 1);
    tap(150, true);
    CHECK(view.getCurPage() == secondChapter);
    tap(width / 2);
    CHECK(view.getCurPage() == thirdChapter);

    props->setString(PROP_TAP_ZONE_ACTION "5", "PB_TOGGLE_BOOKMARK");
    props->setString(PROP_TAP_ZONE_ACTION_LONG "5", "PB_TOGGLE_BOOKMARK");
    CHECK(!view.currentPageIsBookmarked());
    tap(width / 2);
    CHECK(view.currentPageIsBookmarked());
    tap(width / 2, true);
    CHECK(!view.currentPageIsBookmarked() && view.getCurPage() == thirdChapter);

    props->setString(PROP_TAP_ZONE_ACTION "5", "RECENT_BOOKS");
    tap(width / 2);
    auto *recentBooks = dynamic_cast<CRRecentBooksMenu *>(wm.getTopVisibleWindow());
    CHECK(recentBooks);
    CHECK(recentBooks->onCommand(MCMD_CANCEL, 0));
    CHECK(wm.getTopVisibleWindow() == &reader && view.getCurPage() == thirdChapter);
}

static void checkChapterSearch(CRPocketBookWindowManager &wm, CRPocketBookDocView &reader)
{
    lString8 book("<FictionBook><body>");
    for (const char *parent : {"First Part", "Second Part"}) {
        book << "<section><title><p>" << parent << "</p></title>"
                "<section><title><p>Introduction</p></title>";
        for (int i = 0; i < 80; ++i)
            book << "<p>Chapter text " << i << " in " << parent << " fills the pages.</p>";
        book << "</section><section><title><p>Conclusion</p></title>"
                "<p>This heading should remain in the full list.</p></section></section>";
    }
    book << "</body></FictionBook>";
    auto &view = *reader.getDocView();
    CHECK(view.LoadDocument(LVCreateStringStream(book), U"chapter-search.fb2"));
    CHECK(view.goToPage(0));
    reader.setDirty();

    const auto tap = [&](int x, int y) {
        CHECK(wm.onTouch(x, y, CRTOUCH_DOWN));
        wm.processPostedEvents();
        CHECK(wm.onTouch(x, y, CRTOUCH_UP));
        wm.processPostedEvents();
    };
    const auto openContents = [&] {
        CHECK(reader.onCommand(PB_CMD_CONTENTS, 0));
        auto *menu = dynamic_cast<CRTocMenu *>(wm.getTopVisibleWindow());
        CHECK(menu);
        wm.update(true);
        return menu;
    };

    auto *menu = openContents();
    std::vector<lString32> fullList;
    for (int i = 0; i < menu->getItems().length(); ++i)
        fullList.push_back(menu->getItems()[i]->getLabel());
    CHECK(fullList.size() == 6);

    const auto search = [&](const char *query) {
        lvRect header;
        CHECK(menu->getTitleRect(header));
        tap(header.right - 45, header.top + header.height() / 2);
        CHECK(keyboardCallback);
        auto callback = keyboardCallback;
        keyboardCallback = nullptr;
        std::string input = query ? query : "";
        callback(query ? &input[0] : nullptr);
        CHECK(wm.getTopVisibleWindow() == menu);
        CHECK(view.getCurPage() == 0);
    };
    const auto tapRow = [&](int index) {
        lvRect client;
        CHECK(menu->getClientRect(client));
        tap(client.left + client.width() / 2, client.top + menu->getMaxItemSize().y * (2 * index + 1) / 2);
    };

    search("  tRoDuC  ");
    auto &matches = menu->getItems();
    CHECK(matches.length() == 3 && matches[0]->getLabel() == U"Clear chapter search");
    CHECK(matches[1]->getLabel() == U"Introduction" && matches[1]->getSubmenuValue() == U"First Part");
    CHECK(matches[2]->getLabel() == U"Introduction" && matches[2]->getSubmenuValue() == U"Second Part");
    CHECK(matches[1]->getId() < matches[2]->getId());
    const int laterPage = matches[2]->getId() - PB_TOC_SAFE_CMD_RANGE - 1;
    search(nullptr);
    CHECK(matches.length() == 3);
    tapRow(0);
    CHECK(wm.getTopVisibleWindow() == menu && size_t(matches.length()) == fullList.size());
    for (int i = 0; i < matches.length(); ++i)
        CHECK(matches[i]->getLabel() == fullList[i]);

    search("no such chapter");
    CHECK(matches.length() == 2 && matches[1]->getLabel() == U"No matching chapters.");
    tapRow(1);
    CHECK(wm.getTopVisibleWindow() == menu && view.getCurPage() == 0);
    search("intro");
    tapRow(2);
    CHECK(wm.getTopVisibleWindow() == &reader && view.getCurPage() == laterPage);
    puts("PASS: Contents title search, duplicate parent headings, book order, cancel, clear and touch jump");
}

static void checkEpubLandmarks(CRPocketBookWindowManager &wm, CRPocketBookDocView &reader,
                               const char *path, const char *cache)
{
    CHECK(ldomDocCache::init(Utf8ToUnicode(cache), 16 * 1024 * 1024));
    auto &view = *reader.getDocView();
    const auto tap = [&](int x, int y) {
        CHECK(wm.onTouch(x, y, CRTOUCH_DOWN));
        wm.processPostedEvents();
        CHECK(wm.onTouch(x, y, CRTOUCH_UP));
        wm.processPostedEvents();
    };
    const auto openContents = [&] {
        CHECK(reader.onCommand(PB_CMD_CONTENTS, 0));
        auto *menu = dynamic_cast<CRTocMenu *>(wm.getTopVisibleWindow());
        CHECK(menu);
        wm.update(true);
        return menu;
    };
    const auto tapHeader = [&](CRTocMenu &menu, bool right) {
        lvRect header;
        CHECK(menu.getTitleRect(header));
        tap(right ? header.right - 45 : header.left + 45, header.top + header.height() / 2);
    };
    const auto tapRow = [&](CRTocMenu &menu, int index) {
        lvRect client;
        CHECK(menu.getClientRect(client));
        tap(client.left + client.width() / 2, client.top + menu.getMaxItemSize().y * (2 * index + 1) / 2);
    };
    const lChar32 *const headings[] = {U"Start of main text", U"Glossary target heading", U"Index target heading"};
    const lChar32 *const labels[] = {U"Start reading", U"Glossary", U"Index"};
    const auto target = [&](const lChar32 *heading) {
        ldomXPointerEx text(ldomXPointer(view.getDocument()->getRootNode(), 0));
        while (text.nextVisibleText()) {
            if (text.getNode()->getText() == heading)
                return ldomXPointer(text.getNode()->getParentNode(), 0);
        }
        CHECK(false);
        return ldomXPointer();
    };

    view.setFontSize(28);
    CHECK(view.LoadDocument(path));
    CHECK(view.getDocFormat() == doc_format_epub && !view.getDocument()->isTocFromCacheValid());
    CHECK(view.goToPage(0));
    auto *menu = openContents();
    CHECK(menu->getItems().length() == 2);
    CHECK(menu->getItems()[1]->getLabel() == U"Chapter Two");
    tapHeader(*menu, true);
    CHECK(menu->getLabel() == U"Landmarks" && menu->getItems().length() == 3);
    int smallFontPages[3];
    for (int i = 0; i < 3; ++i) {
        CHECK(menu->getItems()[i]->getLabel() == labels[i]);
        smallFontPages[i] = view.getBookmarkPage(target(headings[i]));
    }
    tapHeader(*menu, false);
    CHECK(menu->getLabel() == U"Contents" && menu->getItems().length() == 2);
    tapHeader(*menu, false);
    CHECK(wm.getTopVisibleWindow() == &reader);
    CHECK(view.updateCache() == CR_DONE);

    view.setFontSize(46);
    CHECK(view.LoadDocument(path));
    CHECK(view.getDocument()->isTocFromCacheValid());
    CHECK(view.goToPage(0));
    int previousPage = 0;
    for (int i = 0; i < 3; ++i) {
        auto expected = target(headings[i]);
        const int page = view.getBookmarkPage(expected);
        CHECK(page > previousPage && page != smallFontPages[i]);
        menu = openContents();
        tapHeader(*menu, true);
        CHECK(menu->getItems().length() == 3 && menu->getItems()[i]->getLabel() == labels[i]);
        tapRow(*menu, i);
        CHECK(wm.getTopVisibleWindow() == &reader && view.getCurPage() == page);
        auto *history = view.getCurrentFileHistRecord();
        CHECK(history && history->getLastPos()->getStartPos() == expected.toString());
        previousPage = page;
    }

    menu = openContents();
    CHECK(menu->onCommand(DCMD_BUTTON_PRESSED, BTN_SETTINGS_SEARCH));
    CHECK(keyboardCallback);
    auto callback = keyboardCallback;
    keyboardCallback = nullptr;
    char input[] = "two";
    callback(input);
    CHECK(menu->getItems().length() == 2);
    CHECK(menu->getItems()[0]->getLabel() == U"Clear chapter search");
    CHECK(menu->getItems()[1]->getLabel() == U"Chapter Two");
    tapHeader(*menu, true);
    CHECK(menu->getLabel() == U"Landmarks" && menu->getItems().length() == 3);
    tapHeader(*menu, false);
    CHECK(menu->getLabel() == U"Contents" && menu->getItems().length() == 2);
    CHECK(menu->getItems()[1]->getLabel() == U"Chapter Two");
    tapRow(*menu, 1);
    CHECK(wm.getTopVisibleWindow() == &reader);
    CHECK(view.getCurPage() == view.getBookmarkPage(target(U"Chapter Two heading")));
    puts("PASS: EPUB Contents and Landmarks coexist, cached landmarks jump to their exact targets after reflow, and chapter search still jumps");
}

static void checkPrintedPages(CRPocketBookWindowManager &wm, CRPocketBookDocView &reader)
{
    auto &view = *reader.getDocView();
    const auto selectPageKind = [&](int row) {
        CHECK(reader.onCommand(MCMD_GO_PAGE, 0));
        auto *menu = dynamic_cast<CRReaderMenu *>(wm.getTopVisibleWindow());
        CHECK(menu && menu->getItems().length() == 2);
        CHECK(menu->getItems()[0]->getLabel() == U"Screen page");
        CHECK(menu->getItems()[1]->getLabel() == U"Printed page");
        CHECK(menu->onCommand(MCMD_SELECT_1 + row));
        wm.processPostedEvents();
    };
    selectPageKind(0);
    CHECK(dynamic_cast<CRPocketBookPageSelectorWindow *>(wm.getTopVisibleWindow()));
    CHECK(screenPageCallback);
    auto screenPage = screenPageCallback;
    screenPageCallback = nullptr;
    screenPage(2);
    CHECK(wm.getTopVisibleWindow() == &reader && view.getCurPage() == 1);

    const auto submit = [&](const char *label) {
        lastMessage.clear();
        selectPageKind(1);
        CHECK(keyboardTitle == "Printed page" && keyboardCallback && !(keyboardFlags & KBD_NUMERIC));
        auto callback = keyboardCallback;
        keyboardCallback = nullptr;
        std::string input(label ? label : "");
        callback(label ? &input[0] : nullptr);
        CHECK(wm.getTopVisibleWindow() == &reader);
    };
    const char *const labels[] = {" XII ", "127"};
    const lChar32 *const headings[] = {U"Start of main text", U"Glossary target heading"};
    int previousPages[2] = {-1, -1};
    lString32 anchors[2];
    for (int size : {28, 46}) {
        view.setFontSize(size);
        for (int i = 0; i < 2; ++i) {
            submit(labels[i]);
            CHECK(lastMessage.empty());
            const int page = view.getCurPage();
            CHECK(page != previousPages[i]);
            auto path = view.getCurrentFileHistRecord()->getLastPos()->getStartPos();
            auto anchor = view.getDocument()->createXPointer(path);
            CHECK(!anchor.isNull() && anchor.getNode()->getText(U' ') == headings[i]);
            CHECK(view.getBookmarkPage(anchor) == page);
            if (previousPages[i] < 0)
                anchors[i] = path;
            else
                CHECK(path == anchors[i]);
            previousPages[i] = page;
        }
    }

    const int page = view.getCurPage();
    const int y = view.GetPos();
    const auto anchor = view.getCurrentFileHistRecord()->getLastPos()->getStartPos();
    auto &history = view.getNavigationHistory();
    const int backCount = history.backCount(), forwardCount = history.forwardCount();
    const auto unchanged = [&] {
        CHECK(view.getCurPage() == page && view.GetPos() == y);
        CHECK(view.getCurrentFileHistRecord()->getLastPos()->getStartPos() == anchor);
        CHECK(history.backCount() == backCount && history.forwardCount() == forwardCount);
    };
    submit("2"); // A real screen page that does not appear in the EPUB page list.
    CHECK(lastMessage == "Printed page not found.");
    unchanged();
    submit("128");
    CHECK(lastMessage == "More than one printed page has this label.");
    unchanged();
    submit(nullptr);
    CHECK(lastMessage.empty());
    unchanged();
    puts("PASS: screen page selector, printed Roman and numeric labels after font reflow, and unchanged location on unknown, ambiguous or canceled input");
}

static void checkUnsavedProgress(CRPocketBookWindowManager &wm, CRPocketBookDocView &reader,
                                 const lString32 &directory, bool reopen)
{
    const auto storage = directory + U"/state";
    const auto heldStorage = directory + U"/held-state";
    const auto history = storage + U"/history.xml";
    const auto book = directory + U"/retry.fb2";
    const auto expectedFile = directory + U"/expected.txt";
    const auto write = [](const lString32 &path, const lString8 &text) {
        CHECK(LVWriteFileAtomic(path, LVCreateStringStream(text), false));
    };
    if (!reopen) {
        CHECK(LVCreateDirectory(storage));
        lString8 xml("<FictionBook><body><section>");
        for (int i = 0; i < 250; ++i) {
            if (i == 100)
                xml << "<p>This is the exact marker for the reading position after the retry.</p>";
            xml << "<p>Paragraph " << fmt::decimal(i) << ". This book has several pages to test retries and bookmark recovery.</p>";
        }
        xml << "</section></body></FictionBook>";
        write(book, xml);
    }
    reader.loadSettings(directory + U"/reader.ini");
    reader.getProps()->setInt(PROP_CUSTOM_SYSTEM_THEME, 0);
    auto &view = *reader.getDocView();
    view.setCallback(nullptr);
    view.setDefaultFontFace(lString8("DejaVu Sans"));
    view.setFontSize(36);
    view.propApply(lString8(PROP_STATUS_LINE), U"2");
    CHECK(reader.loadHistory(history) == reopen);
    CHECK(reader.loadDocument(book));
    wm.activateWindow(&reader);
    wm.update(true);
    CHECK(view.getPageHeaderHeight() == 0);

    const auto snapshot = [](CRFileHistRecord &record) {
        const auto *first = record.getShortcutBookmark(1);
        const auto *second = record.getShortcutBookmark(2);
        CHECK(first && second && record.getBookmarks().length() == 2);
        return UnicodeToUtf8(record.getLastPos()->getStartPos() + U"\n" +
            record.getShortcutBookmark(1)->getStartPos() + U"\n" + record.getShortcutBookmark(2)->getStartPos());
    };
    if (reopen) {
        auto expected = LVOpenFileStream(expectedFile.c_str(), LVOM_READ);
        CHECK(!expected.isNull());
        lString8 text;
        text.append(expected->GetSize(), ' ');
        lvsize_t read = 0;
        CHECK(expected->Read(text.modify(), text.length(), &read) == LVERR_OK &&
              read == static_cast<lvsize_t>(text.length()));
        auto *record = view.getCurrentFileHistRecord();
        CHECK(record && snapshot(*record) == text);
        const auto place = view.getDocument()->createXPointer(record->getLastPos()->getStartPos());
        CHECK(!place.isNull() && place.getOffset() == 17);
        CHECK(place.getNode()->getText().startsWith(U"This is the exact marker"));
        CHECK(view.getCurPage() == view.getBookmarkPage(place));
        CHECK(!reader.needsStateRetry());
        puts("PASS: a new process restored the exact retried text offset and both bookmarks");
        return;
    }

    CHECK(reader.saveHistory(history, false));
    CHECK(LVRenameFile(storage, heldStorage));
    write(storage, lString8("A file is blocking the history directory"));
    for (int i = 1; i <= 2; ++i) {
        CHECK(view.goToPage(2 * i));
        CHECK(view.saveCurrentPageShortcutBookmark(i));
    }
    ldomXPointer place;
    ldomXPointerEx text(ldomXPointer(view.getDocument()->getRootNode(), 0));
    while (text.nextVisibleText()) {
        if (text.getNode()->getText().startsWith(U"This is the exact marker")) {
            place = ldomXPointer(text.getNode(), 17);
            break;
        }
    }
    CHECK(!place.isNull());
    view.goToBookmark(place);
    reader.requestFullRedraw();
    wm.update(true);

    const auto pixels = [&] {
        auto canvas = wm.getScreen()->getCanvas();
        return std::string(reinterpret_cast<const char *>(canvas->GetScanLine(0)),
                           canvas->GetRowSize() * canvas->GetHeight());
    };
    const auto withoutWarning = pixels();
    auto *record = view.getCurrentFileHistRecord();
    CHECK(record && record->getLastPos()->getStartPos() == place.toString());
    const auto expected = snapshot(*record);
    const int page = view.getCurPage();

    CHECK(!reader.checkpointState());
    wm.processPostedEvents();
    CHECK(reader.needsStateRetry());
    const auto warning = pixels();
    CHECK(warning != withoutWarning && !timers.count(save_confirmation_timer));
    const auto retry = [&] {
        auto skin = wm.getSkin()->getWindowSkin(U"#dialog")->getClientSkin();
        const int lineHeight = readingSaveStatusFont(skin)->getHeight();
        const int padding = std::max(8, lineHeight / 2);
        const int x = wm.getScreen()->getWidth() / 2;
        const int y = wm.getScreen()->getHeight() - 3 * padding - lineHeight / 2;
        main_handler(EVT_POINTERDOWN, x, y);
        main_handler(EVT_POINTERUP, x, y);
        CHECK(wm.getTopVisibleWindow() == &reader && view.getCurPage() == page);
    };

    nowMs += 6000;
    retry();
    CHECK(reader.needsStateRetry() && pixels() == warning && !timers.count(save_confirmation_timer));
    CHECK(view.getCurrentFileHistRecord()->getLastPos()->getStartPos() == place.toString());
    CHECK(LVDeleteFile(storage) && LVRenameFile(heldStorage, storage));
    retry();
    CHECK(!reader.needsStateRetry() && timers.count(save_confirmation_timer));
    CHECK(pixels() != warning && pixels() != withoutWarning);
    CHECK(snapshot(*view.getCurrentFileHistRecord()) == expected);
    write(expectedFile, expected);
    timers.erase(save_confirmation_timer);
    save_confirmation_timer();
    CHECK(pixels() == withoutWarning);
    puts("PASS: persistent save warning with the status bar hidden, a blocked Retry save, and confirmation after restored write access");
}

static void checkRecentBooksSearch(CRPocketBookWindowManager &wm, CRPocketBookDocView &reader,
                                   const char *path)
{
    auto &view = *reader.getDocView();
    CHECK(view.LoadDocument(path));
    reader.showRecentBooksMenu();
    auto *menu = dynamic_cast<CRRecentBooksMenu *>(wm.getTopVisibleWindow());
    CHECK(menu && !menu->getItems().empty());
    const int count = menu->getItems().length();
    wm.update(true);

    lvRect header;
    CHECK(menu->getTitleRect(header));
    const auto tapHeader = [&](int x) {
        const int y = header.top + header.height() / 2;
        CHECK(wm.onTouch(x, y, CRTOUCH_DOWN));
        wm.processPostedEvents();
        CHECK(wm.onTouch(x, y, CRTOUCH_UP));
        wm.processPostedEvents();
    };
    const int searchX = header.left + header.height() * 2 - 12;
    const auto typeQuery = [&](const char *query, const char *initial) {
        tapHeader(searchX);
        CHECK(keyboardCallback && keyboardTitle == "Search" && keyboardInitialText == initial);
        auto callback = keyboardCallback;
        keyboardCallback = nullptr;
        std::string input = query ? query : "";
        callback(query ? &input[0] : nullptr);
        CHECK(wm.getTopVisibleWindow() == menu);
    };
    typeQuery("No Matching History Record", "");
    CHECK(menu->getItems().empty());
    typeQuery(nullptr, "No Matching History Record");
    CHECK(menu->getItems().empty());
    tapHeader(header.right - 45);
    CHECK(menu->getItems().length() == count);
    menu->closeMenu(0);
    puts("PASS: Recent Books search button, keyboard query, cancel and Clear button");
}

static void checkIllustrationViewer(CRPocketBookWindowManager &wm, CRPocketBookDocView &reader,
                                     const char *path)
{
    auto &view = *reader.getDocView();
    CHECK(view.LoadDocument(path));
    view.setFontSize(28);
    view.checkRender();

    ldomXPointer place;
    ldomXPointerEx text(ldomXPointer(view.getDocument()->getRootNode(), 0));
    while (text.nextVisibleText()) {
        if (text.getNode()->getText().startsWith(U"The old quay")) {
            place = ldomXPointer(text.getNode(), 13);
            break;
        }
    }
    CHECK(!place.isNull());
    view.goToBookmark(place);
    reader.requestFullRedraw();
    wm.update(true);
    const int page = view.getCurPage();
    const int scroll = view.GetPos();
    const auto exactPlace = place.toString();
    CHECK(view.getCurrentFileHistRecord()->getLastPos()->getStartPos() == exactPlace);
    const int backCount = view.getNavigationHistory().backCount();

    const lvRect screen = wm.getScreen()->getRect();
    lvPoint mapPoint(screen.width() / 2, 0);
    for (int y = 100; y < screen.height(); y += 16) {
        auto hit = view.getNodeByPoint(lvPoint(mapPoint.x, y), true);
        if (!hit.isNull() && !hit.getNode()->getObjectImageSource().isNull()) {
            mapPoint.y = y + 8;
            break;
        }
    }
    CHECK(mapPoint.y > 0);
    const auto touch = [&](const lvPoint &point, CRGUITouchEventType event) {
        CHECK(wm.onTouch(point.x, point.y, event));
        wm.processPostedEvents();
    };
    touch(mapPoint, CRTOUCH_DOWN);
    touch(mapPoint, CRTOUCH_DOWN_LONG);
    auto *viewer = dynamic_cast<CRPocketBookIllustrationWindow *>(wm.getTopVisibleWindow());
    CHECK(viewer);
    // The window manager discards the release that follows a long press.
    CHECK(!wm.onTouch(mapPoint.x, mapPoint.y, CRTOUCH_UP));

    lvRect viewport;
    CHECK(viewer->getClientRect(viewport));
    const auto canvas = wm.getScreen()->getCanvas();
    const int cx = (viewport.left + viewport.right) / 2;
    const int cy = (viewport.top + viewport.bottom) / 2;
    const auto fineDetail = [&] {
        int dark = 0;
        for (int x = cx - 30; x < cx + 30; ++x)
            dark += canvas->GetPixel(x, cy) < 64;
        return dark;
    };
    const int fitDetail = fineDetail();
    const int toolbarY = (screen.top + viewport.top) / 2;
    const auto tapToolbar = [&](int eighth) {
        const lvPoint point(screen.left + screen.width() * eighth / 8, toolbarY);
        touch(point, CRTOUCH_DOWN);
        touch(point, CRTOUCH_UP);
    };
    for (int i = 0; i < 4; ++i)
        tapToolbar(7);
    CHECK(fineDetail() >= fitDetail + 12);

    const auto reachCorner = [&](bool right, bool bottom, int expected) {
        const int dx = (right ? -1 : 1) * viewport.width() * 2 / 5;
        const int dy = (bottom ? -1 : 1) * viewport.height() * 2 / 5;
        const lvPoint start(cx - dx, cy - dy), finish(cx + dx, cy + dy);
        for (int i = 0; i < 8; ++i) {
            touch(start, CRTOUCH_DOWN);
            touch(lvPoint(cx, cy), CRTOUCH_MOVE);
            touch(finish, CRTOUCH_UP);
        }
        const int x = right ? viewport.right - 20 : viewport.left + 20;
        const int y = bottom ? viewport.bottom - 20 : viewport.top + 20;
        CHECK(std::abs(int(canvas->GetPixel(x, y)) - expected) < 16);
    };
    reachCorner(false, false, 24);
    reachCorner(true, false, 88);
    reachCorner(true, true, 216);
    reachCorner(false, true, 152);
    tapToolbar(5);
    CHECK(fineDetail() == fitDetail);
    tapToolbar(1);
    CHECK(wm.getTopVisibleWindow() == &reader);
    CHECK(view.getCurPage() == page && view.GetPos() == scroll);
    CHECK(view.getNavigationHistory().backCount() == backCount);
    CHECK(view.getCurrentFileHistRecord()->getLastPos()->getStartPos() == exactPlace);
    puts("PASS: large EPUB illustration opens at fit, zoom reveals fine map detail, pan reaches all four corners, and Back preserves the exact reading position");
}

class TimedReader : public CRPocketBookDocView {
public:
    using CRPocketBookDocView::CRPocketBookDocView;
    readingtime::Instant current{0, 0};

    void elapse(int seconds)
    {
        const readingtime::Millis elapsed = seconds * 1000LL;
        current.monotonic += elapsed;
        current.wall += elapsed;
    }

protected:
    readingtime::Instant readingTimeNow() const override { return current; }
};

static void checkReadingTime(CRPocketBookWindowManager &wm, TimedReader &reader,
                             const lString32 &folder, bool reopen)
{
    CHECK(setenv("TZ", "UTC0", 1) == 0);
    tzset();
    std::tm midnight{};
    midnight.tm_year = 126;
    midnight.tm_mon = 0;
    midnight.tm_mday = 9;
    const auto boundary = static_cast<readingtime::Millis>(std::mktime(&midnight)) * 1000;
    CHECK(boundary > 0);
    reader.current = {0, boundary - 30000};
    const auto first = folder + U"/first.fb2";
    const auto second = folder + U"/second.fb2";
    const auto data = folder + U"/reading-time.ini";
    const auto settings = folder + U"/reader.ini";
    const auto history = folder + U"/history.xml";
    if (!reopen) {
        const auto write = [&](const lString32 &path, const lString8 &text) {
            CHECK(LVWriteFileAtomic(path, LVCreateStringStream(text), false));
        };
        write(first, lString8("<FictionBook><description><title-info><book-title>First Tide</book-title>"
                              "</title-info></description><body><section><p>A ship came in.</p>"
                              "</section></body></FictionBook>"));
        write(second, lString8("<FictionBook><description><title-info><book-title>Second Tide</book-title>"
                               "</title-info></description><body><section><p>A ship sailed out.</p>"
                               "</section></body></FictionBook>"));
        write(settings, lString8(PROP_FONT_FACE "=DejaVu Sans\n" PROP_FONT_SIZE "=34\n"));

        // An older calendar day must not contribute to the seven-day total.
        readingtime::Tracker older;
        const readingtime::Instant old{0, boundary - 7 * 86400000LL};
        older.openBook(lString8("test.old"), old);
        older.observe(old, true);
        older.observe({40000, old.wall + 40000}, false);
        CHECK(older.save(data));
    } else {
        reader.elapse(1800);
    }
    CHECK(reader.loadSettings(settings));
    CHECK(reader.loadHistory(history) == reopen);
    reader.getProps()->setInt(PROP_CUSTOM_SYSTEM_THEME, 0);
    wm.activateWindow(&reader);
    CHECK(reader.loadDocument(first));
    wm.update(true);
    main_handler(EVT_FOREGROUND, 0, 0);

    const auto bookKey = [&] {
        const auto &fingerprint = reader.getDocView()->getHistoryFingerprint();
        CHECK(!fingerprint.empty());
        return lString8("content.") + UnicodeToUtf8(fingerprint);
    };
    const auto expect = [&](const lString8 &key, int today, int week, int book) {
        readingtime::Tracker saved;
        saved.openBook(key, reader.current);
        readingtime::Totals totals;
        CHECK(saved.summary(data, reader.current, totals));
        CHECK(totals.today == today * 1000LL && totals.week == week * 1000LL && totals.book == book * 1000LL);
    };
    const auto firstKey = bookKey();
    lString8 secondKey;

    if (!reopen) {
        reader.elapse(60);
        CHECK(reader.loadDocument(second));
        secondKey = bookKey();
        CHECK(secondKey != firstKey);
        expect(firstKey, 30, 60, 60);
        expect(secondKey, 30, 60, 0);

        reader.elapse(90);
        main_handler(EVT_BACKGROUND, 0, 0);
        reader.elapse(600);
        main_handler(EVT_FOREGROUND, 0, 0);
        reader.elapse(40);
        enterStandByMode();
        CHECK(isStandByMode);
        reader.elapse(600);
        main_handler(EVT_POINTERUP, 0, 0);
        CHECK(!isStandByMode);

        reader.elapse(420);
        main_handler(EVT_NEXTPAGE, 0, 0);
        reader.elapse(15);
        CHECK(reader.loadDocument(first));
        expect(firstKey, 475, 505, 60);
        expect(secondKey, 475, 505, 445);
    } else {
        expect(firstKey, 475, 505, 60);
        CHECK(reader.loadDocument(second));
        expect(bookKey(), 475, 505, 445);
        CHECK(reader.loadDocument(first));
    }

    CHECK(reader.onCommand(PB_CMD_READING_TIME, 0));
    auto *screen = dynamic_cast<CRViewDialog *>(wm.getTopVisibleWindow());
    CHECK(screen && screen != &reader);
    const auto labels = screen->getDocView()->getDocument()->getRootNode()->getText(U' ');
    CHECK(labels.pos(U"Today") >= 0 && labels.pos(U"7 min 55 s") >= 0);
    CHECK(labels.pos(U"Past seven days") >= 0 && labels.pos(U"8 min 25 s") >= 0);
    CHECK(labels.pos(U"First Tide") >= 0 && labels.pos(U"1 min 0 s") >= 0);
    wm.closeWindow(screen);
    main_handler(EVT_BACKGROUND, 0, 0);
    puts(reopen ? "PASS: a new process loaded the same reading totals for both books and displayed them"
                : "PASS: active reading time splits at midnight, excludes idle, standby and background, and credits the open book");
}

static void checkQuickMenuShortcuts(CRPocketBookWindowManager &wm, CRPocketBookDocView &reader,
                                    const lString32 &folder, const std::string &mode)
{
    const auto settings = folder + U"/reader.ini";
    const auto first = folder + U"/first.fb2";
    const auto second = folder + U"/second.fb2";
    const bool configure = mode == "configure-quick-shortcuts";
    const auto &slots = pbQuickMenuSlots();
    if (configure) {
        const auto write = [](const lString32 &path, const lString8 &text) {
            CHECK(LVWriteFileAtomic(path, LVCreateStringStream(text), false));
        };
        write(settings, lString8(PROP_FONT_FACE "=DejaVu Sans\n" PROP_FONT_SIZE "=34\n"));
        write(first, lString8("<FictionBook><body><section><p>The first book.</p></section></body></FictionBook>"));
        write(second, lString8("<FictionBook><body><section><p>The second book.</p></section></body></FictionBook>"));
    }

    CHECK(reader.loadSettings(settings));
    reader.loadHistory(folder + U"/history.xml");
    reader.getProps()->setInt(PROP_CUSTOM_SYSTEM_THEME, 0);
    wm.activateWindow(&reader);
    CHECK(reader.loadDocument(second));
    CHECK(reader.loadDocument(first));
    wm.update(true);
    pbSkinFileName = U"pb631fw5.cr3skin";

    const auto submenu = [](CRMenu *menu, const lChar32 *label) {
        for (int i = 0; i < menu->getItems().length(); ++i) {
            auto *item = menu->getItems()[i];
            if (item->isSubmenu() && item->getLabel() == label)
                return static_cast<CRMenu *>(item);
        }
        return static_cast<CRMenu *>(nullptr);
    };
    CRMenu *settingsMenu = nullptr, *controls = nullptr;
    const auto openEditor = [&] {
        CHECK(reader.onCommand(MCMD_SETTINGS, 0));
        settingsMenu = dynamic_cast<CRMenu *>(wm.getTopVisibleWindow());
        CHECK(settingsMenu);
        controls = submenu(settingsMenu, U"Controls");
        CHECK(controls && controls->onSelect() == 1);
        auto *editor = submenu(controls, U"Quick Menu shortcuts");
        CHECK(editor && editor->onSelect() == 1 && editor->getItems().length() == 4);
        wm.update(true);
        return editor;
    };
    const auto choose = [&](CRMenu *editor, int slot, const char *id, const lChar32 *label) {
        CHECK(editor->onCommand(MCMD_SELECT_1 + slot, 0));
        auto *picker = dynamic_cast<CRMenu *>(wm.getTopVisibleWindow());
        CHECK(picker && picker != editor);
        picker->setCurPage(0);
        for (int i = 0; i < picker->getItems().length(); ++i) {
            if (picker->getItems()[i]->getPropValue() != id)
                continue;
            picker->setCurItem(i);
            CHECK(picker->onCommand(MCMD_SELECT, 0));
            CHECK(wm.getTopVisibleWindow() == editor);
            CHECK(editor->getItems()[slot]->getSubmenuValue() == label);
            return;
        }
        CHECK(false);
    };
    const auto cancel = [&](CRMenu *editor) {
        CHECK(editor->onCommand(DCMD_BUTTON_PRESSED, BTN_CLOSE));
        CHECK(wm.getTopVisibleWindow() == controls);
        CHECK(controls->onCommand(DCMD_BUTTON_PRESSED, BTN_CLOSE));
        CHECK(wm.getTopVisibleWindow() == settingsMenu);
        CHECK(settingsMenu->onCommand(DCMD_BUTTON_PRESSED, BTN_CLOSE));
        wm.processPostedEvents();
        CHECK(wm.getTopVisibleWindow() == &reader);
    };
    const auto done = [&](CRMenu *editor) {
        CHECK(editor->onCommand(DCMD_BUTTON_PRESSED, BTN_SETTINGS_DONE));
        wm.processPostedEvents();
        CHECK(wm.getTopVisibleWindow() == &reader);
    };
    const auto verifyAssignments = [&](bool customized) {
        const auto assignments = pbQuickMenuAssignments(reader.getProps());
        if (customized) {
            CHECK(assignments[slots[0].icon] && assignments[slots[0].icon]->command == MCMD_RECENT_BOOK_LIST);
            CHECK(assignments[slots[1].icon] && assignments[slots[1].icon]->command == PB_CMD_READING_TIME);
            CHECK(assignments[slots[2].icon] && assignments[slots[2].icon]->command == MCMD_GO_PAGE);
        } else {
            for (const auto &slot : slots)
                CHECK(!assignments[slot.icon]);
        }
    };
    if (configure) {
        auto *editor = openEditor();
        choose(editor, 0, "recent", U"Recent books");
        choose(editor, 1, "reading-time", U"Reading time");
        choose(editor, 2, "page", U"Go to page");
        verifyAssignments(false); // The preview lives in the Settings copy.
        done(editor);
        verifyAssignments(true);
        editor = openEditor();
        choose(editor, 0, "dictionary", U"Dictionary");
        CHECK(editor->onCommand(MCMD_SELECT_4, 0));
        for (int i = 0; i < 3; ++i)
            CHECK(editor->getItems()[i]->getSubmenuValue() == U"Device default");
        cancel(editor);
        verifyAssignments(true);
        puts("PASS: Quick Menu Settings previews all three assignments, applies with Done, and discards edits and defaults with Cancel");
        return;
    }

    const bool reopeningCustom = mode == "reopen-quick-shortcuts";
    verifyAssignments(reopeningCustom);
    if (!reopeningCustom) {
        puts("PASS: Quick Menu restored device defaults are retained after restart");
        return;
    }
    const auto tapShortcut = [&](int icon, bool longPress = false) {
        const int width = PanelHeight();
        const int spacing = (ScreenWidth() - width * pbQuickMenuIconCount) / (pbQuickMenuIconCount + 1);
        const int x = spacing + icon * (width + spacing) + width / 2;
        const int y = width / 2;
        CHECK(reader.onCommand(PB_QUICK_MENU, 0));
        CHECK(isTouchMenuVisible);
        main_handler(EVT_POINTERDOWN, x, y);
        if (longPress)
            main_handler(EVT_POINTERLONG, x, y);
        main_handler(EVT_POINTERUP, x, y);
        CHECK(!isTouchMenuVisible);
    };

    for (bool landscape : {false, true}) {
        if (landscape) {
            reader.getProps()->setInt(PROP_POCKETBOOK_ROTATE_MODE, PB_ROTATE_MODE_360);
            main_handler(EVT_ORIENTATION, ROTATE270, 0);
            advanceRotation(nowMs + 400);
        }
        CHECK((ScreenWidth() > ScreenHeight()) == landscape);
        icanvas canvas{};
        canvas.width = canvas.scanline = ScreenWidth();
        canvas.height = ScreenHeight();
        canvas.depth = 8;
        std::vector<unsigned char> pixels(canvas.scanline * canvas.height, 255);
        canvas.addr = pixels.data();
        auto *previous = GetCanvas();
        SetCanvas(&canvas);
        SetClip(0, 0, canvas.width, canvas.height);

        tapShortcut(slots[0].icon);
        auto *recent = dynamic_cast<CRRecentBooksMenu *>(wm.getTopVisibleWindow());
        CHECK(recent && !recent->getItems().empty());
        wm.closeWindow(recent);
        tapShortcut(slots[1].icon);
        auto *readingTime = dynamic_cast<CRViewDialog *>(wm.getTopVisibleWindow());
        CHECK(readingTime && readingTime != &reader);
        auto text = readingTime->getDocView()->getDocument()->getRootNode()->getText(U' ');
        CHECK(text.pos(U"Today") >= 0 && text.pos(U"Past seven days") >= 0);
        wm.closeWindow(readingTime);

        auto &view = *reader.getDocView();
        const bool bookmarked = view.currentPageIsBookmarked() != nullptr;
        tapShortcut(2, true);
        CHECK(wm.getTopVisibleWindow() == &reader &&
              (view.currentPageIsBookmarked() != nullptr) != bookmarked);
        SetCanvas(previous);
    }
    puts("PASS: after restart, Quick Menu launches Recent Books and Reading time in portrait and landscape, including bookmark long press");
    auto *editor = openEditor();
    CHECK(editor->onCommand(MCMD_SELECT_4, 0));
    done(editor);
    verifyAssignments(false);
}

static void checkFrontlightPresets(CRPocketBookWindowManager &wm, CRPocketBookDocView &reader,
                                  const lString32 &folder, bool reopen)
{
    const int unsupported = std::numeric_limits<int>::min();
    frontlightEnabled = 1;
    frontlightBrightness = 45;
    frontlightColor = 50;
    gotFrontLightColor = true;
    inkview_GetFrontlightColor = testGetFrontlightColor;
    inkview_SetFrontlightColor = testSetFrontlightColor;

    reader.loadSettings(folder + U"/reader.ini");
    reader.loadHistory(folder + U"/history.xml");
    reader.getProps()->setInt(PROP_CUSTOM_SYSTEM_THEME, 0);
    auto *view = reader.getDocView();
    view->setCallback(nullptr);
    view->setDefaultFontFace(lString8("DejaVu Sans"));
    CHECK(view->LoadDocument(LVCreateStringStream(lString8(
        "<FictionBook><body><section><p>A frontlight preset test.</p></section></body></FictionBook>")),
        U"frontlight-test.fb2"));
    wm.activateWindow(&reader);
    wm.update(true);

    const auto select = [&](const lChar32 *label, const lChar32 *detail = U"") {
        auto *menu = dynamic_cast<CRMenu *>(wm.getTopVisibleWindow());
        CHECK(menu);
        for (int i = 0; i < menu->getItems().length(); ++i) {
            auto *item = menu->getItems()[i];
            if (item->getLabel() == label) {
                if (*detail)
                    CHECK(item->getSubmenuValue() == detail);
                if (item->isSubmenu())
                    CHECK(menu->onCommand(MCMD_SELECT_1 + i, 0));
                else
                    CHECK(item->onSelect() == 1);
                wm.processPostedEvents();
                return;
            }
        }
        CHECK(false);
    };
    const auto open = [&] {
        CHECK(reader.onCommand(MCMD_MAIN_MENU, 0));
        select(U"More tools");
        select(U"Frontlight presets");
    };
    const auto close = [&] {
        auto *menu = dynamic_cast<CRMenu *>(wm.getTopVisibleWindow());
        CHECK(menu);
        CHECK(menu->onCommand(DCMD_BUTTON_PRESSED, BTN_CLOSE));
        wm.processPostedEvents();
        CHECK(wm.getTopVisibleWindow() == &reader);
    };
    const auto save = [&](const char *name, int brightness, int warmth) {
        frontlightBrightness = brightness;
        frontlightColor = warmth;
        select(U"Save current light as preset");
        CHECK(keyboardCallback && keyboardTitle == "Preset name");
        auto callback = keyboardCallback;
        keyboardCallback = nullptr;
        std::string input(name);
        callback(&input[0]);
    };
    if (!reopen) {
        open();
        save("Day", 67, 22);
        save("Night", 25, 82);
        save("Travel", 41, unsupported);
        close();
        puts("PASS: named frontlight presets save through More tools on warm and brightness-only hardware");
        return;
    }

    open();
    select(U"Day", U"67% brightness · 22% warmth");
    CHECK(frontlightEnabled && frontlightBrightness == 67 && frontlightColor == 22);
    open();
    select(U"Night", U"25% brightness · 82% warmth");
    CHECK(frontlightEnabled && frontlightBrightness == 25 && frontlightColor == 82);
    enterStandByMode();
    CHECK(isStandByMode && !frontlightEnabled);
    frontlightBrightness = 12;
    frontlightColor = 9;
    main_handler(EVT_POINTERUP, 0, 0);
    CHECK(!isStandByMode && frontlightEnabled && frontlightBrightness == 25 && frontlightColor == 82);

    // A brightness-only preset preserves warmth on a device that supports it.
    open();
    select(U"Travel", U"41% brightness");
    CHECK(frontlightBrightness == 41 && frontlightColor == 82);

    // An unsupported color API must never be written to, even for a warm preset.
    frontlightColor = unsupported;
    const int writes = frontlightColorWrites;
    open();
    select(U"Day", U"67% brightness");
    CHECK(frontlightEnabled && frontlightBrightness == 67 && frontlightColorWrites == writes);
    enterStandByMode();
    CHECK(isStandByMode && !frontlightEnabled);
    frontlightBrightness = 30;
    main_handler(EVT_POINTERUP, 0, 0);
    CHECK(!isStandByMode && frontlightEnabled && frontlightBrightness == 67 && frontlightColorWrites == writes);
    puts("PASS: frontlight presets reload in a fresh process, switch levels, and restore warm and brightness-only settings after standby");
}

class CancelLoadReader : public CRPocketBookDocView {
public:
    using CRPocketBookDocView::CRPocketBookDocView;
    enum Phase { None, Parsing, Layout };
    Phase cancelDuring = None;
    bool formatting = false;
    bool laidOutBlocks = false;
    unsigned checkpoints = 0;

    void OnLoadFileStart(lString32 filename) override
    {
        CRPocketBookDocView::OnLoadFileStart(filename);
        formatting = false;
        laidOutBlocks = false;
        checkpoints = 0;
    }

    void OnFormatStart() override
    {
        formatting = true;
        CRPocketBookDocView::OnFormatStart();
    }

    bool OnLoadCheckpoint() override
    {
        if (++checkpoints == 12 && cancelDuring == Parsing && !formatting)
            _loadFileStart -= 3;
        return CRPocketBookDocView::OnLoadCheckpoint();
    }

    void OnFormatProgress(int percent) override
    {
        if (cancelDuring == Layout && percent > 0) {
            laidOutBlocks = true;
            _loadFileStart = time(nullptr) - 3;
        }
        CRPocketBookDocView::OnFormatProgress(percent);
    }
};

static void checkBookLoadCancel(CRPocketBookWindowManager &wm, CancelLoadReader &reader,
                                const lString32 &folder)
{
    const auto original = folder + U"/original.fb2";
    lString8 xml("<FictionBook><body><section>");
    for (int i = 0; i < 250; ++i)
        xml << "<p>Return point " << fmt::decimal(i) << ". This is the book that was open before the switch.</p>";
    xml << "</section></body></FictionBook>";
    CHECK(LVWriteFileAtomic(original, LVCreateStringStream(xml), false));
    reader.loadSettings(folder + U"/reader.ini");
    reader.loadHistory(folder + U"/history.xml");
    reader.getProps()->setInt(PROP_CUSTOM_SYSTEM_THEME, 0);
    wm.activateWindow(&reader);
    CHECK(reader.loadDocument(original));
    wm.update(true);

    const auto mark = [&] {
        auto &view = *reader.getDocView();
        for (int shortcut : {1, 2}) {
            CHECK(view.goToPage(shortcut * 2));
            CHECK(view.saveCurrentPageShortcutBookmark(shortcut));
        }
        ldomXPointer place;
        ldomXPointerEx text(ldomXPointer(view.getDocument()->getRootNode(), 0));
        while (text.nextVisibleText()) {
            if (text.getNode()->getText().startsWith(U"Return point 100.")) {
                place = ldomXPointer(text.getNode(), 17);
                break;
            }
        }
        CHECK(!place.isNull());
        view.goToBookmark(place);
        auto *record = view.getCurrentFileHistRecord();
        CHECK(record && record->getLastPos()->getStartPos() == place.toString());
    };
    mark();
    const auto snapshot = [&] {
        auto &view = *reader.getDocView();
        auto *record = view.getCurrentFileHistRecord();
        CHECK(record && record->getBookmarks().length() == 2);
        return record->getLastPos()->getStartPos() + U"|" + record->getShortcutBookmark(1)->getStartPos() +
            U"|" + record->getShortcutBookmark(2)->getStartPos();
    };
    const auto expected = snapshot();
    const auto tryCancel = [&](const lString32 &target, CancelLoadReader::Phase phase) {
        auto *previous = reader.getDocView();
        const auto page = previous->getCurPage();
        reader.cancelDuring = phase;
        bool tapped = false;
        pumpBookLoadInput = [&] {
            if (tapped || (phase == CancelLoadReader::Parsing && (reader.checkpoints < 12 || reader.formatting)) ||
                    (phase == CancelLoadReader::Layout && !reader.laidOutBlocks))
                return;
            auto *screen = wm.getScreen();
            const auto font = wm.getSkin()->getWindowSkin(U"#dialog")->getClientSkin()->getFont();
            const auto line = font->getHeight();
            const int x = screen->getWidth() / 2;
            const int y = screen->getHeight() / 2 + line * 7 / 4;
            main_handler(EVT_POINTERDOWN, x, y);
            main_handler(EVT_POINTERUP, x, y);
            tapped = true;
        };
        CHECK(!reader.loadDocument(target));
        pumpBookLoadInput = {};
        reader.cancelDuring = CancelLoadReader::None;
        CHECK(tapped && reader.bookLoadCanceled());
        wm.processPostedEvents();
        CHECK(reader.getDocView() == previous && reader.getDocView()->getCurPage() == page);
        CHECK(snapshot() == expected);
    };

    const auto epub = folder + U"/large.epub";
    const auto fb2 = folder + U"/large.fb2";
    tryCancel(epub, CancelLoadReader::Parsing);
    CHECK(reader.loadDocument(epub) && !reader.bookLoadCanceled());
    CHECK(reader.getDocView()->getDocFormat() == doc_format_epub && reader.getDocView()->getPageCount() > 200);
    CHECK(reader.loadDocument(original) && snapshot() == expected);
    tryCancel(fb2, CancelLoadReader::Parsing);
    tryCancel(fb2, CancelLoadReader::Layout);
    CHECK(reader.loadDocument(fb2) && !reader.bookLoadCanceled());
    CHECK(reader.getDocView()->getDocFormat() == doc_format_fb2 && reader.getDocView()->getPageCount() > 200);
    CHECK(reader.loadDocument(original) && snapshot() == expected);
    puts("PASS: cancel large EPUB and FB2 during parsing and FB2 pagination, preserve exact place and two bookmarks, reopen both books");
}

int main(int argc, char **argv)
{
    CHECK(argc == 8 || argc == 10);
    InitFontManager(lString8());
    CHECK(fontMan->RegisterFont(lString8(argv[1])));
    auto *wm = new CRPocketBookWindowManager(1072, 1448, 8);
    CHECK(wm->loadSkin(lString32(argv[2])));
    char bookName[] = "reader-input.fb2";
    pbGlobals = new CRPocketBookGlobals(bookName);
    unlink(dictionarySourcesPath);
    if (argc == 10 && std::string(argv[9]) == "cancel-book-open") {
        auto *reader = new CancelLoadReader(wm, lString32());
        main_win = reader;
        reader->setRect(wm->getScreen()->getRect());
        checkBookLoadCancel(*wm, *reader, Utf8ToUnicode(argv[8]));
        return 0;
    }
    if (argc == 10 && (std::string(argv[9]) == "save-reading-time" || std::string(argv[9]) == "reopen-reading-time")) {
        auto *reader = new TimedReader(wm, lString32());
        main_win = reader;
        reader->setRect(wm->getScreen()->getRect());
        checkReadingTime(*wm, *reader, Utf8ToUnicode(argv[8]), std::string(argv[9]) == "reopen-reading-time");
        return 0;
    }
    auto *reader = new TestDictionaryReader(wm, lString32());
    main_win = reader;
    main_win->setRect(wm->getScreen()->getRect());
    if (argc == 10) {
        const std::string mode(argv[9]);
        if (mode == "save-frontlight-presets" || mode == "reopen-frontlight-presets") {
            checkFrontlightPresets(*wm, *reader, Utf8ToUnicode(argv[8]), mode == "reopen-frontlight-presets");
            return 0;
        }
        if (mode == "configure-quick-shortcuts" || mode == "reopen-quick-shortcuts" || mode == "reopen-quick-defaults") {
            checkQuickMenuShortcuts(*wm, *reader, Utf8ToUnicode(argv[8]), mode);
            return 0;
        }
        if (mode == "expand-dictionary" || mode == "collapse-dictionary" || mode == "reopen-dictionary") {
            checkDictionaryPanelSize(*wm, *reader, Utf8ToUnicode(argv[8]), mode);
            return 0;
        }
        CHECK(mode == "retry-save" || mode == "reopen-after-retry");
        checkUnsavedProgress(*wm, *reader, Utf8ToUnicode(argv[8]), mode == "reopen-after-retry");
        return 0;
    }
    std::string scratch = std::string(argv[6]) + "-reader-state-XXXXXX";
    CHECK(mkdtemp(&scratch[0]));
    const auto state = Utf8ToUnicode(scratch.c_str());
    const auto settings = state + U"/reader.ini";
    const auto history = state + U"/history.xml";
    main_win->loadSettings(settings);
    CHECK(!main_win->loadHistory(history));
    main_win->getProps()->setInt(PROP_CUSTOM_SYSTEM_THEME, 0);
    main_win->getDocView()->setCallback(nullptr);
    lString8 book("<FictionBook><body><section>");
    for (int i = 0; i < 600; ++i)
        book << "<p>Paragraph " << i << ". The next sentence makes each page look different.</p>";
    book << "</section></body></FictionBook>";
    auto &view = *main_win->getDocView();
    view.setDefaultFontFace(lString8("DejaVu Sans"));
    CHECK(view.LoadDocument(LVCreateStringStream(book), U"reader-input.fb2"));
    wm->activateWindow(main_win);
    need_save_cover = true;
    main_handler(EVT_SHOW, 0, 0);
    CHECK(fullUpdates == 1 && softUpdates == 0);
    puts("Showing the book submitted one full refresh");
    CHECK(view.getPageCount() >= 14);
    checkPageTurns(*wm, view);
    checkRotation(*wm, *reader);
    checkTouchScreen(*wm, *reader);
    checkTouchFeedback(*wm, *reader);
    CHECK(panelOrientation == ROTATE0);
    checkQuickMenuPagePreview(*wm, *reader, DVM_PAGES, 1);
    main_handler(EVT_ORIENTATION, ROTATE270, 0);
    advanceRotation(nowMs + 400);
    CHECK(panelOrientation == ROTATE270);
    checkQuickMenuPagePreview(*wm, *reader, DVM_PAGES, 2);
    checkQuickMenuPagePreview(*wm, *reader, DVM_SCROLL, 1);
    main_handler(EVT_ORIENTATION, ROTATE0, 0);
    advanceRotation(nowMs + 400);
    CHECK(panelOrientation == ROTATE0);
    checkSearch(*wm, *reader, argv[3]);
    checkDictionaryScrolling(*wm, *reader);
    checkProgressiveDictionaryLookup(*wm, *reader);
    checkMergedDictionaryLookup(*wm, *reader);
    checkCustomTapActions(*wm, *reader);
    checkChapterSearch(*wm, *reader);
    checkSearchResults(*wm, *reader);
    CHECK(view.LoadDocument(argv[4]));
    reader->setDirty();
    wm->update(true);
    auto *beforeContents = wm->getTopVisibleWindow();
    CHECK(beforeContents == reader);
    CHECK(reader->onCommand(PB_CMD_CONTENTS, 0));
    auto *contents = dynamic_cast<CRTocMenu *>(wm->getTopVisibleWindow());
    CHECK(contents);
    puts("A single named FB2 chapter opens PocketBook Contents");
    CHECK(contents->onCommand(MCMD_CANCEL, 0));
    CHECK(reader->onCommand(MCMD_GO_PAGE, 0));
    CHECK(dynamic_cast<CRPocketBookPageSelectorWindow *>(wm->getTopVisibleWindow()) && screenPageCallback);
    auto screenPage = screenPageCallback;
    screenPageCallback = nullptr;
    screenPage(1);
    CHECK(wm->getTopVisibleWindow() == reader);
    checkEpubLandmarks(*wm, *reader, argv[5], argv[6]);
    checkPrintedPages(*wm, *reader);
    checkRecentBooksSearch(*wm, *reader, argv[7]);
    checkIllustrationViewer(*wm, *reader, argv[7]);
    LVDeleteFile(settings);
    LVDeleteFile(settings + U".bak");
    LVDeleteFile(history);
    LVDeleteFile(history + U".bak");
    CHECK(rmdir(scratch.c_str()) == 0);
    return 0;
}
