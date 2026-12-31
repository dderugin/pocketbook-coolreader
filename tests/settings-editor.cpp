#include "../cr3gui/src/settings.h"
#include "../cr3gui/src/reader_menu.h"
#include "../cr3gui/src/cr3pocketbook.h"
#include "../cr3gui/src/pb_ui_language.h"
#include "../cr3gui/src/readingpresets.h"
#include "lvdocviewprops.h"
#include "lvrend.h"
#include "cri18n.h"
#include "testutil.h"
#include <inkview.h>
#include <cstdio>
#include <string>
#include <vector>
#undef CHECK
#define CHECK(condition) do { if (!(condition)) { std::fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#condition); std::exit(1); } } while (0)

lString32 pbSkinFileName, openedCacheFile, currentCacheDir, crCurrentLang;
bool forcePartialBwUpdates=false, useDeveloperFeatures=false;
bool isGSensorSupported() { return true; }
bool canUseNewTouchToc() { return true; }
bool isFrontLightSupported() { return true; }
bool isTaskManagerSupported() { return true; }
void OTA_scheduleUpdate(const char *) {}
void OTA_showVersion() {}
static std::function<void(const lString32 &)> presetKeyboard;
static std::function<void(const lString32 &)> settingsKeyboard;
void pbOpenPresetKeyboard(CRGUIWindowManager *, std::function<void(const lString32 &)> submit) {
    presetKeyboard = std::move(submit);
}
void pbOpenSettingsSearchKeyboard(CRGUIWindowManager *, const lString32 &,
                                  std::function<void(const lString32 &)> submit) {
    settingsKeyboard = std::move(submit);
}
CRMenu *pbCreateDictionaryDownloadsMenu(CRMenu *parent,int id) {
    return new CRMenu(parent->getWindowManager(),parent,id,"Dictionaries","",LVFontRef(),LVFontRef());
}
const char *getCommandName(int command, int) {
    return command == PB_CMD_TOGGLE_TOUCH_INPUT ? "Toggle touch input" : "Action";
}
const char *getKeyName(int, int) { return "Key"; }

class TouchScreen : public CRGUIScreenBase {
public:
    TouchScreen() : CRGUIScreenBase(1072,1448,false) {
        _canvas=LVRef<LVDrawBuf>(createCanvas(1072,1448));
    }
    LVDrawBuf *createCanvas(int w,int h) { return new LVGrayDrawBuf(w,h,8); }
    void update(const lvRect &,bool) {}
    bool isTouchSupported() { return true; }
};
class Manager : public CRGUIWindowManager {
public:
    int applied=0, lastCommand=0, lastParam=0;
    Manager(CRGUIScreen *screen) : CRGUIWindowManager(screen) {}
    void postCommand(int command,int param=0) {
        if (command==MCMD_SETTINGS || command==DCMD_PAGEDOWN) { lastCommand=command; lastParam=param; }
        if (command==9000) ++applied;
        else CRGUIWindowManager::postCommand(command,param);
    }
};
static void preview(TouchScreen &screen,const std::string &path) {
    LVRef<LVDrawBuf> canvas=screen.getCanvas();
    FILE *f=fopen(path.c_str(),"wb");
    if (!f) { std::perror(path.c_str()); std::exit(1); }
    fprintf(f,"P5\n%d %d\n255\n",canvas->GetWidth(),canvas->GetHeight());
    for (int y=0;y<canvas->GetHeight();++y)
        for (int x=0;x<canvas->GetWidth();++x) fputc(canvas->GetPixel(x,y),f);
    fclose(f);
}
static CRSettingsMenu *makeMenu(Manager &wm,CRPropRef props) {
    lvRect rc=wm.getScreen()->getRect();
    CRGUIAcceleratorTableRef acc(new CRGUIAcceleratorTable());
    CRSettingsMenu *menu=new CRSettingsMenu(&wm,props,9000,LVFontRef(),acc,rc,lString32("This book"));
    wm.activateWindow(menu);
    return menu;
}
static CRMenu *child(CRMenu *parent,int index) {
    return static_cast<CRMenu *>(parent->getItems()[index]);
}

static void checkReadingPresetEditor(const char *skin, const char *out) {
    using namespace readingpresets;
    TouchScreen screen;
    Manager wm(&screen);
    CHECK(wm.loadSkin(lString32(skin)));
    std::string folder = std::string(out) + "/presets-editor-XXXXXX";
    CHECK(mkdtemp(&folder[0]));
    const lString32 path = Utf8ToUnicode(folder.c_str()) + U"/presets.ini";
    Context context;
    context.book = "book.test.";
    context.format = "format.1.";
    context.formatName = U"FB2";
    CRPropRef original = LVCreatePropsContainer();
    original->setString(PROP_FONT_FACE, "DejaVu Sans");
    original->setInt(PROP_FONT_SIZE, 42);
    original->setString(PROP_FONT_WEIGHT_EMBOLDEN, "0.75");
    original->setInt(PROP_INTERLINE_SPACE, 130);
    original->setInt(PROP_PAGE_MARGIN_LEFT, 35);
    original->setBool(PROP_EMBEDDED_FONTS, true);

    for (bool done : {false, true}) {
        CRPropRef staged = LVClonePropsContainer(original);
        auto edit = std::make_shared<Edit>(path, context);
        lvRect rect = screen.getRect();
        auto *root = new CRSettingsMenu(&wm, staged, 9000, LVFontRef(), CRGUIAcceleratorTableRef(), rect,
                                        lString32(U"This book"), edit);
        wm.activateWindow(root);
        auto *presets = child(root, 1);
        CHECK(presets->getLabel() == U"Reading presets");
        CHECK(presets->onSelect() == 1);
        CHECK(presets->onCommand(MCMD_SELECT_1));
        CHECK(bool(presetKeyboard));
        auto submit = std::move(presetKeyboard);
        submit(lString32(U"  Night reading  "));
        CHECK(presets->getItems().length() == 2);
        CHECK(presets->getItems()[1]->getLabel() == U"Night reading");
        CHECK(!LVFileExists(path));
        staged->setInt(PROP_FONT_SIZE, 56);
        staged->setInt(PROP_INTERLINE_SPACE, 90);
        staged->setInt(PROP_PAGE_MARGIN_LEFT, 5);
        CHECK(presets->onCommand(MCMD_SELECT_2));
        auto *scopes = dynamic_cast<CRMenu *>(wm.getTopVisibleWindow());
        CHECK(scopes && scopes->getItems()[3]->isSettingsPreview());
        CHECK(scopes->onCommand(MCMD_SELECT_2));
        CHECK(wm.getTopVisibleWindow() == root && edit->destination == context.format);
        CHECK(staged->getIntDef(PROP_FONT_SIZE) == 42 && staged->getIntDef(PROP_INTERLINE_SPACE) == 130);
        CHECK(staged->getIntDef(PROP_PAGE_MARGIN_LEFT) == 35 && staged->getBoolDef(PROP_EMBEDDED_FONTS));
        CHECK(!LVFileExists(path));
        CHECK(root->onCommand(DCMD_BUTTON_PRESSED, done ? BTN_SETTINGS_DONE : BTN_CLOSE));
        if (done) {
            CHECK(wm.applied == 1 && edit->commit(staged));
            auto store = load(path);
            CHECK(Edit::names(store) == (std::vector<lString32>{lString32(U"Night reading")}));
            CHECK(effectiveScope(store, context) == context.format);
            CHECK(!store->getSubProps(context.format.c_str())->hasProperty(PROP_EMBEDDED_FONTS));
        } else {
            CHECK(wm.applied == 0 && !LVFileExists(path));
        }
    }
    CHECK(LVDeleteFile(path));
    CHECK(rmdir(folder.c_str()) == 0);
    puts("PASS: named preset creation, preview staging, Cancel and Done");
}
static int check(const char *skin,const char *out) {
    TouchScreen screen; Manager wm(&screen);
    CHECK(wm.loadSkin(lString32(skin)));
    CRPropRef original=LVCreatePropsContainer();
    original->setString(PROP_FONT_FACE,"DejaVu Sans");
    original->setInt(PROP_FONT_SIZE,42);
    original->setString(PROP_FONT_WEIGHT_EMBOLDEN,"0");
    original->setInt(PROP_EMBEDDED_FONTS,1);
    original->setInt(PROP_INTERLINE_SPACE,100);
    original->setString(pbuilanguage::property, pbuilanguage::system);
    initTapDefaultActions(original);
    CRPropRef staged=LVClonePropsContainer(original);
    CRSettingsMenu *root=makeMenu(wm,staged);
    CHECK(root->isSettingsEditor() && !root->isActionMenu() && root->getItems().length()==10);
    CHECK(root->getItems()[0]->getLabel()=="Font & text");
    CHECK(root->getItems()[4]->getLabel()=="Interface language");
    CHECK(root->getItems()[6]->getLabel()=="Default reader");
    CHECK(root->getItems()[7]->getLabel()=="Dictionaries");
    CHECK(root->getItems()[8]->getLabel()=="Back up and restore");
    auto *backup = child(root, 8);
    CHECK(backup->getItems().length()==3);
    CHECK(backup->getItems()[0]->getId()==PB_CMD_EXPORT_READER_BACKUP);
    CHECK(backup->getItems()[1]->getId()==PB_CMD_RESTORE_READER_BACKUP);
    CHECK(backup->getItems()[2]->getId()==PB_CMD_IMPORT_READER_PROGRESS);
    CHECK(root->getItems()[9]->getLabel()=="About & updates");
    CHECK(child(root, 9)->getItems().length()==3);
    CHECK(!root->settingsChanged());
    CHECK(!staged->getBoolDef(PROP_POCKETBOOK_DICT_TOOLBAR, true));
    CRMenu *controls = child(root, 3);
    CRMenu *dictionaryToolbar = nullptr;
    for (int i=0;i<controls->getItems().length();++i) {
        if (controls->getItems()[i]->getLabel()=="Dictionary toolbar")
            dictionaryToolbar = child(controls, i);
        CHECK(controls->getItems()[i]->getLabel()!="Touch screen while reading");
    }
    CHECK(dictionaryToolbar && dictionaryToolbar->getItems().length()==2);
    int tapPickers = 0;
    for (int i = 0; i < controls->getItems().length(); ++i) {
        auto label = controls->getItems()[i]->getLabel();
        if (label != "Tap action" && label != "Long tap action") continue;
        CRMenu *tapSettings = child(controls, i);
        CHECK(tapSettings->onSelect() == 1);
        CRMenu *zoneEditor = child(tapSettings, 0);
        CRMenu *picker = child(zoneEditor, 0);
        const auto &groups = picker->getItems();
        CHECK(groups.length() == 6 && groups[0]->getLabel() == "Navigation");
        CHECK(groups[1]->getLabel() == "Books & bookmarks" && groups[2]->getLabel() == "Search & lookup");
        CRMenu *menuActions = child(picker, 4);
        CHECK(menuActions->getLabel() == "Menus & controls");
        for (int group = 0; group < groups.length(); ++group) {
            const auto &actions = child(picker, group)->getItems();
            CHECK(!actions.empty());
            for (int j = 0; j < actions.length(); ++j)
                CHECK(!actions[j]->getSubmenuValue().empty());
        }
        const auto &actions = menuActions->getItems();
        int toggle = 0;
        while (toggle < actions.length() && actions[toggle]->getLabel() != "Toggle touch input")
            ++toggle;
        CHECK(toggle < actions.length());
        CHECK(actions[toggle]->getSubmenuValue() == "Repeat the gesture to restore touch.");

        lvRect zone;
        CHECK(zoneEditor->getClientRect(zone));
        lvPoint center((zone.left + zone.right) / 2, (zone.top + zone.bottom) / 2);
        CHECK(zoneEditor->onClientTouch(center, CRTOUCH_UP));
        CHECK(wm.getTopVisibleWindow() == picker);
        CHECK(picker->onCommand(MCMD_SELECT_5));
        CHECK(wm.getTopVisibleWindow() == menuActions);
        wm.update(true, true);
        CHECK(menuActions->onCommand(MCMD_SELECT_1 + toggle));
        CHECK(wm.getTopVisibleWindow() == zoneEditor);
        const char *property = label == "Tap action" ? PROP_TAP_ZONE_ACTION "5" : PROP_TAP_ZONE_ACTION_LONG "5";
        CHECK(staged->getStringDef(property) == "PB_TOGGLE_TOUCH_INPUT");
        staged->setString(property, original->getStringDef(property));
        CHECK(zoneEditor->onCommand(MCMD_CANCEL));
        ++tapPickers;
    }
    CHECK(tapPickers == 2 && !root->settingsChanged());
    for (int rotated=0;rotated<2;++rotated) {
        wm.reconfigure(rotated?1448:1072,rotated?1072:1448,rotated?CR_ROTATE_ANGLE_90:CR_ROTATE_ANGLE_0);
        root->reconfigure(CRGUI_CONFIGURE_FLAG_SCREEN_ORIENTATION);
        wm.update(true,true);
        CHECK(root->getPageCount()<=2);
        lvRect header,client,footer;
        CHECK(root->getTitleRect(header) && root->getClientRect(client) && root->getScrollRect(footer));
        CHECK(header.bottom==client.top && client.bottom==footer.top);
        preview(screen,std::string(out)+(rotated?"/grouped-landscape.pgm":"/grouped-portrait.pgm"));
        CRMenu *defaults = child(root, 6);
        CHECK(defaults->onSelect() == 1 && wm.getTopVisibleWindow() == defaults);
        wm.update(true, true);
        CHECK(defaults->getItems().length() == 7);
        CHECK(defaults->getItems()[0]->getLabel() == "All supported formats");
        CHECK(defaults->getItems()[1]->getLabel() == "FictionBook");
        CHECK(defaults->getItems()[2]->getLabel() == "EPUB");
        using Check = CRMenuItem::CheckState;
        auto checkState = [&](int item) { return defaults->getItems()[item]->getCheckState(); };
        CHECK(checkState(0) == Check::Unchecked && checkState(1) == Check::Unchecked);
        lvRect formats;
        CHECK(defaults->getClientRect(formats));
        int epubY = formats.top + 2 * defaults->getItemHeight() + defaults->getItemHeight() / 2;
        defaults->onTouchEvent(formats.left + 70, epubY, CRTOUCH_DOWN);
        defaults->onTouchEvent(formats.left + 70, epubY, CRTOUCH_UP);
        wm.processPostedEvents();
        CHECK(defaults->onCommand(MCMD_SELECT_2));
        CHECK(wm.getTopVisibleWindow() == defaults);
        CHECK(checkState(0) == Check::Mixed && checkState(1) == Check::Checked &&
              checkState(2) == Check::Checked && checkState(3) == Check::Unchecked);
        wm.update(true, true);
        preview(screen, std::string(out) + (rotated ? "/default-reader-landscape.pgm" : "/default-reader-portrait.pgm"));
        CHECK(defaults->onCommand(MCMD_SELECT_1));
        for (int item = 0; item < defaults->getItems().length(); ++item)
            CHECK(checkState(item) == Check::Checked);
        CHECK(defaults->onCommand(MCMD_SELECT_3));
        CHECK(checkState(0) == Check::Mixed && checkState(2) == Check::Unchecked);
        CHECK(defaults->onCommand(MCMD_SELECT_1));
        CHECK(checkState(0) == Check::Checked && checkState(2) == Check::Checked);
        CHECK(defaults->onCommand(MCMD_SELECT_1));
        for (int item = 0; item < defaults->getItems().length(); ++item)
            CHECK(checkState(item) == Check::Unchecked);
        CHECK(defaults->onCommand(MCMD_SELECT_2));
        CHECK(defaults->onCommand(DCMD_BUTTON_PRESSED, BTN_CLOSE));
        CHECK(wm.getTopVisibleWindow() == root && !root->settingsChanged() && wm.applied == 0);
        CHECK(defaults->onSelect() == 1 && checkState(1) == Check::Unchecked);
        CHECK(defaults->onCommand(DCMD_BUTTON_PRESSED, BTN_SETTINGS_DONE));
        CHECK(wm.getTopVisibleWindow() == root && wm.applied == 0);
        CRMenu *fonts=child(root, 0);
        CHECK(fonts->getItems().length()==6);
        wm.activateWindow(fonts); wm.update(true,true);
        CHECK(fonts->getPageCount()==1);
        CHECK(fonts->getRect().width()==screen.getWidth() && fonts->getRect().height()==screen.getHeight());
        preview(screen,std::string(out)+(rotated?"/font-landscape.pgm":"/font-portrait.pgm"));
        // Exercise real button hit targets through the event queue.
        lvRect rows; CHECK(fonts->getClientRect(rows));
        int rowHeight=fonts->getItemHeight();
        int x=rows.right-50, y=rows.top+rowHeight+rowHeight*3/4;
        fonts->onTouchEvent(x,y,CRTOUCH_DOWN);
        fonts->onTouchEvent(x,y,CRTOUCH_UP);
        wm.processPostedEvents();
        CHECK(staged->getIntDef(PROP_FONT_SIZE)==43);
        fonts->onCommand(DCMD_SETTINGS_STEP,2);
        wm.update(false,true);
        // Direct controls change the staged copy, and their bounds are rebuilt.
        CHECK(fonts->onCommand(DCMD_SETTINGS_STEP,1*2+1));
        CHECK(staged->getIntDef(PROP_FONT_SIZE)==43);
        wm.update(false,false);
        CHECK(fonts->onCommand(DCMD_SETTINGS_STEP,1*2));
        CHECK(staged->getIntDef(PROP_FONT_SIZE)==42);
        CHECK(fonts->onCommand(DCMD_SETTINGS_CHOICE,3*2+1));
        CHECK(staged->getIntDef(PROP_EMBEDDED_FONTS)==0);
        CHECK(original->getIntDef(PROP_EMBEDDED_FONTS)==1);
        CHECK(root->settingsChanged());
        fonts->onCommand(DCMD_SETTINGS_CHOICE,3*2);
        CHECK(!root->settingsChanged());
        staged->setInt(PROP_FONT_SIZE,200);
        fonts->onCommand(DCMD_SETTINGS_STEP,2);
        CHECK(staged->getIntDef(PROP_FONT_SIZE)==195);
        staged->setInt(PROP_FONT_SIZE,16);
        fonts->onCommand(DCMD_SETTINGS_STEP,2);
        CHECK(staged->getIntDef(PROP_FONT_SIZE)==16);
        staged->setInt(PROP_FONT_SIZE,300);
        fonts->onCommand(DCMD_SETTINGS_STEP,3);
        CHECK(staged->getIntDef(PROP_FONT_SIZE)==300);
        staged->setInt(PROP_FONT_SIZE,42);
        fonts->requestFullRedraw(); wm.update(false,true);
        std::vector<lUInt32> sample;
        LVRef<LVDrawBuf> canvas=screen.getCanvas();
        int sampleTop=rows.top+(rowHeight+1)*5;
        for(int y=sampleTop;y<rows.bottom;++y)
            for(int x=rows.left;x<rows.right;++x) sample.push_back(canvas->GetPixel(x,y));
        int baseWeight=LVRendGetBaseFontWeight();
        // Font weight is an explicit picker even with a short choice list.
        CHECK(fonts->onCommand(MCMD_SELECT_3));
        CHECK(wm.getTopVisibleWindow()==child(fonts,2));
        CRMenu *weight=child(fonts,2);
        CHECK(weight->onCommand(MCMD_SELECT_6));
        CHECK(staged->getStringDef(PROP_FONT_WEIGHT_EMBOLDEN)=="1.25");
        CHECK(wm.getTopVisibleWindow()==fonts);
        CHECK(fonts->getItems()[5]->isSettingsPreview());
        wm.update(false,true);
        size_t pixel=0; bool different=false;
        for(int y=sampleTop;y<rows.bottom;++y)
            for(int x=rows.left;x<rows.right;++x)
                if(canvas->GetPixel(x,y)!=sample[pixel++]) different=true;
        CHECK(different && LVRendGetBaseFontWeight()==baseWeight);
        staged->setString(PROP_FONT_WEIGHT_EMBOLDEN,"0");
        // Back returns to the group list without applying anything.
        CHECK(fonts->onCommand(DCMD_BUTTON_PRESSED,BTN_CLOSE));
        CHECK(wm.getTopVisibleWindow()==root && wm.applied==0);
    }
    CRMenu *language = child(root, 4);
    CHECK(language->getItems().length() == 21);
    CHECK(language->getSubmenuValue() == "Device language");
    CHECK(language->getItems()[4]->getLabel() == "Deutsch");
    CHECK(root->onCommand(MCMD_SELECT_5, 0) && wm.getTopVisibleWindow() == language);
    CHECK(language->onCommand(MCMD_SELECT_5));
    CHECK(wm.getTopVisibleWindow() == root && root->settingsChanged());
    CHECK(language->getSubmenuValue() == "Deutsch");
    CHECK(staged->getStringDef(pbuilanguage::property) == "de");
    CHECK(original->getStringDef(pbuilanguage::property) == pbuilanguage::system && wm.applied == 0);
    wm.update(true,true);
    lvRect header; CHECK(root->getTitleRect(header));
    root->onTouchEvent(header.left+50,header.top+header.height()/2,CRTOUCH_DOWN);
    root->onTouchEvent(header.left+50,header.top+header.height()/2,CRTOUCH_UP);
    wm.processPostedEvents();
    CHECK(wm.applied==0 && wm.getWindowCount()==0);
    staged=LVClonePropsContainer(original);
    root=makeMenu(wm,staged);
    language=child(root, 4);
    CHECK(language->getSubmenuValue() == "Device language");
    CHECK(root->onCommand(MCMD_SELECT_5, 0) && wm.getTopVisibleWindow() == language);
    CHECK(language->onCommand(MCMD_SELECT_5));
    CRMenu *fonts=child(root, 0);wm.activateWindow(fonts);
    fonts->onCommand(DCMD_SETTINGS_STEP,3);
    wm.update(true,true); CHECK(fonts->getTitleRect(header));
    fonts->onTouchEvent(header.right-50,header.top+header.height()/2,CRTOUCH_DOWN);
    fonts->onTouchEvent(header.right-50,header.top+header.height()/2,CRTOUCH_UP);
    wm.processPostedEvents();
    CHECK(wm.applied==1 && wm.getWindowCount()==0);
    CHECK(staged->getStringDef(pbuilanguage::property) == "de");
    // Long-press MAIN_MENU uses the same layout, with immediate commands and
    // no staged settings, while retaining configured tools and parameters.
    CRGUIAcceleratorTableRef shortcuts(new CRGUIAcceleratorTable());
    CRGUIAcceleratorTableRef configured(new CRGUIAcceleratorTable());
    const int legacy[]={PB_CMD_MAIN_MENU,MCMD_ABOUT,MCMD_RECENT_BOOK_LIST,MCMD_CITES_LIST,MCMD_CITE,
        DCMD_SAVE_HISTORY,DCMD_SAVE_TO_CACHE,MCMD_HELP,MCMD_HELP_KEYS};
    for (int i=0;i<9;++i) configured->add(i+1,0,legacy[i],0);
    configured->add(10,0,MCMD_BOOKMARK_LIST,0);
    configured->add(11,0,DCMD_PAGEDOWN,10);
    for (int rotated=0;rotated<2;++rotated) {
        wm.reconfigure(rotated?1448:1072,rotated?1072:1448,rotated?CR_ROTATE_ANGLE_90:CR_ROTATE_ANGLE_0);
        CRMenu *reader=createReaderMenu(&wm,shortcuts,configured,true);
        wm.activateWindow(reader); wm.update(true,true);
        CHECK(reader->isActionMenu() && !reader->settingsChanged());
        CHECK(reader->getItems().length()==6 && reader->getPageCount()==1);
        CHECK(reader->getItems()[0]->getId()==MCMD_SETTINGS && reader->getItems()[0]->getLabel()=="Settings");
        CHECK(reader->getItems()[2]->getId()==MCMD_BOOKMARK_LIST_GO_MODE);
        CHECK(configured->length()==11);
        preview(screen,std::string(out)+(rotated?"/reader-menu-landscape.pgm":"/reader-menu-portrait.pgm"));
        lvRect rows; CHECK(reader->getClientRect(rows));
        reader->onTouchEvent(rows.left+70,rows.top+reader->getItemHeight()/2,CRTOUCH_DOWN);
        reader->onTouchEvent(rows.left+70,rows.top+reader->getItemHeight()/2,CRTOUCH_UP);
        wm.processPostedEvents();
        CHECK(wm.lastCommand==MCMD_SETTINGS && wm.lastParam==0 && wm.applied==1 && wm.getWindowCount()==0);
        CHECK(original->getIntDef(PROP_FONT_SIZE)==42);
        reader=createReaderMenu(&wm,shortcuts,configured,true);
        wm.activateWindow(reader); wm.update(true,true);
        CHECK(reader->onCommand(MCMD_SELECT_6));
        CRMenu *more=static_cast<CRMenu *>(wm.getTopVisibleWindow());
        CHECK(more!=reader && more->getLabel()=="More tools" && more->isActionMenu());
        CHECK(more->findItem(DCMD_SAVE_HISTORY) && more->findItem(DCMD_SAVE_TO_CACHE) && more->findItem(MCMD_HELP_KEYS));
        CHECK(more->findItem(MCMD_RECENT_BOOK_LIST));
        CHECK(more->findItem(MCMD_BOOKMARK_LIST)->getLabel()=="Save a bookmark");
        wm.update(true,true);
        preview(screen,std::string(out)+(rotated?"/reader-tools-landscape.pgm":"/reader-tools-portrait.pgm"));
        CRMenuItem *custom=more->findItem(DCMD_PAGEDOWN); CHECK(custom);
        CHECK(custom->onSelect()==1);
        CHECK(wm.lastCommand==DCMD_PAGEDOWN && wm.lastParam==10 && wm.getWindowCount()==0);
        wm.processPostedEvents();
        reader=createReaderMenu(&wm,shortcuts,configured,false);
        wm.activateWindow(reader); wm.update(true,true);
        CHECK(reader->getTitleRect(header)); int last=wm.lastCommand;
        reader->onTouchEvent(header.right-50,header.top+header.height()/2,CRTOUCH_DOWN);
        reader->onTouchEvent(header.right-50,header.top+header.height()/2,CRTOUCH_UP);
        wm.processPostedEvents();
        CHECK(wm.getWindowCount()==0 && wm.lastCommand==last && wm.applied==1);
    }
    puts("PASS: actual grouped settings, portrait/landscape, staged values, pickers, Back, Cancel and Done; long-press reader menu, Settings touch route, retained tools, custom parameters and Read");
    return 0;
}
static void checkSettingsSearch(const char *skin, const char *frenchCatalog)
{
    for (bool french : {false, true}) {
        if (french) {
            auto *translator = new CRMoFileTranslator();
            CHECK(translator->openMoFile(Utf8ToUnicode(frenchCatalog)));
            CRI18NTranslator::setTranslator(translator);
            crCurrentLang = U"fr";
            CHECK(lString32(_("Line spacing")) == U"Interligne");
            CHECK(lString32(_("Standby")) == U"Veille");
            CHECK(lString32(_("Long tap action")) == U"Effet de l'appui long");
        }
        for (bool done : {false, true}) {
            TouchScreen screen;
            Manager wm(&screen);
            CHECK(wm.loadSkin(lString32(skin)));
            auto original = LVCreatePropsContainer();
            original->setInt(PROP_INTERLINE_SPACE, 100);
            original->setInt(PROP_DISPLAY_STANDBY, 0);
            initTapDefaultActions(original);
            auto staged = LVClonePropsContainer(original);
            auto *root = makeMenu(wm, staged);

            const auto submitSearch = [](CRMenu *menu, const lString32 &query) {
                CHECK(menu->onCommand(MCMD_SELECT_1) && bool(settingsKeyboard));
                auto submit = std::move(settingsKeyboard);
                submit(query);
            };
            wm.update(true, true);
            lvRect header;
            CHECK(root->getTitleRect(header));
            const int searchX = header.left + header.height() * 2 - 12;
            const int searchY = header.top + header.height() / 2;
            root->onTouchEvent(searchX, searchY, CRTOUCH_DOWN);
            root->onTouchEvent(searchX, searchY, CRTOUCH_UP);
            wm.processPostedEvents();
            CHECK(bool(settingsKeyboard) && wm.getTopVisibleWindow() == root);
            auto firstSearch = std::move(settingsKeyboard);
            firstSearch(U"zzzzno-matchzzzz");
            auto *results = dynamic_cast<CRMenu *>(wm.getTopVisibleWindow());
            CHECK(results && results != root && results->getItems().length() == 2);
            CHECK(results->getItems()[1]->getLabel() == lString32(_("No matching settings.")));

            const auto backTo = [&](CRMenu *destination) {
                for (int i = 0; wm.getTopVisibleWindow() != destination; ++i) {
                    CHECK(i < 6);
                    auto *menu = dynamic_cast<CRMenu *>(wm.getTopVisibleWindow());
                    CHECK(menu && menu->onCommand(DCMD_BUTTON_PRESSED, BTN_CLOSE));
                }
            };
            const auto search = [&](const lString32 &query, const char *label, const char *group) {
                CHECK(wm.getTopVisibleWindow() == results);
                submitSearch(results, query);
                CHECK(wm.getTopVisibleWindow() == results && results->settingsRoot() == root);
                const auto &items = results->getItems();
                int index = 1;
                while (index < items.length() && items[index]->getLabel() != lString32(label))
                    ++index;
                if (index >= items.length() || items[index]->getSubmenuValue().pos(lString32(group)) < 0) {
                    std::fprintf(stderr, "Search '%s' expected '%s' in '%s'\n", LCSTR(query), label, group);
                    for (int i = 1; i < items.length(); ++i)
                        std::fprintf(stderr, "  '%s' in '%s'\n", LCSTR(items[i]->getLabel()),
                                     LCSTR(items[i]->getSubmenuValue()));
                }
                CHECK(index < items.length() && items[index]->getSubmenuValue().pos(lString32(group)) >= 0);
                lvRect client;
                CHECK(results->getClientRect(client));
                const int x = client.left + client.width() / 2;
                const int height = results->getItemHeight();
                const int y = client.top + (height + 1) * index + height / 2;
                results->onTouchEvent(x, y, CRTOUCH_DOWN);
                results->onTouchEvent(x, y, CRTOUCH_UP);
                wm.processPostedEvents();
                auto *control = dynamic_cast<CRMenu *>(wm.getTopVisibleWindow());
                CHECK(control && control != results && control->getLabel() == lString32(label) &&
                      control->settingsRoot() == root);
                return control;
            };

            CRMenu *line = search(french ? U"  TERLIG  " : U"  iNe sPa ",
                                  _("Line spacing"), _("Font & text"));
            CHECK(line->getPropName() == lString32(PROP_INTERLINE_SPACE));
            CHECK(line->onCommand(MCMD_SELECT_8));
            auto *fonts = dynamic_cast<CRMenu *>(wm.getTopVisibleWindow());
            CHECK(fonts && fonts->getLabel() == lString32(_("Font & text")));
            CHECK(line->getSubmenuValue() == U"105%" && staged->getIntDef(PROP_INTERLINE_SPACE) == 105);
            CHECK(fonts->getItems()[fonts->getItems().length() - 1]->isSettingsPreview());
            wm.update(true, true);
            CHECK(original->getIntDef(PROP_INTERLINE_SPACE) == 100 && wm.applied == 0);
            backTo(results);

            CRMenu *standby = search(french ? U"EILL" : U"TANDB",
                                     _("Standby"), _("Screen & sleep"));
            CHECK(standby->getPropName() == lString32(PROP_DISPLAY_STANDBY));
            CHECK(standby->onCommand(MCMD_SELECT_6));
            CHECK(staged->getIntDef(PROP_DISPLAY_STANDBY) == 5 && original->getIntDef(PROP_DISPLAY_STANDBY) == 0);
            backTo(results);

            CRMenu *zones = search(french ? U"appui Lo" : U"NG TAP",
                                   _("Long tap action"), _("Controls"));
            lvRect zone;
            CHECK(zones->getClientRect(zone));
            lvPoint center(zone.left + zone.width() / 2, zone.top + zone.height() / 2);
            CHECK(zones->onClientTouch(center, CRTOUCH_UP));
            auto *actions = dynamic_cast<CRMenu *>(wm.getTopVisibleWindow());
            CHECK(actions && actions != zones && actions->onCommand(MCMD_SELECT_5));
            auto *tools = dynamic_cast<CRMenu *>(wm.getTopVisibleWindow());
            CHECK(tools && tools != actions);
            int toggle = 0;
            while (toggle < tools->getItems().length() &&
                   tools->getItems()[toggle]->getPropValue() != U"PB_TOGGLE_TOUCH_INPUT")
                ++toggle;
            CHECK(toggle < tools->getItems().length());
            CHECK(tools->onCommand(MCMD_SELECT_1 + toggle));
            CHECK(wm.getTopVisibleWindow() == zones && wm.applied == 0);
            CHECK(staged->getStringDef(PROP_TAP_ZONE_ACTION_LONG "5") == U"PB_TOGGLE_TOUCH_INPUT");
            CHECK(original->getStringDef(PROP_TAP_ZONE_ACTION_LONG "5") != U"PB_TOGGLE_TOUCH_INPUT");
            if (done) {
                CHECK(zones->onCommand(DCMD_BUTTON_PRESSED, BTN_SETTINGS_DONE));
                CHECK(wm.applied == 1);
            } else {
                backTo(root);
                CHECK(root->onCommand(DCMD_BUTTON_PRESSED, BTN_CLOSE));
                CHECK(wm.applied == 0);
            }
            CHECK(wm.getWindowCount() == 0);
        }
    }
    CRI18NTranslator::setTranslator(nullptr);
    crCurrentLang = U"en";
    puts("PASS: Settings title search in English and French, original controls, staged preview, Done and Cancel");
}

int main(int argc,char **argv) {
    CHECK(argc==6);
    InitFontManager(lString8()); crCurrentLang=lString32("en");
    CHECK(fontMan->RegisterFont(lString8(argv[1])));
    CHECK(fontMan->RegisterFont(lString8(argv[2])));
    int result=check(argv[3],argv[4]);
    if (!result) checkReadingPresetEditor(argv[3], argv[4]);
    if (!result) checkSettingsSearch(argv[3], argv[5]);
    ShutdownFontManager(); return result;
}
