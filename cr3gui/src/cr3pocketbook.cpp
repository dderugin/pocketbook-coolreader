/*
 *  CR3 for PocketBook, port by pkb
 */
#include <algorithm>
#include <ctime>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <memory>
#include <utility>
#include <crengine.h>
#include <crgui.h>
#include "viewdlg.h"
#include "cr3main.h"
#include "numedit.h"
#include "linksdlg.h"
#include "bmkdlg.h"
#include "mainwnd.h"
#include "selnavig.h"
#include <cr3version.h>
#include "cr3pocketbook.h"
#include "cr3version.h"
#include <inkview.h>
#include "pbdictionary.h"
#ifdef POCKETBOOK_FW6
#include "dictionary_download.h"
#include "pb_dictionary_engine.h"
#include "dictionary_sources.h"
#include "readerbackup.h"
#include "readingtime.h"
#ifdef POCKETBOOK_FW6
#include "readingpresets.h"
#endif
#include "stardict.h"
#endif
#include "pbgrayupdate.h"
#include "pbscreenupdate.h"
#include "pbprefetch.h"
#include "pbcheckpoint.h"
#include "lvperf.h"
#include "pb_device_profile.h"
#include "pb_ui_language.h"
#include "reader_ui.h"
#include "reader_menu.h"
#include "lvdrawstatesaver.h"
#if defined(POCKETBOOK_PRO) && !defined(POCKETBOOK_PRO_PRO2)
#include "pbquickmenu.h"
#endif
#ifdef POCKETBOOK_FW6
#include "pbstandbyfrontlight.h"
#include "frontlightpresets.h"
#include <signal.h>
#include <sys/ucontext.h>
#include <unistd.h>
#endif
#ifdef POCKETBOOK_PRO
    #include <inkplatform.h>
    #ifdef POCKETBOOK_PRO_FW5
        #include <inkinternal.h>
    #endif
    #include "web.h"
    #include "ota_update.h"
    #include "pb_toc.h"
#endif

#ifdef PB_DB_STATE_SUPPORTED
#include <dlfcn.h>
#include <bookstate.h>
#endif

#ifndef CR3_DICTIONARY_SOURCES_PATH
#define CR3_DICTIONARY_SOURCES_PATH STATEPATH "/cr3/dictionary-sources.ini"
#endif
static const char dictionarySourcesPath[] = CR3_DICTIONARY_SOURCES_PATH;

#ifdef POCKETBOOK_FW6
static LVFontRef readingSaveStatusFont(CRRectSkinRef skin)
{
    return fontMan->GetFont((32 * readerUiDpi() + 150) / 300, 500, false,
                            css_ff_sans_serif, UnicodeToUtf8(skin->getFontFace()));
}

static lString32 readerBackupFile() { return lString32(FLASHDIR "/CoolReader-backup.cr3backup"); }
static lString32 readerRestoreJournal() { return lString32(STATEPATH "/cr3/restore-pending.cr3backup"); }

static readerbackup::Paths readerBackupPaths(const lString32 &settings)
{
    return {{lString32(STATEPATH "/cr3/.cr3hist"), settings,
             lString32(STATEPATH "/cr3/reading-presets.ini"), lString32(dictionarySourcesPath)}};
}
#endif

static constexpr unsigned maxWordSuggestions = 8;

#define PB_DICT_SELECT 0
#define PB_DICT_EXIT 1
#define PB_DICT_GOOGLE 2
#define PB_DICT_WIKIPEDIA 3
#define PB_DICT_ARTICLE_LIST 4
#define PB_DICT_DEACTIVATE 5
#define PB_DICT_SEARCH 6
#define PB_DICT_TRY_MISS 8
#define PB_DICT_EDIT_MISS 9

#define PB_LINE_HEIGHT 30

#ifdef POCKETBOOK_FW6
#define USERLOGOPATH USERCOMPATLOGOPATH
#endif

extern ifont* header_font;
ifont * pbCrFont;
ifont * pbCrFontAA;
int pbCrFontSize = 10;

#ifdef POCKETBOOK_PRO
iv_mtinfo* (*inkview_GetTouchInfo)(void);    /* Pointer to GetTouchInfo() function. */

typedef struct iv_mtinfo_54_s {
    int active;
    int x;
    int y;
    int pressure;
    int devtype;
    int rsv_2;
    long long timems;
} iv_mtinfo_54;

#ifdef POCKETBOOK_PRO_FW5
bool gotFrontLightColor = false;
int (*inkview_GetFrontlightColor)(void);       /* Pointer to GetFrontlightColor() function. */
void (*inkview_SetFrontlightColor)(int value); /* Pointer to SetFrontlightColor() function. */
#endif
#endif

#ifdef POCKETBOOK_FW6
static PBStandbyFrontlight standbyFrontlight;

static int frontlightWarmth()
{
#ifdef POCKETBOOK_PRO_FW5
    if (gotFrontLightColor) {
        const int warmth = inkview_GetFrontlightColor();
        if (frontlightpresets::validLevel(warmth))
            return warmth;
    }
#endif
    return -1;
}

bool pbFrontlightPresetsAvailable()
{
    return frontlightpresets::validLevel(GetFrontlightState());
}
#endif

typedef struct finger_s {
    lvPoint start;
    lvPoint current;
} finger_t;
finger_t finger1, finger2;

typedef struct fingersDistance_s {
    float start;
    float current;
} fingersDistance_t;
fingersDistance_t fingersDistance;

bool forcePartialBwUpdates;
bool forcePartialUpdates;
bool forceFullUpdates;
bool useDeveloperFeatures;
bool isStandByMode = false;
bool ignoreNextTouchRelease = false;
bool isTouchMenuVisible = false;
// ibitmap *screenshot = NULL;
ibitmap *standByImage = NULL;
ibitmap *standByLockImage = NULL;
lString32 pbSkinFileName;
lString32 currentCacheDir;
lString32 openedCacheFile;
#ifdef POCKETBOOK_FW6
lString32 crCurrentLang;
#else
lString32 currentLang;
#define crCurrentLang currentLang
#endif
int fw_major;
int fw_minor;
int touchPointing;
std::clock_t last_drawTemporaryZoom;


void setCustomSystemTheme();
void removeCustomSystemTheme();

static lString32 pocketBookManual(const lString8 &language)
{
    for (const lString8 &code : {language, lString8("en")}) {
        const lString32 file = U"cr3-manual-" + Utf8ToUnicode(code) + U".fb2";
        for (const char *directory : {USERDATA "/share/cr3/manual/", USERDATA2 "/share/cr3/manual/"}) {
            const lString32 path = lString32(directory) + file;
            if (LVFileExists(path))
                return path;
        }
    }
    return lString32::empty_str;
}

static const char *def_menutext[9] = {
    "@Goto_page", "@Exit", "@Search",
    "@Bookmarks", "@Menu", "@Rotate",
    "@Dictionary", "@Contents", "@Settings"
};

static const char *def_menuaction[9] = {
    "@KA_goto", "@KA_exit", "@KA_srch",
    "@KA_obmk", "@KA_none", "@KA_rtte",
    "@KA_dict", "@KA_cnts", "@KA_conf"
};

static cr_rotate_angle_t pocketbook_orientations[4] = {
    CR_ROTATE_ANGLE_0, CR_ROTATE_ANGLE_90, CR_ROTATE_ANGLE_270, CR_ROTATE_ANGLE_180
};

static int cr_oriantations[4] = {
    ROTATE0, ROTATE90, ROTATE180, ROTATE270
};

// The code dealing with G-sensor in order to support wrist page turn was taken from
// fbreadr180 (fbreader modification by SciFiFan, JAW, GrayNM, Antuanelli,
// Version 0.11.3
static const int angles_measured[] = { 19, 24, 29, 33, 38, 43, 47, 50, 52, 55, 57 };

static void translate_timer();
static void rotate_timer();
static void paused_rotate_timer();
static void touch_feedback_timer();
#ifdef POCKETBOOK_FW6
static void save_confirmation_timer();
#endif
#ifdef BACKGROUND_CACHE_FILE_CREATION
static void cache_timer();
#endif

int getdir(const char* dir, LVArray<lString32> &files) {
    CRLog::trace("getdir(): Open: %s", dir);

    DIR *dp;
    struct dirent *dirp;
    if( (dp = opendir(dir)) == NULL ) {
        CRLog::trace("getdir(): ERR=%d", errno);
        return errno;
    }

    while( (dirp = readdir(dp)) != NULL ) {
        files.add(lString32(dirp->d_name));
    }
    closedir(dp);

    CRLog::trace("getdir(): OK");
    return 0;
}

#ifdef PB_DB_STATE_SUPPORTED
typedef bsHandle (*bsLoadFuncPtr_t)(char *bookpath);
typedef void (*bsSetPageFuncPtr_t)(bsHandle bstate, int cpage);
typedef void (*bsSetOpenTimeFuncPtr_t)(bsHandle bstate, time_t opentime);
typedef int (*bsSaveCloseFuncPtr_t)(bsHandle bstate);

class CRPocketBookProStateSaver
{
private:
    void *_handle;
    bsLoadFuncPtr_t _bsLoadPtr;
    bsSetPageFuncPtr_t _bsSetCPagePtr;
    bsSetPageFuncPtr_t _bsSetNPagePtr;
    bsSetOpenTimeFuncPtr_t _bsSetOpenTimePtr;
    bsSaveCloseFuncPtr_t _bsClosePtr;
    bsSaveCloseFuncPtr_t _bsSavePtr;
public:
    CRPocketBookProStateSaver() : _handle(NULL), _bsLoadPtr(NULL), _bsSetCPagePtr(NULL),
        _bsSetNPagePtr(NULL), _bsSetOpenTimePtr(NULL), _bsClosePtr(NULL)
    {
        _handle = dlopen("/usr/lib/libbookstate.so", RTLD_LAZY);
        if (_handle)
        {
            _bsLoadPtr = (bsLoadFuncPtr_t)dlsym(_handle, "bsLoad");
            if (_bsLoadPtr)
            {
                _bsSetCPagePtr = (bsSetPageFuncPtr_t)dlsym(_handle, "bsSetCPage");
                if (_bsSetCPagePtr)
                {
                    _bsSetNPagePtr = (bsSetPageFuncPtr_t)dlsym(_handle, "bsSetNPage");
                    if (_bsSetNPagePtr)
                    {
                        _bsSetOpenTimePtr = (bsSetOpenTimeFuncPtr_t)dlsym(_handle, "bsSetOpenTime");
                        if (_bsSetOpenTimePtr) {
                            _bsClosePtr = (bsSaveCloseFuncPtr_t)dlsym(_handle, "bsClose");
                            if (_bsClosePtr)
                                _bsSavePtr = (bsSaveCloseFuncPtr_t)dlsym(_handle, "bsSave");
                        }
                    }
                }
            }
        }
    }

    virtual ~CRPocketBookProStateSaver()
    {
        if (_handle)
        {
            dlclose(_handle);
            _handle = NULL;
        }
    }

    bool isSaveStateSupported()
    {
        return (_bsLoadPtr != NULL && _bsSetCPagePtr != NULL && _bsSetNPagePtr != NULL &&
                _bsSetOpenTimePtr != NULL && _bsClosePtr != NULL);
    }

    bool saveState(char *fileName, int cpage, int npages)
    {
        bsHandle bs = _bsLoadPtr(fileName);
        if (bs)
        {
            _bsSetCPagePtr(bs, cpage + 1);
            _bsSetNPagePtr(bs, npages);
            _bsSetOpenTimePtr(bs, time(0));
            if (_bsSavePtr(bs))
                CRLog::trace("Book(%s) state saved to db successfully", fileName);
            else
                CRLog::error("Book(%s) state saving to db failed", fileName);
            _bsClosePtr(bs);
            return true;
        }
        return false;
    }
};
#endif

class CRPocketBookGlobals
{
private :
    lString32 _fileName;
    int _keepOrientation;
    lString8  _lang;
    lString8  _deviceLanguage;
    lString8  _languagePreference;
    lString8  _pbDictionary;
    bool _ready_sent;
    bool createFile(char *fName);
    bool _translateTimer;
    const int _translateDelay;
    int _saved_page;
#ifdef PB_DB_STATE_SUPPORTED
    CRPocketBookProStateSaver proStateSaver;
#endif /* PB_DB_STATE_SUPPORTED */
public:
    CRPocketBookGlobals(char *fileName);
    lString32 getFileName() { return _fileName ; }
    void setFileName( lString32 fn) { _fileName = fn; }
    int getKeepOrientation() { return _keepOrientation; }
    const char *getLang() { return _lang.c_str(); }
    bool setInterfaceLanguage(const lString8 &choice, bool save);
    const char *getDictionary() { return _pbDictionary.c_str(); }
    void saveState(int cpage, int npages);

    virtual ~CRPocketBookGlobals() { }

    void BookReady()
    {
        if (!_ready_sent) {
            ::BookReady((char *)UnicodeToLocal(_fileName).c_str());
            _ready_sent = true;
        }
    }
    void startTranslateTimer()
    {
        killTranslateTimer();
        SetHardTimer(const_cast<char *>("TranslateTimer"), translate_timer, _translateDelay);
        _translateTimer = true;
    }
    void killTranslateTimer()
    {
        if (_translateTimer) {
            ClearTimer(translate_timer);
            _translateTimer = false;
        }
    }
    void translateTimerExpired()
    {
        _translateTimer = false;
    }
    bool isTranslateTimerRunning()
    {
        return _translateTimer;
    }
};

CRPocketBookGlobals::CRPocketBookGlobals(char *fileName)
    : _translateDelay(pbdevice::dictionarySelectionDelay(GetDeviceModel()))
{
    CRLog::trace("CRPocketBookGlobals(%s)", fileName);
    _fileName = lString32(fileName);
    _ready_sent = false;
    _translateTimer = false;
    _saved_page = -1;
#ifdef POCKETBOOK_FW6
    fprintf(stderr, "[cr3-fw6-r5] OpenConfig: %s\n", GLOBALCONFIGFILE);
#endif
    iconfig *gc = OpenConfig(const_cast<char *>(GLOBALCONFIGFILE), NULL);
#ifdef POCKETBOOK_FW6
    fprintf(stderr, "[cr3-fw6-r5] OpenConfig returned %p\n", (void *)gc);
#endif
    _deviceLanguage = pbuilanguage::deviceLanguage(
        lString8(ReadString(gc, const_cast<char *>("language"), const_cast<char *>("en"))));
    _keepOrientation = ReadInt(gc, const_cast<char *>("keeporient"), 0);
    _pbDictionary = ReadString(gc, const_cast<char *>("dictionary"), const_cast<char *>(""));
    CloseConfig(gc);
    setInterfaceLanguage(pbuilanguage::readPreference(pbuilanguage::preferencePath(STATEPATH)), false);
}

bool CRPocketBookGlobals::setInterfaceLanguage(const lString8 &choice, bool save)
{
    if (choice == _languagePreference)
        return true;
    if (choice != pbuilanguage::system && !pbuilanguage::supported(choice))
        return false;

    lString8 language = choice == pbuilanguage::system ? _deviceLanguage : choice;
    const lString32 primary(USERDATA2 "/share/cr3/i18n/");
    const lString32 fallback(USERDATA "/share/cr3/i18n/");
    auto catalog = pbuilanguage::openCatalog(language, primary, fallback);
    if (language != "en" && !catalog) {
        if (save && choice != pbuilanguage::system)
            return false;
        if (language != _deviceLanguage) {
            language = _deviceLanguage;
            catalog = pbuilanguage::openCatalog(language, primary, fallback);
        }
        if (!catalog)
            language = "en";
    }
    if (save && !pbuilanguage::savePreference(pbuilanguage::preferencePath(STATEPATH), choice))
        return false;

    _languagePreference = choice;
    if (language != _lang) {
        CRI18NTranslator::setTranslator(catalog.release());
        _lang = language;
        crCurrentLang = Utf8ToUnicode(_lang);
    }
    return true;
}

bool CRPocketBookGlobals::createFile(char *fName)
{
    lString32 filename(Utf8ToUnicode(fName));
    if ( !LVFileExists(filename) ) {
        lString32 path16 = LVExtractPath( filename );
        if (LVCreateDirectory( path16 )) {
            LVStreamRef stream = LVOpenFileStream( filename.c_str(), LVOM_WRITE );
            if ( stream.isNull() ) {
                CRLog::error("Cannot create file %s", fName);
                return false;
            }
        } else {
            lString8 fn = UnicodeToUtf8(path16.c_str());
            CRLog::error("Cannot create directory %s", fn.c_str());
            return false;
        }
    }
    return true;
}

void CRPocketBookGlobals::saveState(int cpage, int npages)
{
    if (cpage != _saved_page) {
        _saved_page = cpage;
        lString8 cf = UnicodeToLocal(_fileName);
        char *af0 = GetAssociatedFile((char *)cf.c_str(), 0);

        if (createFile(af0)) {
            if (npages - cpage < 3 && cpage >= 5) {
                char *afz = GetAssociatedFile((char *)cf.c_str(), 'z');
                createFile(afz);
            }
        }
    #ifdef PB_DB_STATE_SUPPORTED
        if (proStateSaver.isSaveStateSupported())
            proStateSaver.saveState((char *)cf.c_str(), cpage, npages);
    #endif
    }
}

class CRPocketBookGlobals * pbGlobals = NULL;

static int keyPressed = -1;
static bool exiting = false;


#include <cri18n.h>
#include "dictionary_ui.h"
#include "pb_browser.h"
#ifdef POCKETBOOK_FW6
#include "pb_browser_ui.h"
#endif

static constexpr int PB_DICT_RESIZE = dictview::Header::resizeButton;

class CRPocketBookScreen : public CRGUIScreenBase {
private:
    bool _forceSoft;
    bool _update_gray;
    bool _keyboardOpen = false;
    CRGUIWindowBase *m_mainWindow;
    int m_bpp;
    lUInt8 *_buf4bpp;
public:
    static CRPocketBookScreen * instance;
protected:
    virtual void update( const lvRect & rc2, bool full );
public:
    virtual void draw(int x, int y, int w, int h);
    virtual ~CRPocketBookScreen()
    {
        instance = NULL;
        if (m_bpp == 4)
            delete [] _buf4bpp;
    }

    CRPocketBookScreen( int width, int height, int bpp)
        :  CRGUIScreenBase( width, height, true ), _forceSoft(false), _update_gray(false), m_bpp(bpp)
    {
        instance = this;
        if (m_bpp == 4) {
            if (width > height)
                _buf4bpp = new lUInt8[ (width + 1)/2 * width ];
            else
                _buf4bpp = new lUInt8[ (height + 1)/2 * height ];
        }
        _canvas = LVRef<LVDrawBuf>( createCanvas( width, height ) );
        if ( !_front.isNull() )
            _front = LVRef<LVDrawBuf>( createCanvas( width, height ) );
    }

    void MakeSnapShot()
    {
        ClearScreen();
        draw(0, 0, _front->GetWidth(), _front->GetHeight());
        PageSnapshot();
    }
    bool setForceSoftUpdate(bool force)
    {
        bool ret = _forceSoft;
        _forceSoft = force;
        return ret;
    }
    void setKeyboardOpen(bool open) { _keyboardOpen = open; }
    bool isKeyboardOpen() const { return _keyboardOpen; }
    virtual void flush( bool full );
    /// creates compatible canvas of specified size
    virtual LVDrawBuf * createCanvas( int dx, int dy )
    {
        LVDrawBuf * buf = new LVGrayDrawBuf( dx, dy, m_bpp );
        return buf;
    }
    bool isTouchSupported()
    {
        return (QueryTouchpanel() != 0);
    }
};

CRPocketBookScreen * CRPocketBookScreen::instance = NULL;

static const struct {
    char const *pbAction;
    int commandId;
    int commandParam;
} pbActions[] = {
    { "@KA_none", -1, 0},
    { "@KA_menu", PB_QUICK_MENU, 0},
    { "@KA_prev", DCMD_PAGEUP, 0},
    { "@KA_next", DCMD_PAGEDOWN, 0},
    { "@KA_pr10", PB_CMD_PAGEUP_REPEAT, 10},
    { "@KA_nx10", PB_CMD_PAGEDOWN_REPEAT, 10},
    { "@KA_goto", MCMD_GO_PAGE, 0},
    { "@KA_frst", DCMD_BEGIN, 0},
    { "@KA_last", DCMD_END, 0},
    { "@KA_prse", DCMD_MOVE_BY_CHAPTER, -1},
    { "@KA_nxse", DCMD_MOVE_BY_CHAPTER, 1},
    { "@KA_obmk", MCMD_BOOKMARK_LIST_GO_MODE, 0},
    { "@KA_nbmk", MCMD_BOOKMARK_LIST, 0},
    { "@KA_nnot", MCMD_CITE, 0},
    { "@KA_savp", GCMD_PASS_TO_PARENT, 0},
    { "@KA_onot", MCMD_CITES_LIST, 0},
    { "@KA_olnk", MCMD_GO_LINK, 0},
    { "@KA_blnk", DCMD_LINK_BACK , 0},
    { "@KA_cnts", PB_CMD_CONTENTS, 0},
    { "@KA_lght", PB_CMD_FRONT_LIGHT, 0},
    { "@KA_clca", PB_CMD_CLEAR_CACHE, 0},
    { "@KA_sbmk", PB_CMD_SET_BOOKMARK, 0},
    { "@KA_sbmk", PB_CMD_UNSET_BOOKMARK, 0},
    { "@KA_stby", PB_CMD_ENTER_STANDBY, 0},
    #ifdef POCKETBOOK_PRO
    { "@KA_tmgr", PB_CMD_TASK_MANAGER, 0},
    { "@KA_lock", PB_CMD_LOCK_DEVICE, 0},
    { "@KA_otau", PB_CMD_OTA_UPDATE, 0},
    { "@KA_otad", PB_CMD_OTA_UPDATE_DEV, 0},
    #ifndef POCKETBOOK_PRO_PRO2
    { "@KA_sysp", PB_CMD_SYSTEM_PANEL, 0},
    #endif
    #ifdef POCKETBOOK_PRO_FW5
    { "@KA_ossp", PB_CMD_OPEN_SYSTEM_PANEL, 0},
    { "@KA_tmgr", PB_CMD_FRONT_LIGHT_TOGGLE, 0},
    #endif
    #endif
    { "@KA_stln", PB_CMD_STATUS_LINE, 0},
    { "@KA_fuup", PB_CMD_FULL_UPDATE, 0},
    { "@KA_invd", PB_CMD_INVERT_DISPLAY, 0},
    { "@KA_srch", MCMD_SEARCH, 0},
    { "@KA_dict", MCMD_DICT, 0},
    { "@KA_zmin", DCMD_ZOOM_IN, 0},
    { "@KA_zout", DCMD_ZOOM_OUT, 0},
    { "@KA_hidp", GCMD_PASS_TO_PARENT, 0},
    { "@KA_rtte", PB_CMD_ROTATE, 0},
    { "@KA_mmnu", PB_CMD_MAIN_MENU, 0},
    { "@KA_exit", MCMD_QUIT, 0},
    { "@KA_mp3o", PB_CMD_MP3, 1},
    { "@KA_mp3p", PB_CMD_MP3, 0},
    { "@KA_volp", PB_CMD_VOLUME, 3},
    { "@KA_volm", PB_CMD_VOLUME, -3},
    { "@KA_conf", MCMD_SETTINGS, 0},
    { "@KA_abou", MCMD_ABOUT, 0}
};

class CRPocketBookWindowManager : public CRGUIWindowManager
{
private:
    bool m_incommand;
    bool _startLogoPending = false;
#if defined(POCKETBOOK_PRO) && !defined(POCKETBOOK_PRO_PRO2)
    PBQuickMenuIcons _quickMenuIcons;
#endif
protected:
    LVHashTable<lString8, int> _pbTable;

    void initPocketBookActionsTable() {
        for (unsigned i = 0; i < sizeof(pbActions)/sizeof(pbActions[0]); i++) {
            _pbTable.set(lString8(pbActions[i].pbAction), i);
        }
    }
public:
#if defined(POCKETBOOK_PRO) && !defined(POCKETBOOK_PRO_PRO2)
    PBQuickMenuIcons &quickMenuIcons() { return _quickMenuIcons; }
#endif
    /// translate string by key, return default value if not found
    virtual lString32 translateString( const char * key, const char * defValue )
    {
        CRLog::trace("Translate(%s)", key);
        lString32 res;

        if (key && key[0] == '@') {
            const char * res8 = GetLangText((char *)key);
            res = Utf8ToUnicode( lString8(res8) );
        } else {
            res = Utf8ToUnicode( lString8(defValue) );
        }
        return res;
    }

    static CRPocketBookWindowManager * instance;

    virtual ~CRPocketBookWindowManager()
    {
        instance = NULL;
    }

    void getPocketBookCommand(char *name, int &commandId, int &commandParam)
    {
        int index = _pbTable.get(lString8(name));
        commandId = pbActions[index].commandId;
        commandParam = pbActions[index].commandParam;
        CRLog::trace("getPocketBookCommand(%s), index = %d, commandId = %d, commandParam=%d",
                     name, index, commandId, commandParam);
    }

    int getPocketBookCommandIndex(char *name)
    {
        return _pbTable.get(lString8(name));
    }

    int getPocketBookCommandIndex(int command, int param)
    {
        int ret = 0;
        for( unsigned i=0; i < sizeof(pbActions)/sizeof(pbActions[0]); i++) {
            if( pbActions[i].commandId == command &&
                pbActions[i].commandParam == param) {
                ret = i;
                break;
            }
        }
        return ret;
    }

    CRPocketBookWindowManager(int dx, int dy, int bpp)
        : CRGUIWindowManager(NULL), m_incommand(false), _pbTable(32)
    {
        CRPocketBookScreen * s = new CRPocketBookScreen(dx, dy, bpp);
        _orientation = pocketbook_orientations[GetOrientation()];
        _screen = s;
        _ownScreen = true;
        instance = this;
        initPocketBookActionsTable();
    }

    void restoreOrientation(int storedOrientation)
    {
        if (_orientation != storedOrientation)
            reconfigure(ScreenWidth(), ScreenHeight(), (cr_rotate_angle_t)storedOrientation);
        _startLogoPending = true;
    }

    void finishStartup()
    {
        _startLogoPending = false;
    }

    void showWaitIcon(lString32 filename, int progressPercent) override
    {
        if (_startLogoPending && !getSkin()->getImage(filename).isNull()) {
            _startLogoPending = false;
            LVPerfScope timing("startup.progress-background");
            const lChar32 *imgname = (_orientation & 1) ? U"cr3_logo_screen_landscape.png" : U"cr3_logo_screen.png";
            LVImageSourceRef img = getSkin()->getImage(imgname);
            if (!img.isNull())
                _screen->getCanvas()->Draw(img, 0, 0, _screen->getWidth(), _screen->getHeight());
            else
                _screen->getCanvas()->Clear(0xFFFFFF);
        }
        CRGUIWindowManager::showWaitIcon(filename, progressPercent);
    }

    // runs event loop
    virtual int runEventLoop()
    {
        return 0; // NO EVENT LOOP AVAILABLE
    }

    bool doCommand( int cmd, int params )
    {
        m_incommand = true;
        if ( !onCommand( cmd, params ) )
            return false;
        update( false );
        m_incommand = false;
        return true;
    }

    bool getBatteryStatus(int & percent, bool & charging) {
        charging = IsCharging() > 0; // TODO: find out values returned by the IsCharging() function.
        percent = GetBatteryPower(); // It seems that the GetBatteryPower() returns what needed here
        return true;
    }

    int hasKeyMapping(int key, int flags) {
        // NOTE: orientation related key substitution is performed by inkview
        for ( int i=_windows.length()-1; i>=0; i-- ) {
            if ( _windows[i]->isVisible() ) {
                int cmd, param;
                CRGUIAcceleratorTableRef accTable = _windows[i]->getAccelerators();

                if (!accTable.isNull() && accTable->translate( key, flags, cmd, param ) ) {
                    if (cmd != GCMD_PASS_TO_PARENT )
                        return cmd;
                }
            }
        }
        return -1;
    }
    bool onKeyPressed( int key, int flags )
    {
        CRLog::trace("CRPocketBookWindowManager::onKeyPressed(%d, %d)", key, flags);
        if (pbGlobals->isTranslateTimerRunning()) {
            CRGUIAcceleratorTableRef accTable = _accTables.get("dict");
            if (!accTable.isNull()) {
                int cmd, param;
                if (accTable->translate(key, flags, cmd, param)) {
                    switch (cmd) {
                    case PB_CMD_LEFT:
                    case PB_CMD_RIGHT:
                    case PB_CMD_UP:
                    case PB_CMD_DOWN:
                    case MCMD_CANCEL:
                    case MCMD_OK:
                        CRLog::trace("Killing translate timer, cmd = %d", cmd);
                        pbGlobals->killTranslateTimer();
                        if (cmd == MCMD_OK)
                            onCommand(PB_CMD_TRANSLATE, 0);
                        break;
                    default:
                        break;
                    }
                }
            }
        }
        return CRGUIWindowManager::onKeyPressed(key, flags);
    }
#ifdef BACKGROUND_CACHE_FILE_CREATION
    void scheduleCacheSwap(int delay = 1500)
    {
#ifdef POCKETBOOK_FW6
        SetWeakTimer("UpdateCacheTimer", cache_timer, delay);
#else
        SetHardTimer(const_cast<char *>("UpdateCacheTimer"), cache_timer, delay);
#endif
    }
    void cancelCacheSwap()
    {
        ClearTimer(cache_timer);
    }
    void updateCache();
#endif
};

int main_handler(int type, int par1, int par2);

CRPocketBookWindowManager * CRPocketBookWindowManager::instance = NULL;
V3DocViewWin * main_win = NULL;

#ifdef BACKGROUND_CACHE_FILE_CREATION
void CRPocketBookWindowManager::updateCache()
{
    if (!main_win || exiting || isStandByMode || !IsTaskActive()) return;
    if (m_incommand || !_events.empty() || isTouchMenuVisible ||
        main_win != getTopVisibleWindow() || GetEventHandler() != main_handler) {
        scheduleCacheSwap();
        return;
    }
    LVPerfScope timing("cache.save-slice");
    CRTimerUtil timeout(20);
    if (CR_TIMEOUT == main_win->getDocView()->updateCache(timeout)) {
        // Allow input between slices without waiting a full quarter-second per slice.
        scheduleCacheSwap(80);
    }
}

static void cache_timer()
{
    CRLog::trace("cache_timer()");
    CRPocketBookWindowManager::instance->updateCache();
}
#endif

void executeCommand(int commandId, int commandParam)
{
    CRPocketBookWindowManager::instance->onCommand(commandId, commandParam);
    CRPocketBookWindowManager::instance->processPostedEvents();
}

void quickMenuHandler(int choice)
{
    executeCommand(PB_QUICK_MENU_SELECT, choice);
}

void rotateHandler(int angle)
{
    executeCommand(PB_CMD_ROTATE_ANGLE_SET, angle);
}

void pageSelector(int page) {
    executeCommand(MCMD_GO_PAGE_APPLY, page);
}

void tocHandler(long long position)
{
    executeCommand(MCMD_GO_PAGE_APPLY, position);
}

#if 0 && defined(POCKETBOOK_PRO)
int listTocHandler(int action, int x, int y, int idx, int state)
{
    executeCommand(MCMD_GO_PAGE_APPLY, idx);
    return 0;
}
#endif

int main_handler(int type, int par1, int par2);
#ifdef POCKETBOOK_FW6
static void prefetchPageTimer();
static bool need_save_cover = false;
static void prepareStandbyCover();
static void scheduleCoverPreparation();
static void coverPreparationTimer();
static void scheduleReaderCheckpoint();
static void schedulePagePrefetch();
static void readerCheckpointTimer();
void stopStandByTimer();
void restartStandByTimer();
struct BookLoadEvent { int type, first, second; };
static std::vector<BookLoadEvent> deferredBookLoadEvents;
static void dispatchBookLoadEvents()
{
    auto events = std::move(deferredBookLoadEvents);
    deferredBookLoadEvents.clear();
    for (const auto &event : events) {
        if (!CRPocketBookWindowManager::instance)
            break;
        main_handler(event.type, event.first, event.second);
        if (event.type == EVT_EXIT)
            break;
    }
}
static unsigned long long startupPerfStart;
#endif

static int link_altParm = 0;
void handle_LinksContextMenu(int index)
{
    CRPocketBookWindowManager::instance->postCommand(index,
                                                     index == MCMD_GO_LINK ? 0 : link_altParm);
    CRPocketBookWindowManager::instance->processPostedEvents();
    CRPocketBookWindowManager::instance->resetTillUp();
}

void Draw4Bits(LVDrawBuf & src, lUInt8 *dest, int x, int y, int w, int h)
{
    pbPackGray4(src, dest, x, y, w, h);
}

ibitmap* LVImageSourceRef_to_ibitmab(LVImageSourceRef &img) {

    if( !img.isNull() ) {

        ibitmap *bmp = NewBitmap(img->GetWidth(), img->GetHeight());
        if (!bmp)
            return NULL;
        LVGrayDrawBuf tmpBufLock( img->GetWidth(), img->GetHeight(), bmp->depth );

        tmpBufLock.Draw(img, 0, 0, img->GetWidth(), img->GetHeight(), true);

        if(4 == bmp->depth) {
            Draw4Bits(tmpBufLock, bmp->data, 0, 0, img->GetWidth(), img->GetHeight());
        } else {
            memcpy(bmp->data, tmpBufLock.GetScanLine(0), bmp->height * bmp->scanline);
        }

        return bmp;
    }

    return NULL;
}

void CRPocketBookScreen::draw(int x, int y, int w, int h)
{
    if (m_bpp == 4) {
        Draw4Bits(*_front, _buf4bpp, x, y, w, h);
        Stretch(_buf4bpp, IMAGE_GRAY4, w, h, (w + 1)/2, x, y, w, h, 0);
    } else
        Stretch(_front->GetScanLine(y) + (m_bpp == 2 ? x/4 : x), m_bpp, w, h, _front->GetRowSize(), x, y, w, h, 0);
}

void CRPocketBookScreen::flush( bool full )
{
    LVPerfScope timing("screen.flush");
    // InkView owns the display until the keyboard closes.
    if (_keyboardOpen)
        return;
    if ( _updateRect.isEmpty() && !full && !getTurboUpdateEnabled() ) {
        CRLog::trace("CRGUIScreenBase::flush() - update rectangle is empty");
        return;
    }
    if ( !_front.isNull() && !_updateRect.isEmpty() && !full ) {
        // The reading screen uses a soft or full refresh regardless of pixel shades.
        const bool reading = main_win == CRPocketBookWindowManager::instance->getTopVisibleWindow();
        lvRect rc = pbSyncScreenRegion(*_canvas, *_front, _updateRect, _update_gray,
                                       !reading && !forcePartialBwUpdates);
        if ( rc.isEmpty() ) {
            // no actual changes
            _updateRect.clear();
            return;
        }
        _updateRect = rc;
    }
    if ( full) {
        _updateRect = getRect();
        // copy full screen to front buffer
        if (!_front.isNull())
            _canvas->DrawTo( _front.get(), 0, 0, 0, NULL );
    }
#ifdef POCKETBOOK_FW6
    const bool firstBookPaint = startupPerfStart && main_win &&
        main_win == CRPocketBookWindowManager::instance->getTopVisibleWindow() &&
        main_win->getDocView()->IsDrawed();
    if (firstBookPaint)
        LVPerfScope::logElapsed("startup.first-paint", startupPerfStart);
#endif
    update( _updateRect, full );
    _updateRect.clear();
#ifdef POCKETBOOK_FW6
    if (firstBookPaint) {
        LVPerfScope::logElapsed("startup.first-refresh", startupPerfStart);
        startupPerfStart = 0;
    }
    scheduleReaderCheckpoint();
    schedulePagePrefetch();
#endif
}

void CRPocketBookScreen::update( const lvRect & rc2, bool full )
{
    if (rc2.isEmpty() && !full)
        return;
    bool isDocWnd = (main_win == CRPocketBookWindowManager::instance->getTopVisibleWindow());
    lvRect rc = rc2;
    rc.left &= ~3;
    rc.right = (rc.right + 3) & ~3;

    if( forcePartialUpdates )
        full = false;
    else if (!_forceSoft && ( isDocWnd || rc.height() > 400)
#if ENABLE_UPDATE_MODE_SETTING==1
        && checkFullUpdateCounter()
#endif
        )
        full = true;
    else if (!_forceSoft)
        full = false;

    const bool refreshFull = full || forceFullUpdates;
    if (refreshFull)
        draw(0, 0, _front->GetWidth(), _front->GetHeight());
    else
        draw(rc.left, rc.top, rc.width(), rc.height());

    LVPerfScope refreshTiming("screen.refresh-submit");
    if (refreshFull) {
        FullUpdate();
        resetFullUpdateCounter();
    } else {
        if (!isDocWnd && rc.height() < 300) {
            if (_update_gray && !forcePartialBwUpdates) {
                PartialUpdate(rc.left, rc.top, rc.width(), rc.height());
                CRLog::trace("PartialUpdate(%d, %d, %d, %d)", rc.left, rc.top, rc.right, rc.bottom);
            } else {
                PartialUpdateBW(rc.left, rc.top, rc.width(), rc.height());
                CRLog::trace("PartialUpdateBW(%d, %d, %d, %d)", rc.left, rc.top, rc.right, rc.bottom);
            }
        } else if( !forcePartialBwUpdates ) {
            SoftUpdate();
        }
        else {
            PartialUpdateBW(0, 0, ScreenWidth(), ScreenHeight());
        }
    }
}

class CRPocketBookInkViewWindow : public CRGUIWindowBase
{
protected:
    virtual void draw()
    {
        /*
         *	iv_handler handler = GetEventHandler();
         *	if (handler != main_handler)
         *		SendEvent(handler, EVT_REPAINT, 0, 0);
         */
        CRLog::trace("CRPocketBookInkViewWindow::draw()");
    }
    virtual void showWindow() = 0;
public:
    CRPocketBookInkViewWindow( CRGUIWindowManager * wm )
        : CRGUIWindowBase( wm )	{ }
    virtual bool onCommand( int command, int params = 0 )
    {
        CRLog::trace("CRPocketBookInkViewWindow::onCommand(%d, %d)", command, params);
        switch(command) {
        case PB_QUICK_MENU_SELECT:
        case PB_CMD_ROTATE_ANGLE_SET:
        case MCMD_GO_PAGE_APPLY:
        case GCMD_PASS_TO_PARENT:
            _wm->postCommand(command, params);
            _wm->closeWindow( this );
            return true;
        default:
            CRLog::trace("CRPocketBookInkViewWindow::onCommand() - unhandled");
        }
        return true;
    }
    virtual bool onTouch( int x, int y, CRGUITouchEventType evType )
    {
        _wm->postEvent( new CRGUITouchEvent(x, y, evType) );
        _wm->closeWindow( this );
        return true;

    }
    virtual bool onKeyPressed( int key, int flags )
    {
        _wm->postEvent( new CRGUIKeyDownEvent(key, flags) );
        _wm->closeWindow( this );
        return true;
    }
    virtual ~CRPocketBookInkViewWindow()
    {
        CRLog::trace("~CRPocketBookInkViewWindow()");
    }
    virtual void activated()
    {
        showWindow();
    }
};

class CRPocketBookKeyboardWindow : public CRPocketBookInkViewWindow
{
public:
    enum class Mode { BookSearch, DictionarySearch, PageNumber, PresetName, ChapterSearch, SettingsSearch, PrintedPage };
private:
    Mode _mode;
    std::function<void(const lString32 &)> _submit;
    char _query[KEY_BUFFER_LEN];
#ifdef POCKETBOOK_FW6
    lvRect _searchButton;
    bool _pressed = false;

    void drawSearchButton()
    {
        irect keyboard{};
        GetKeyboardRect(&keyboard);
        const int height = std::min(keyboard.y, pbCrFontSize * 2);
        if (height <= 0 || keyboard.w <= 0 || !pbCrFont)
            return;

        const char *label = _("Search");
        SetFont(pbCrFont, BLACK);
        const int width = std::min(keyboard.w, StringWidth(label) + pbCrFontSize * 2);
        _searchButton = lvRect(keyboard.x, keyboard.y - height, keyboard.x + width, keyboard.y);
        FillArea(_searchButton.left, _searchButton.top, width, height, WHITE);
        DrawRect(_searchButton.left, _searchButton.top, width, height, BLACK);
        DrawTextRect(_searchButton.left, _searchButton.top, width, height, label, ALIGN_CENTER | VALIGN_MIDDLE);
        PartialUpdateBW(_searchButton.left, _searchButton.top, width, height);
    }
#endif

    static void keyboardDone(char *text)
    {
        auto *wm = CRPocketBookWindowManager::instance;
        auto *window = dynamic_cast<CRPocketBookKeyboardWindow *>(wm->getTopVisibleWindow());
        if (!window)
            return;

        lString32 word = text ? Utf8ToUnicode(text) : lString32();
        word.trim();
        auto submit = std::move(window->_submit);
        wm->closeWindow(window);
        if (word.empty()) {
            // InkView has painted over the framebuffer independently of our front buffer.
            wm->update(true);
        } else {
            submit(word);
        }
    }

    void showWindow() override
    {
        _wm->update(false);
        CRPocketBookScreen::instance->setKeyboardOpen(true);
        const bool pageNumber = _mode == Mode::PageNumber;
        const bool dictionary = _mode == Mode::DictionarySearch;
        const bool preset = _mode == Mode::PresetName;
        const char *title = preset ? _("Preset name") : pageNumber ? "@Page" :
            dictionary ? _("Edit word") :
            _mode == Mode::SettingsSearch ? _("Search Settings") :
            _mode == Mode::ChapterSearch ? _("Find chapter") :
            _mode == Mode::PrintedPage ? _("Printed page") : _("Search");
        int flags = pageNumber ? KBD_NUMERIC : 0;
#ifdef POCKETBOOK_FW6
        if (!pageNumber && !preset && _mode != Mode::PrintedPage && QueryTouchpanel())
            flags = KBD_PASSEVENTS;
#endif
        if (dictionary)
            OpenCustomKeyboard(DICKEYBOARD, title, _query, sizeof(_query), flags, keyboardDone);
        else
            OpenKeyboard(title, _query, sizeof(_query), flags, keyboardDone);
#ifdef POCKETBOOK_FW6
        if (!IsKeyboardOpened())
            keyboardDone(nullptr);
        else if (flags == KBD_PASSEVENTS)
            drawSearchButton();
#endif
    }

public:
    CRPocketBookKeyboardWindow(CRGUIWindowManager *wm, Mode mode, const lString32 &initialText,
                               std::function<void(const lString32 &)> submit)
        : CRPocketBookInkViewWindow(wm), _mode(mode), _submit(std::move(submit))
    {
        _fullscreen = false;
        _rect.clear();
        LVCopyUtf8(_query, sizeof(_query), UnicodeToUtf8(initialText).c_str());
    }

    void closing() override { CRPocketBookScreen::instance->setKeyboardOpen(false); }
    bool onCommand(int, int) override { return true; }
    bool onKeyPressed(int key, int) override
    {
#ifdef POCKETBOOK_FW6
        if (key == IV_KEY_BACK && IsKeyboardOpened())
            CloseKeyboard();
#endif
        return true;
    }
    bool onTouch(int x, int y, CRGUITouchEventType event) override
    {
#ifdef POCKETBOOK_FW6
        const bool inside = _searchButton.isPointInside(lvPoint(x, y));
        if (event == CRTOUCH_DOWN)
            _pressed = inside;
        else if (event == CRTOUCH_UP) {
            const bool submit = _pressed && inside;
            _pressed = false;
            if (submit && IsKeyboardOpened()) {
                // InkView maps code 9 to the current layout's OK key. Its normal
                // completion callback supplies the live text, including IME edits.
                SendEvent(GetEventHandler(), EVT_LETTER, 9, 0);
            }
        } else if (!inside || event != CRTOUCH_MOVE) {
            _pressed = false;
        }
#endif
        return true;
    }
};

void pbOpenSearchKeyboard(CRGUIWindowManager *wm, const lString32 &query,
                          std::function<void(const lString32 &)> submit)
{
    wm->activateWindow(new CRPocketBookKeyboardWindow(wm, CRPocketBookKeyboardWindow::Mode::BookSearch,
                                                      query, std::move(submit)));
}

void pbOpenChapterSearchKeyboard(CRGUIWindowManager *wm, const lString32 &query,
                                 std::function<void(const lString32 &)> submit)
{
    wm->activateWindow(new CRPocketBookKeyboardWindow(wm, CRPocketBookKeyboardWindow::Mode::ChapterSearch,
                                                      query, std::move(submit)));
}

#ifdef POCKETBOOK_FW6
void pbOpenSettingsSearchKeyboard(CRGUIWindowManager *wm, const lString32 &query,
                                  std::function<void(const lString32 &)> submit)
{
    wm->activateWindow(new CRPocketBookKeyboardWindow(wm, CRPocketBookKeyboardWindow::Mode::SettingsSearch,
                                                      query, std::move(submit)));
}

void pbOpenPresetKeyboard(CRGUIWindowManager *wm, std::function<void(const lString32 &)> submit)
{
    wm->activateWindow(new CRPocketBookKeyboardWindow(wm, CRPocketBookKeyboardWindow::Mode::PresetName,
                                                      lString32(), std::move(submit)));
}
#endif

class CRSearchResultItem : public CRMenuItem
{
    LVDocView::SearchResult _result;

    static lString32 label(const LVDocView::SearchResult &result)
    {
        if (!result.chapter.empty())
            return result.chapter;
        lString32 page(_("Page $1"));
        page.replaceParam(1, lString32::itoa(result.page + 1));
        return page;
    }

public:
    CRSearchResultItem(CRMenu *menu, LVDocView::SearchResult result)
        : CRMenuItem(menu, 0, label(result), LVImageSourceRef(), LVFontRef()), _result(std::move(result)) {}
    lString32 getSubmenuValue() override { return _result.snippet; }
    const LVDocView::SearchResult &result() const { return _result; }
};

class CRPocketBookSearchResultsWindow : public CRFullScreenMenu
{
    using Status = LVDocView::PageSearchStatus;
    using Clock = std::chrono::steady_clock;
    LVDocView *_view;
    ldomDocument *_document;
    lString32 _query;
    std::function<void(int)> _finish;
    lUInt32 _renderingHash = 0;
    bool _scanning = false;
    bool _hasResults = false;
    bool _changed = false;
    Clock::time_point _lastPaint;

    void setPlaceholder(const char *label)
    {
        _items.clear();
        addItem(new CRMenuItem(this, 0, label, LVImageSourceRef(), LVFontRef()));
    }

    void scanSlice(bool first)
    {
        if (_view->getDocument() != _document) {
            closeMenu(0);
            return;
        }
        std::vector<LVDocView::SearchResult> matches;
        const auto status = _view->continueSearchResults(matches);
        if (status == Status::Canceled && !first) {
            closeMenu(0);
            return;
        }
        if (!matches.empty()) {
            if (!_hasResults)
                _items.clear();
            for (auto &match : matches)
                addItem(new CRSearchResultItem(this, std::move(match)));
            _hasResults = _changed = true;
        }
        _scanning = status == Status::Pending;
        if (!_scanning && !_hasResults)
            setPlaceholder(_("No matching passages."));

        const auto now = Clock::now();
        if (first || !_scanning || (_changed && now - _lastPaint >= std::chrono::milliseconds(100))) {
            _lastPaint = now;
            _changed = false;
            invalidateControls();
            _pageUpdate = true;
            setDirty();
            _wm->update(first);
        }
        if (_scanning)
            SetWeakTimer("BookSearchResults", resultsTimer, 1);
    }

    void drawTitleBar() override
    {
        if (!isSettingsEditor()) {
            CRFullScreenMenu::drawTitleBar();
            return;
        }
        drawReaderHeader(_label, _scanning ? lString32(_("Searching...")) : _query,
                         settingsFont(), settingsFont(true), lString32(_("Back")),
                         lString32(_("Read")), BTN_SETTINGS_DONE);
    }

    bool onItemSelect(int index, int) override
    {
        if (index < 0 || index >= _items.length())
            return true;
        auto *item = dynamic_cast<CRSearchResultItem *>(_items[index]);
        if (!item || _view->getDocument() != _document)
            return true;
        const int page = _view->jumpToSearchResult(item->result(), _renderingHash);
        if (page >= 0) {
            auto *wm = _wm;
            auto finish = std::move(_finish);
            closeMenu(0);
            finish(page);
            wm->update(true);
        }
        return true;
    }

public:
    CRPocketBookSearchResultsWindow(CRGUIWindowManager *wm, LVDocView *view, const lString32 &query,
                                     lvRect rect, std::function<void(int)> finish)
        : CRFullScreenMenu(wm, 0, lString32(_("Results")), 8, rect),
          _view(view), _document(view->getDocument()), _query(query), _finish(std::move(finish))
    {
        setAccelerators(wm->getAccTables().get("menu"));
        reconfigure(0);
        setPlaceholder(_("Searching..."));
    }

    void start()
    {
        _scanning = _view->beginSearchResults(_query);
        _renderingHash = _view->getDocumentRenderingHash();
        scanSlice(true);
    }

    static CRPocketBookSearchResultsWindow *top()
    {
        auto *wm = CRPocketBookWindowManager::instance;
        return wm ? dynamic_cast<CRPocketBookSearchResultsWindow *>(wm->getTopVisibleWindow()) : nullptr;
    }

    static void resultsTimer()
    {
        auto *window = top();
        if (!window || !window->_scanning)
            return;
        if (IsTaskActive() && GetEventHandler() == main_handler && !isStandByMode)
            window->scanSlice(false);
        else
            window->closeMenu(0);
    }

    static void cancelActive()
    {
        auto *window = top();
        if (window && window->_scanning)
            window->closeMenu(0);
    }

    void covered() override { ClearTimer(resultsTimer); }
    void reactivated() override
    {
        if (_scanning)
            SetWeakTimer("BookSearchResults", resultsTimer, 1);
    }
    void closing() override
    {
        ClearTimer(resultsTimer);
        if (_scanning)
            _view->cancelPageSearch();
    }
    bool onKeyPressed(int key, int flags) override
    {
        if (key == IV_KEY_BACK) {
            auto *event = new CRGUICommandEvent(MCMD_CANCEL, 0);
            event->setTargetWindow(this);
            _wm->postEvent(event);
            return true;
        }
        return CRFullScreenMenu::onKeyPressed(key, flags);
    }
    bool onCommand(int command, int params) override
    {
        if (command == DCMD_BUTTON_PRESSED && params == BTN_SETTINGS_DONE) {
            auto *wm = _wm;
            auto finish = std::move(_finish);
            closeMenu(0);
            finish(-1);
            wm->update(true);
            return true;
        }
        return CRFullScreenMenu::onCommand(command, params);
    }
};

#ifdef POCKETBOOK_FW6
class CREditionRecoveryItem : public CRMenuItem
{
    lString32 _detail;

public:
    CREditionRecoveryItem(CRMenu *menu, const lString32 &label, const lString32 &detail)
        : CRMenuItem(menu, 0, label, LVImageSourceRef(), LVFontRef()), _detail(detail) {}
    lString32 getSubmenuValue() override { return _detail; }
};

class CREditionRecoveryMenu : public CRFullScreenMenu
{
    LVDocView::EditionRecovery _preview;
    std::function<void(const LVDocView::EditionRecovery &)> _recover;
    bool _hasMatches = false;

    void drawTitleBar() override
    {
        drawReaderHeader(_label, _preview.title, settingsFont(), settingsFont(true), lString32(_("Cancel")),
                         _hasMatches ? lString32(_("Recover")) : lString32(), BTN_SETTINGS_DONE);
    }

    bool onItemSelect(int, int) override { return true; }

public:
    CREditionRecoveryMenu(CRGUIWindowManager *wm, LVDocView &view, LVDocView::EditionRecovery preview,
                          lvRect rect, std::function<void(const LVDocView::EditionRecovery &)> recover)
        : CRFullScreenMenu(wm, 0, lString32(_("Recover progress")), 8, rect),
          _preview(std::move(preview)), _recover(std::move(recover))
    {
        setSkinName(lString32("#settings"));
        enableActionMenu(lString32("CoolReader"), readerUiDpi());
        setAccelerators(wm->getAccTables().get("menu"));
        for (auto &entry : _preview.entries) {
            lString32 label, detail;
            if (entry.source.getType() == bmkt_lastpos) {
                label = _("Last reading position");
            } else {
                lString32 description = entry.source.getCommentText();
                if (description.empty())
                    description = entry.source.getPosText();
                if (description.empty())
                    description = entry.source.getTitleText();
                label = _("Bookmark");
                if (!description.empty())
                    label += U" · " + description;
            }
            switch (entry.status) {
            case LVDocView::EditionMatch::Matched: {
                _hasMatches = true;
                detail = _("Page $1");
                detail.replaceParam(1, lString32::itoa(view.getBookmarkPage(entry.start) + 1));
                const auto chapter = CRBookmark::getChapterName(entry.start);
                if (!chapter.empty())
                    detail += U" · " + chapter;
                break;
            }
            case LVDocView::EditionMatch::Ambiguous:
                detail = _("Multiple matches");
                break;
            case LVDocView::EditionMatch::Missing:
                detail = _("No match");
                break;
            }
            addItem(new CREditionRecoveryItem(this, label, detail));
        }
        reconfigure(0);
    }

    bool onCommand(int command, int params) override
    {
        if ((command == DCMD_BUTTON_PRESSED || command == DCMD_BUTTON_PRESSED_LONG) && params == BTN_SETTINGS_DONE) {
            if (_hasMatches) {
                auto recover = std::move(_recover);
                auto preview = std::move(_preview);
                auto *wm = _wm;
                closeMenu(0);
                recover(preview);
                wm->update(true);
            }
            return true;
        }
        return CRFullScreenMenu::onCommand(command, params);
    }
};
#endif

class CRPocketBookSearchWindow : public CRSelNavigationDialog
{
    using Status = LVDocView::PageSearchStatus;
    int _direction = 1;
    bool _wrapped = false;

    bool hasResultsAction() const override { return true; }

    void openResults()
    {
        if (_searching) {
            ClearTimer(searchTimer);
            _mainwin->getDocView()->cancelPageSearch();
            setSearching(false);
        }
        auto *results = new CRPocketBookSearchResultsWindow(_wm, _mainwin->getDocView(), _pattern,
            _wm->getScreen()->getRect(), [this](int page) {
                if (page < 0) {
                    CRSelNavigationDialog::onCommand(MCMD_OK, 0);
                    return;
                }
                _searchPage = page;
                _mainwin->setDirty();
            });
        _wm->activateWindow(results);
        results->start();
    }

    bool wrapSearch()
    {
        _wrapped = true;
        return _mainwin->getDocView()->beginPageSearch(_pattern, -1, _direction, _searchPage);
    }

    void setSearching(bool searching)
    {
        _searching = searching;
        reconfigure(0);
    }

    void finishSearch(Status status, int page, bool restoreKeyboard)
    {
        auto *wm = _wm;
        setSearching(false);
        if (status == Status::Found) {
            _searchPage = page;
            _mainwin->setDirty();
        } else if (_searchPage < 0) {
            wm->closeWindow(this);
            wm->update(restoreKeyboard);
            if (status == Status::NotFound)
                Message(ICON_INFORMATION, _("Search"), "@No_more_matches", 2000);
            return;
        } else {
            _mainwin->setDirty();
        }
        wm->update(restoreKeyboard);
    }

    void runSlice(bool firstSlice, bool restoreKeyboard = false)
    {
        int page = -1;
        Status status = _mainwin->getDocView()->continuePageSearch(page);
        if (status == Status::NotFound && !_wrapped && wrapSearch())
            status = Status::Pending;
        if (status == Status::Pending) {
            if (firstSlice)
                _wm->update(restoreKeyboard);
            SetWeakTimer("BookSearch", searchTimer, 1);
        } else {
            finishSearch(status, page, restoreKeyboard);
        }
    }

    void beginSearch(int origin, int direction, bool restoreKeyboard)
    {
        if (_searching)
            return;
        _direction = direction;
        _wrapped = false;
        setSearching(true);
        if (_mainwin->getDocView()->beginPageSearch(_pattern, origin, direction, _searchPage) || wrapSearch())
            runSlice(true, restoreKeyboard);
        else
            finishSearch(Status::NotFound, -1, restoreKeyboard);
    }

    void moveBy(int direction) override
    {
        beginSearch(_searchPage < 0 ? 0 : 1, direction, false);
    }

    void cancelSearch(bool redraw)
    {
        if (!_searching)
            return;
        auto *wm = _wm;
        ClearTimer(searchTimer);
        _mainwin->getDocView()->cancelPageSearch();
        setSearching(false);
        if (_searchPage < 0)
            wm->closeWindow(this);
        else
            _mainwin->setDirty();
        if (redraw)
            wm->update(false);
    }

public:
    CRPocketBookSearchWindow(CRGUIWindowManager *wm, CRViewDialog *mainwin, const lString32 &query)
        : CRSelNavigationDialog(wm, mainwin, query)
    {
    }

    void start() { beginSearch(0, 1, true); }

    static CRPocketBookSearchWindow *top()
    {
        auto *wm = CRPocketBookWindowManager::instance;
        return wm ? dynamic_cast<CRPocketBookSearchWindow *>(wm->getTopVisibleWindow()) : nullptr;
    }

    static void searchTimer()
    {
        auto *window = top();
        if (!window || !window->_searching)
            return;
        if (IsTaskActive() && GetEventHandler() == main_handler && !isStandByMode)
            window->runSlice(false);
        else
            window->cancelSearch(false);
    }

    static void cancelActiveSearch()
    {
        CRPocketBookSearchResultsWindow::cancelActive();
        if (auto *window = top())
            window->cancelSearch(false);
    }

    void covered() override
    {
        if (_searching)
            ClearTimer(searchTimer);
    }

    void reactivated() override
    {
        if (_searching)
            SetWeakTimer("BookSearch", searchTimer, 1);
    }

    void closing() override
    {
        if (_searching)
            _mainwin->getDocView()->cancelPageSearch();
    }

    bool onKeyPressed(int key, int flags) override
    {
        if (_searching && key == IV_KEY_BACK) {
            auto *event = new CRGUICommandEvent(MCMD_CANCEL, 0);
            event->setTargetWindow(this);
            _wm->postEvent(event);
            return true;
        }
        return CRSelNavigationDialog::onKeyPressed(key, flags);
    }

    bool onCommand(int command, int params) override
    {
        if (command == PB_CMD_SEARCH_RESULTS) {
            openResults();
            return true;
        }
        if (!_searching)
            return CRSelNavigationDialog::onCommand(command, params);
        if (command == MCMD_CANCEL || command == MCMD_OK)
            cancelSearch(true);
        return true;
    }
};

class CRPocketBookQuickMenuWindow : public CRPocketBookInkViewWindow
{
private:
    // 3x3 menu
    ibitmap *_menuBitmap;
    const char **_strings;
#if defined(POCKETBOOK_FW6) && defined(POCKETBOOK_PRO) && !defined(POCKETBOOK_PRO_PRO2)
    PBQuickMenuAssignments _assignments{};
#endif

    // Touch top
    int icon_width;
    int icon_height;
    int icon_space;

    // Touch bottom
    int bottomH;
    int bottomY;
    int barW;
    int barX1;
    int barX2;
    int barY;
    int textW;
    int textH;
    int textX;
    int textY;

    // Track events
    bool draggingPage = false;
    int previewPage = 0;
    lvRect previewCancel;
    lvRect previewJump;

    #if defined(POCKETBOOK_PRO) && !defined(POCKETBOOK_PRO_PRO2)
    int ScrubberPageAt(int x) const {
        auto *doc = main_win->getDocView();
        const int page = pbQuickMenuPageAt(x, barX1, barW, doc->getPageCount());
        // Both pages of a spread lead to the same destination.
        if (page > 0 && doc->getVisiblePageCount() == 2)
            return ((page - 1) & ~1) + 1;
        return page;
    }

    bool DrawPagePreview(int page) {
        LVPerfScope timing("quick-menu.preview");
        auto *doc = main_win->getDocView();
        const int width = ScreenWidth();
        const int gap = max(6, icon_height / 5);
        const int previewBottom = bottomY - textH - round(textH / 2);
        const int controlsHeight = max(icon_height, 2 * textH);
        const int controlsTop = previewBottom - gap - controlsHeight;
        const int maxImageWidth = width - 4 * gap;
        const int maxImageHeight = controlsTop - 2 * gap;
        if (maxImageWidth <= 0 || maxImageHeight <= 0)
            return false;

        LVGrayDrawBuf fullPage(0, 0, 8);
        if (!doc->drawPagePreview(fullPage, page - 1))
            return false;
        const int pageWidth = fullPage.GetWidth();
        const int pageHeight = fullPage.GetHeight();
        const int imageWidth = max(1, min(maxImageWidth, maxImageHeight * pageWidth / pageHeight));
        const int imageHeight = max(1, imageWidth * pageHeight / pageWidth);
        const int imageX = (width - imageWidth) / 2;
        const int imageY = (controlsTop - imageHeight) / 2;
        LVGrayDrawBuf image(imageWidth, imageHeight, 8);
        image.DrawRescaled(&fullPage, 0, 0, imageWidth, imageHeight, 0);

        const bool firstPreview = !hasPagePreview();
        if (firstPreview) {
            const int buttonWidth = min(max(width / 4, icon_height * 3), (width - 3 * gap) / 2);
            const int left = (width - 2 * buttonWidth - gap) / 2;
            const int jumpLeft = left + buttonWidth + gap;
            previewCancel = lvRect(left, controlsTop, left + buttonWidth, controlsTop + controlsHeight);
            previewJump = lvRect(jumpLeft, controlsTop, jumpLeft + buttonWidth, controlsTop + controlsHeight);

            FillArea(0, 0, width, previewBottom, 0xeeeeee);
            DrawRect(imageX - 1, imageY - 1, imageWidth + 2, imageHeight + 2, BLACK);
            DrawRect(left, controlsTop, buttonWidth, controlsHeight, BLACK);
            FillArea(jumpLeft, controlsTop, buttonWidth, controlsHeight, BLACK);
            const int align = ALIGN_CENTER | VALIGN_MIDDLE | DOTS;
            SetFont(pbCrFont, BLACK);
            DrawTextRect(left + gap, controlsTop, buttonWidth - 2 * gap, controlsHeight, _("Cancel"), align);
            SetFont(pbCrFont, WHITE);
            DrawTextRect(jumpLeft + gap, controlsTop, buttonWidth - 2 * gap, controlsHeight, _("Go to page"), align);
        }
        Stretch(image.GetScanLine(0), IMAGE_GRAY8, imageWidth, imageHeight, image.GetRowSize(),
                imageX, imageY, imageWidth, imageHeight, 0);
        if (firstPreview)
            PartialUpdate(0, 0, width, previewBottom);
        else
            PartialUpdate(imageX, imageY, imageWidth, imageHeight);
        return true;
    }

    void ConfirmPagePreview() {
        const int page = previewPage;
        if (page == main_win->getDocView()->getCurPage() + 1) {
            SelfClose();
        } else {
            SelfCloseNoUpdate();
            pageSelector(page);
        }
    }
    #endif

public:
    static CRPocketBookQuickMenuWindow* instance;

    CRPocketBookQuickMenuWindow( CRGUIWindowManager * wm, ibitmap *menu_bitmap, const char **strings)
        : CRPocketBookInkViewWindow( wm ), _menuBitmap(menu_bitmap), _strings(strings) {
            instance = this;
        }

#if defined(POCKETBOOK_FW6) && defined(POCKETBOOK_PRO) && !defined(POCKETBOOK_PRO_PRO2)
    void setAssignments(const PBQuickMenuAssignments &assignments) { _assignments = assignments; }
#endif

    ~CRPocketBookQuickMenuWindow() override {
        if (instance == this) {
            instance = nullptr;
            isTouchMenuVisible = false;
        }
    }

    virtual void showWindow() {
        CRLog::trace("CRPocketBookQuickMenuWindow::showWindow()");


    #if defined(POCKETBOOK_PRO) && !defined(POCKETBOOK_PRO_PRO2)
        // Touch menu
        if( TouchMenuCanBeUsed() )
            OpenTouchMenu();
        // Or old menu
        else
    #endif
            OpenMenu3x3(_menuBitmap, _strings, quickMenuHandler);
    }

    #if defined(POCKETBOOK_PRO) && !defined(POCKETBOOK_PRO_PRO2)

    static void DiscardPagePreview() {
        if (instance && instance->previewPage > 0)
            instance->CloseTouchMenu();
    }

    bool hasPagePreview() const { return previewPage > 0; }

    bool onKeyPressed(int key, int flags) override {
        if (!hasPagePreview())
            return CRPocketBookInkViewWindow::onKeyPressed(key, flags);
        if (key == IV_KEY_BACK)
            SelfClose();
        else if (key == IV_KEY_OK && flags == 0)
            ConfirmPagePreview();
        return true;
    }

    virtual bool onTouch( int x, int y, CRGUITouchEventType evType ) {
        CRLog::trace("CRPocketBookQuickMenuWindow::onTouch(%d, %d, ?)", x, y);

        // PRESS
        if( evType == CRTOUCH_DOWN ) {
            CRLog::trace("CRPocketBookQuickMenuWindow::onTouch(): CRTOUCH_DOWN");

            finger1.start.x = x;
            finger1.start.y = y;

            // BOTTOM Page Bar
            if( y >= bottomY + (int)(bottomH/2) && y < bottomY+bottomH ) {
                CRLog::trace("CRPocketBookQuickMenuWindow::onTouch(): bottom page bar");
                draggingPage = true;
            }
            else {
                draggingPage = false;
            }
        }

        // DRAG
        else if( evType == CRTOUCH_MOVE ) {
            CRLog::trace("CRPocketBookQuickMenuWindow::onTouch(): CRTOUCH_MOVE");

            // BOTTOM
            if( draggingPage ) {
                CRLog::trace("CRPocketBookQuickMenuWindow::onTouch(): draggingPage");
                DrawBottom(true, -1, x);
            }
        }

        // LONG
        else if( evType == CRTOUCH_DOWN_LONG ) {
            CRLog::trace("CRPocketBookQuickMenuWindow::onTouch(): CRTOUCH_DOWN_LONG");

            if (hasPagePreview()) {
                draggingPage = false;
                DrawBottom(true, previewPage, -1);
                return true;
            }

            // TOP
            if( max(finger1.start.y, y) <= icon_height ) {
                CRLog::trace("CRPocketBookQuickMenuWindow::onTouch(): TOP");

                // Match tapped icon
                int position = icon_space;
                for( int i = 0; i < pbQuickMenuIconCount; i++ ) {

                    // If found icon
                    if( x >= position && x <= position + icon_width ) {
                        IconTapped(i, position, CRTOUCH_DOWN_LONG);
                        return true;
                    }

                    // Increase position
                    position += icon_width + icon_space;
                }

                return true;
            }

            // If tapped the reading area
            SelfCloseFullUpdate();
            return true;
        }

        // RELEASE
        else if( evType == CRTOUCH_UP ) {
            CRLog::trace("CRPocketBookQuickMenuWindow::onTouch(): CRTOUCH_UP");

            if (draggingPage) {
                draggingPage = false;
                const int page = ScrubberPageAt(x);
                if (page > 0 && page != previewPage && DrawPagePreview(page))
                    previewPage = page;
                DrawBottom(true, hasPagePreview() ? previewPage : -1, -1);
                return true;
            }

            if (hasPagePreview()) {
                const lvPoint end(x, y);
                if (previewCancel.isPointInside(finger1.start) && previewCancel.isPointInside(end))
                    SelfClose();
                else if (previewJump.isPointInside(finger1.start) && previewJump.isPointInside(end))
                    ConfirmPagePreview();
                return true;
            }

            // TOP
            if( max(finger1.start.y, y) <= icon_height ) {
                CRLog::trace("CRPocketBookQuickMenuWindow::onTouch(): TOP");

                // Match tapped icon
                int position = icon_space;
                for( int i = 0; i < pbQuickMenuIconCount; i++ ) {

                    // If found icon
                    if( x >= position && x <= position + icon_width ) {
                        IconTapped(i, position, CRTOUCH_UP);
                        return true;
                    }

                    // Increase position
                    position += icon_width + icon_space;
                }

                return true;
            }

            // Go to page (progress text)
            if( y >= bottomY && y < bottomY+(int)(bottomH/2) ) {
                CRLog::trace("CRPocketBookQuickMenuWindow::onTouch(): Bottom");

                if( x >= textX-20 && x <= textX+textW+20 ) {
                    CRLog::trace("CRPocketBookQuickMenuWindow::onTouch(): progress text");
                    auto *doc = main_win->getDocView();
                    const int currentPage = doc->getCurPage() + 1;
                    auto *wm = _wm;
                    SelfCloseNoUpdate();
                    wm->activateWindow(new CRPocketBookKeyboardWindow(wm, CRPocketBookKeyboardWindow::Mode::PageNumber,
                        lString32::itoa(currentPage), [wm, doc](const lString32 &text) {
                            const int page = pbQuickMenuRequestedPage(text, doc->getPageCount());
                            if (page > 0)
                                pageSelector(page);
                            else
                                wm->update(true);
                        }));
                    return true;
                }
                return true;
            }

            // If tapped the reading area
            SelfCloseFullUpdate();
            return true;
        }

        return true;
    }

    PBQuickMenuLayout iconLayout() const {
        return {ScreenWidth(), ScreenHeight(), icon_width, icon_height, icon_space, GetOrientation()};
    }

    virtual void IconTapped(int iconKey, int position, CRGUITouchEventType evType) {
        CRLog::trace("CRPocketBookQuickMenuWindow::IconTapped(%d, %d)", iconKey, position);
        const bool bookmarked = strcmp(pbQuickMenuIconNames[iconKey], "bookmarks") == 0 &&
                                main_win->getDocView()->currentPageIsBookmarked();
        auto *wm = CRPocketBookWindowManager::instance;
        if (wm->quickMenuIcons().drawPressed(wm->getSkin(), iconLayout(), bookmarked, iconKey))
            PartialUpdateBW(position, 0, icon_width, icon_height);

#ifdef POCKETBOOK_FW6
        const auto *shortcut = _assignments[iconKey];
#endif
        // Close current window
        SelfCloseNoUpdate();

#ifdef POCKETBOOK_FW6
        if (shortcut) {
            executeCommand(shortcut->command, shortcut->parameter);
            return;
        }
#endif
        // Execute proper command
        if( strcmp(pbQuickMenuIconNames[iconKey], "home") == 0 ) {
            executeCommand(PB_QUICK_MENU_SELECT, 1);
        }
        else if( strcmp(pbQuickMenuIconNames[iconKey], "toc") == 0 ) {
            executeCommand(PB_QUICK_MENU_SELECT, 7);
        }
        else if( strcmp(pbQuickMenuIconNames[iconKey], "cite") == 0 ) {
            executeCommand(MCMD_CITES_LIST, 0);
        }
        else if( strcmp(pbQuickMenuIconNames[iconKey], "bookmarks") == 0 ) {
            if( evType == CRTOUCH_UP ) {
                executeCommand(PB_QUICK_MENU_SELECT, 3);
            }
            else if( evType == CRTOUCH_DOWN_LONG ) {
                executeCommand(PB_CMD_TOGGLE_BOOKMARK, 0);
            }
        }
        else if( strcmp(pbQuickMenuIconNames[iconKey], "dictionary") == 0 ) {
            executeCommand(PB_QUICK_MENU_SELECT, 6);
        }
        else if( strcmp(pbQuickMenuIconNames[iconKey], "search") == 0 ) {
            executeCommand(PB_QUICK_MENU_SELECT, 2);
        }
        else if( strcmp(pbQuickMenuIconNames[iconKey], "rotate") == 0 ) {
            executeCommand(PB_QUICK_MENU_SELECT, 5);
        }
        else if( strcmp(pbQuickMenuIconNames[iconKey], "settings") == 0 ) {
            executeCommand(PB_QUICK_MENU_SELECT, 8);
        }
    }

    virtual void DrawTop(bool updateScreen) {
        const bool bookmarked = main_win->getDocView()->currentPageIsBookmarked();
        auto *wm = CRPocketBookWindowManager::instance;
#ifdef POCKETBOOK_FW6
        wm->quickMenuIcons().setAssignments(_assignments);
#endif
        wm->quickMenuIcons().drawTop(wm->getSkin(), iconLayout(), bookmarked);
        if( updateScreen ) {
            CRLog::trace("CRPocketBookQuickMenuWindow::DrawTop(): PartialUpdate(0, 0, %d, %d);", ScreenWidth(), icon_height+1);
            PartialUpdate(0, 0, ScreenWidth(), icon_height+1);
        }
    }

    virtual void DrawBottom(bool updateScreen, int page, int px) {
        CRLog::trace("CRPocketBookQuickMenuWindow::DrawBottom(%d, %d, %d)", updateScreen?1:0, page, px);

        int drawPosition;
        int pageCount;
        int curPage;
        bool dragging = false;

        pageCount = main_win->getDocView()->getPageCount();

        // Draw bottom background
        FillArea(0, bottomY-1, ScreenWidth(), bottomH+1, 0x00FFFFFF);
        FillArea(0, bottomY, ScreenWidth(), 1, 0x00000000);

        // Draw bar
        FillArea(barX1, barY, barW, 1, 0x00000000);

        // Draw by X axis
        if( px > -1 ) {
            drawPosition = min(max(px-barX1,0), barW);
            curPage = ScrubberPageAt(px);
            dragging = true;
        }

        // Draw by page
        else {
            curPage = page > -1 ? page : main_win->getDocView()->getCurPage()+1;
            drawPosition = pageCount == 0 ? 0 : (curPage * barW / pageCount);
        }

        // Draw current position bar
        FillArea(barX1, barY-1, drawPosition, 3, 0x00000000);
        int dotRadius = round(PanelHeight()*0.19);
        if( !dragging ) {
            #ifdef POCKETBOOK_PRO_FW5
            DrawCircle(barX1+drawPosition, barY, dotRadius, 0x00000000);
            #else
            FillArea(barX1+drawPosition-dotRadius, barY-dotRadius, dotRadius*2, dotRadius*2, 0x00000000);
            #endif

            // Negative thick bar until current position
            if( drawPosition < dotRadius ) {
                FillArea(barX1, barY-1, drawPosition, 3, 0x00FFFFFF);
            }
            else {
                FillArea(barX1+drawPosition-dotRadius, barY-1, dotRadius, 3, 0x00FFFFFF);
            }

            // Negative thin bar from current position
            if( barX1+drawPosition+dotRadius > barX2 ) {
                FillArea(barX1+drawPosition, barY, barX2-barX1-drawPosition, 1, 0x00FFFFFF);
            }
            else {
                FillArea(barX1+drawPosition, barY, dotRadius, 1, 0x00FFFFFF);
            }
        }

        // Draw chapter marks
        if( showChapterMarks() ) {
            LVArray<int> dummy;
            LVArray<int> & sbounds = dummy;
            sbounds = main_win->getDocView()->getSectionBounds();
            if( sbounds.length()<barW/5 ) {

                int sbound_index = 0;
                int markH = round(PanelHeight()*0.12);
                int markW = 1;

                if( markH % 2 == 0 ) {
                    markH--;
                }

                for ( int x = barX1; x<=barX2; x++ ) {
                    int currentMarkW = x <= barX1+drawPosition ? markW*2 : markW;
                    while ( sbound_index<sbounds.length() ) {
                        int sx = barX1 + sbounds[sbound_index] * barW / 10000;
                        if ( sx<x ) {
                            sbound_index++;
                            continue;
                        }
                        if ( sx==x ) {
                            if( x >= barX1+drawPosition-dotRadius && x <= barX1+drawPosition+dotRadius && !dragging ) {
                                FillArea(x, barY - (markH-1) / 2, currentMarkW, markH, 0x00FFFFFF);
                            }
                            else {
                                FillArea(x, barY - (markH-1) / 2, currentMarkW, markH, 0x00000000);
                            }
                        }
                        break;
                    }
                }
            }
        }

        // Draw current position text
        if( dragging || forcePartialBwUpdates || !fontAntiAliasingActivated() ) {
            SetFont(pbCrFont, 0x00000000);
        }
        else {
            SetFont(pbCrFontAA, 0x00000000);
        }

        lString32 progress = main_win->getDocView()->getPageHeaderPages(
            curPage-1,
            pageCount,
            showPagesTilChapterEnd()
            );
        textW = StringWidth( UnicodeToUtf8(progress).c_str() );
        if( textW < 1 )
            textW = (int)(ScreenWidth()*0.2);
        textX = (int)((ScreenWidth()-textW)/2);
        DrawString( textX, textY, UnicodeToUtf8(progress).c_str() );

        // Keep the progress label's hit area when drawing the chapter name.
        lString32 chapterName = main_win->getDocView()->getCurrentChapterName(curPage-1);
        int chapterWidth = StringWidth( UnicodeToUtf8(chapterName).c_str() );

        // Make sure the string isn't going over the screen width
        int initialLength = chapterName.length();
        while( chapterWidth > ScreenWidth()-30 ) {
            chapterName.limit(chapterName.length()-1);
            chapterWidth = StringWidth( UnicodeToUtf8(chapterName).c_str() );
        }
        if( initialLength != chapterName.length() ) {
            chapterName.limit(chapterName.length()-4);
            chapterName.append("...");
            chapterWidth = StringWidth( UnicodeToUtf8(chapterName).c_str() );
        }

        // Draw chapter name / authors - title
        int chapterH = 0;
        if (chapterWidth > 0 || hasPagePreview()) {
            int plusH = round(textH/2);
            chapterH = textH + plusH;
            const int chapterX = (int)((ScreenWidth()-chapterWidth)/2);
            if (dragging || hasPagePreview()) {
                FillArea(0, bottomY-chapterH, ScreenWidth(), chapterH, 0x00FFFFFF);
                FillArea(0, bottomY-chapterH+1, ScreenWidth(), 1, 0x00000000);
            }
            else {
                FillArea(chapterX-textH, bottomY-chapterH, chapterWidth+(2*textH), chapterH, 0x00FFFFFF);
                FillArea(chapterX-textH+1, bottomY-chapterH+1, chapterWidth+(2*textH)-2, 1, 0x00000000);
                FillArea(chapterX-textH+1, bottomY-chapterH+1, 1, chapterH-1, 0x00000000);
                FillArea(chapterX-textH+chapterWidth+(2*textH)-2, bottomY-chapterH+1, 1, chapterH-1, 0x00000000);
            }
            DrawString( chapterX, bottomY-textH-round(plusH/1.6), UnicodeToUtf8(chapterName).c_str() );
        }

        // Update screen
        if( updateScreen ) {
            if( dragging ) {
                int upY = bottomY;
                int upH = bottomH;
                if (chapterH > 0) {
                    upY -= chapterH;
                    upH += chapterH;
                }
                CRLog::trace("CRPocketBookQuickMenuWindow::DrawBottom(): PartialUpdateBW(0, %d, %d, %d);",
                    bottomY, ScreenWidth(), bottomH);
                PartialUpdateBW(0, upY, ScreenWidth(), upH);

            }
            else {
                const int upY = hasPagePreview() ? bottomY - chapterH : bottomY;
                CRLog::trace("CRPocketBookQuickMenuWindow::DrawBottom(): PartialUpdate(0, %d, %d, %d);",
                    upY, ScreenWidth(), ScreenHeight() - upY);
                PartialUpdate(0, upY, ScreenWidth(), ScreenHeight() - upY);
            }
        }

    }

    virtual void OpenTouchMenu() {
        LVPerfScope timing("quick-menu.open");
        CRLog::trace("CRPocketBookQuickMenuWindow::OpenTouchMenu()");

        isTouchMenuVisible = true;

        if( fontAntiAliasingActivated() ) {
            DimArea(0, 0, ScreenWidth(), ScreenHeight(), 0x00FFFFFF);
        }

        // Activate system panel
        CRLog::trace("CRPocketBookQuickMenuWindow::OpenTouchMenu(): Activate system panel");
        showSystemPanel(false);

        // Offset the background
        CRLog::trace("CRPocketBookQuickMenuWindow::OpenTouchMenu(): Offset the background");
        ibitmap * bkg = BitmapFromScreen(0, PanelHeight(), ScreenWidth(), ScreenHeight()-PanelHeight());
        DrawBitmap(0, 0, bkg);
        free(bkg);

        // Draw side lines
        CRLog::trace("CRPocketBookQuickMenuWindow::OpenTouchMenu(): Draw side lines");
        FillArea(0, 0, 1, ScreenHeight()-PanelHeight(), 0x00000000);
        FillArea(ScreenWidth()-1, 0, 1, ScreenHeight()-PanelHeight(), 0x00000000);

        // Set class vars
        CRLog::trace("CRPocketBookQuickMenuWindow::OpenTouchMenu(): Set class vars");
        icon_width = PanelHeight();
        icon_height = PanelHeight();
        icon_space = (ScreenWidth() - icon_width * pbQuickMenuIconCount) / (pbQuickMenuIconCount + 1);

        bottomH = icon_height*2+1;
        bottomY = ScreenHeight()-PanelHeight()-bottomH;

        barW = (int)(ScreenWidth()*0.9);
        barX1 = (int)(ScreenWidth()*0.05);
        barX2 = barX1 + barW;
        barY = bottomY + bottomH - (int)(bottomH/4);
        textH = pbCrFontSize;
        textY = bottomY+round((PanelHeight()-textH)/2);

        // Draw
        CRLog::trace("CRPocketBookQuickMenuWindow::OpenTouchMenu(): Draw");
        DrawTop(false);
        DrawBottom(false, -1, -1);

        // Update screen
        CRLog::trace("CRPocketBookQuickMenuWindow::OpenTouchMenu(): PartialUpdate(0, 0, %d);",
            ScreenWidth(), ScreenHeight());
        PartialUpdate(0, 0, ScreenWidth(), ScreenHeight());
    }

    virtual bool TouchMenuCanBeUsed() {
        CRLog::trace("CRPocketBookQuickMenuWindow::TouchMenuCanBeUsed()");
#ifdef POCKETBOOK_FW6
        return pbQuickMenuUsesIconStrip(_wm->getSkinFilePath(), _wm->getScreen());
#else
        return
            (
                pbSkinFileName == lString32("pb626fw5.cr3skin") ||
                pbSkinFileName == lString32("pb631fw5.cr3skin")
                ) &&
            CRPocketBookScreen::instance->isTouchSupported() && /*touch device*/
            max(ScreenWidth(), ScreenHeight()) > 800; /*resolution greater than 600x800*/
#endif
    }

    virtual void SelfCloseFullUpdate() {
        if( fontAntiAliasingActivated() ) {
            forceFullUpdates = true;
        }
        SelfClose();
        if( fontAntiAliasingActivated() ) {
            forceFullUpdates = false;
        }
    }

    virtual void SelfClose() {
        SelfCloseNoUpdate();
        CRPocketBookWindowManager::instance->update(true);
        // PartialUpdate(0,0,ScreenWidth(),ScreenHeight());
    }

    virtual void SelfCloseNoUpdate() {
        CRLog::trace("CRPocketBookQuickMenuWindow::SelfClose()");
        CloseTouchMenu();
        ClearScreen();
        CRPocketBookScreen::instance->draw(0, 0, ScreenWidth(), ScreenHeight());
    }

private:
    void CloseTouchMenu() {
        isTouchMenuVisible = false;
        _wm->closeWindow(this);
        hideSystemPanel(false);
    }

    #endif

};

CRPocketBookQuickMenuWindow * CRPocketBookQuickMenuWindow::instance = NULL;

class CRPocketBookPageSelectorWindow : public CRPocketBookInkViewWindow
{
public:
    CRPocketBookPageSelectorWindow( CRGUIWindowManager * wm )
        : CRPocketBookInkViewWindow( wm )   {}
    virtual void showWindow()
    {
        OpenPageSelector(pageSelector);
    }
};

class CRPocketBookRotateWindow : public CRPocketBookInkViewWindow
{
public:
    CRPocketBookRotateWindow( CRGUIWindowManager * wm)
        : CRPocketBookInkViewWindow( wm )	{}
    virtual void showWindow()
    {
        OpenRotateBox(rotateHandler);
    }
};

#ifndef POCKETBOOK_FW6
class CRPocketBookContentsWindow : public CRPocketBookInkViewWindow
{
private:
    int _curPage;
    tocentry *_toc;
    int _tocLength;
public:
    CRPocketBookContentsWindow( CRGUIWindowManager * wm, tocentry *toc, int toc_length, int cur_page)
        : CRPocketBookInkViewWindow( wm ), _curPage(cur_page), _toc(toc), _tocLength(toc_length) {}
    virtual void showWindow()
    {
        OpenContents(_toc, _tocLength, _curPage, tocHandler);
    }
};

#endif // !POCKETBOOK_FW6

#ifndef POCKETBOOK_FW6
#define pbEnumDictionaries EnumDictionaries
#define pbOpenDictionary OpenDictionary
#define pbCloseDictionary CloseDictionary
#define pbLookupWordExact LookupWordExact
#define pbLookupWord LookupWord
#define pbLookupNext LookupNext
#define pbLookupPrevious LookupPrevious
#endif

class CRPbDictionaryDialog;
class CRPbDictionaryMenu;

class CRPbDictionaryView : public CRViewDialog
{
private:
    CRPbDictionaryDialog *_parent;
    CRPbDictionaryMenu *_dictMenu;
    LVHashTable<lString32, int> _dictsTable;
    char ** _dictNames;
    int _dictIndex;
    int _dictCount;
    lString32 _word;
    lString32 _missedWord, _suggestedDictionary;
    lString8 _bookDictionaryKey;
    CRPropRef _dictionaryChoice;
    DictionarySources _sources;
    bool _sourcePreferencesSaved = false;
    bool _bookInitialized = false, _bookSuggestionShown = false;
#ifdef POCKETBOOK_FW6
    const cr3dict::Entry *_downloadSuggestion = nullptr;
#endif
    struct DictionaryMatch {
        lString32 name;
        PbDictionary::ArticleSnapshot article;
    };
#ifdef POCKETBOOK_FW6
    struct CombinedLookup {
        lString32 query;
        lString32 lowerQuery;
        lString8 original;
        lString8 lower;
        lString32 preferredName;
        std::vector<int> order;
        size_t next = 0;
        std::string html = "<html><body>";
        std::vector<DictionaryMatch> matches;
        bool preferredMatched = false;
        bool previewShown = false;
    };
    std::unique_ptr<CombinedLookup> _lookup;
    CRGUIWindow *_lookupWindow = nullptr;
    static CRPbDictionaryView *_lookupOwner;
    static void lookupTimer();
    void scheduleLookup();
    bool startCombinedLookup(const lString32 &query);
    void lookupNextSource();
    void showCombinedArticle(const CombinedLookup &lookup);
    void finishCombinedLookup();
#endif
    void translatePrimary(const lString32 &word);
    std::vector<DictionaryMatch> _dictionaryMatches;
    lString32 _dictionaryBeforeEntries;
    bool _active;
    int _selectedIndex;
    int _itemsCount;
    int _translateResult;
    PbDictionary::ArticleSnapshot _pendingArticle;
    dictview::TouchGesture _touch;
    int _scrollbarGrabOffset = -1;
    int _scrollbarDragY = 0;
private:
    void togglePanelSize();
    void scrollArticle(bool forward);
    void scrollDictionary(bool forward);
    bool canBrowseEntries();
    dictview::Scrollbar articleScrollbar();
    bool onScrollbarTouch(const lvPoint &point, CRGUITouchEventType event);
    void resetTouch() { _touch.reset(); _scrollbarGrabOffset = -1; }
    void searchDictionary();
    void showMiss(const lString32 &word);
    void showWordSuggestions();
    void updateMissSuggestions();
    bool hasMissSuggestion() const;
    void drawMiss();
    void trySuggestedDictionary();
    void loadDictionaries();
    lString32 sourceId(int index) const;
    void openLookupDictionary();
    bool changeSources(int index, int other);
    bool openDictionaryIndex(int index, bool cache = false);
    bool openAvailableDictionary(const lString32 &preferred, const lString32 &fallback = lString32());
    bool openEntriesDictionary(const lString32 &name);
    bool showMatchedEntries();
    void restoreDictionaryAfterEntries();
    lString32 savedBookDictionary();
    lString32 defaultDictionary();
    int recommendedBookDictionary();
    void rememberDictionary();
protected:
    virtual void selectDictionary();
    virtual void launchDictBrowser(const char *urlBase);
    virtual void onDictionarySelect();
    virtual bool onItemSelect();
public:
    CRPbDictionaryView(CRGUIWindowManager * wm, CRPbDictionaryDialog *parent);
    virtual ~CRPbDictionaryView();
    virtual void draw();
    virtual void translate(const lString32 &w);
    virtual lString8 createArticle(const char *word, const char *translation);
    void showArticle(const char *word, const char *translation, int selected, const lString32 &source);
    virtual bool onCommand( int command, int params );

    virtual bool onTouchEvent( int x, int y, CRGUITouchEventType evType );
    bool hasCapturedTouch() const { return _touch.captured() || _scrollbarGrabOffset >= 0; }
    void prepareBookDictionary();
    void offerBookDictionary();

    lString32 detectDictionaryRedirectFor(const char* translation);

    void doActivate();
    void doDeactivate();
    int getCurItem() { return _selectedIndex; }
    void setTranslation(lString8 translation, bool html = false);
    void setCurItem(int index);
    virtual void drawTitleBar();
    virtual bool getTitleRect(lvRect &rc);
    virtual bool getStatusRect(lvRect &rc) { rc = _rect; rc.top = rc.bottom; return false; }
    bool showToolbar();
    bool isExpanded() const;
    virtual void Update();
    bool isArticleListActive();
    void closeDictionary();
    virtual void setRect( const lvRect & rc );
    void scheduleDictListUpdate(const char *word, const char *translation)
    {
        if (!_pendingArticle.present()) _pendingArticle.set(word, translation);
    }
    virtual void reconfigure( int flags );
    int getDesiredHeight();
    virtual bool isDirty();
    virtual void clearSelection()
    {
#ifdef POCKETBOOK_FW6
        cancelCombinedLookup();
#endif
        _word.clear();
    }
#ifdef POCKETBOOK_FW6
    void setLookupWindow(CRGUIWindow *window) { _lookupWindow = window; }
    void cancelCombinedLookup();
#endif
    void noTranslation();
};

class CRPbDictionaryMenuItem : public CRMenuItem
{
private:
    lString8 _word;
    lString8 _translation;
    lString32 _word16;
    lString32 _translation16;
    lString32 _source;
protected:
    lString32 createItemValue(const char *_translation);
public:
    CRPbDictionaryMenuItem(CRMenu * menu, int id, const char *word, const char *translation,
                           const char *match = nullptr, const lString32 &source = lString32());
    const lString32 &source() const { return _source; }
    virtual void Draw( LVDrawBuf & buf, lvRect & rc, CRRectSkinRef skin, CRRectSkinRef valueSkin, bool selected );
    const char * getWord() { return _word.c_str(); }
    const char * getTranslation() { return _translation.c_str(); }
};

class CRPbDictionaryMenu : public CRMenu
{
private:
    CRPbDictionaryView *_parent;
    PbDictionary::EntryPages _entryPages;
    bool _pagedFromCursor = true;
    bool hasPreviousPage() const;
    bool hasNextPage() const;
    void showPage(bool selectLast);
protected:
    virtual void drawTitleBar() { _parent->drawTitleBar(); }
    virtual bool getTitleRect(lvRect &rc) { return _parent->getTitleRect(rc); }
    virtual bool getStatusRect(lvRect &rc) { return _parent->getStatusRect(rc); }
public:
    CRPbDictionaryMenu(CRGUIWindowManager * wm, CRPbDictionaryView *parent);
    virtual const lvRect & getRect() { return _rect; }
    bool getEntriesRect(lvRect &rc) { return getClientRect(rc); }
    virtual bool onCommand( int command, int params = 0 );
    virtual void setCurItem(int nItem);
    bool newPage(const char *word, const char *translation);
    void clearRows() { _items.clear(); }
    void addEntryGroup(const lString32 &name, const PbDictionary::ArticleSnapshot &match);
    bool showStaticRows();
    bool showSuggestions(const lString32 &query, const char *word, const char *translation);
#ifdef POCKETBOOK_FW6
    bool showSuggestions(const std::vector<stardict::Suggestion> &suggestions);
#endif
    void scrollEntries(bool forward);
    dictview::Scrollbar scrollbar();
    void seekRows(int top, bool selectLast = false);
    void openEntryAt(const lvPoint &point);
    int getTopItem() { return _topItem; }
    int getSelectedItem() { return _selectedItem; }
    virtual void draw();
    void invalidateMenu()
    {
        _pageUpdate = true;
        setDirty();
    }
    virtual void reconfigure( int flags );

};

static void translate_timer()
{
    CRLog::trace("translate_timer()");
    pbGlobals->translateTimerExpired();
    CRPocketBookWindowManager::instance->onCommand(PB_CMD_TRANSLATE, 0);
}

class CRPbDictionaryProxyWindow;

class CRPbDictionaryDialog : public CRGUIWindowBase
{
    friend class CRPbDictionaryProxyWindow;
protected:
    CRViewDialog * _docwin;
    LVDocView * _docview;
    LVPageWordSelector * _wordSelector;
    CRPbDictionaryView * _dictView;
    bool _dictViewActive;
    bool _autoTranslate;
    bool _wordTranslated;
    lString32 _selText;
    lString8 _prompt;
protected:
    virtual void draw();
    void endWordSelection();
    bool isWordSelection() { return _wordSelector!=NULL; }
    void onWordSelection(bool translate=true);
    bool _docDirty;
    bool _layoutAfterRotation = false;
    int _curPage;
    int _lastWordX;
    int _lastWordY;
public:
    CRPbDictionaryDialog(CRGUIWindowManager * wm) : CRGUIWindowBase(wm), _dictView(NULL)
    {
        _wordSelector = NULL;
        _fullscreen = true;
        CRGUIAcceleratorTableRef acc = _wm->getAccTables().get("dict");
        if ( acc.isNull() )
            acc = _wm->getAccTables().get("dialog");
        setAccelerators( acc );
    }
    CRPbDictionaryDialog( CRGUIWindowManager * wm, CRViewDialog * docwin,  lString8 css);
    virtual ~CRPbDictionaryDialog() {
        if (_wordSelector) {
            delete _wordSelector;
            _wordSelector = NULL;
        }
        if (_dictView) {
            delete _dictView;
            _dictView = NULL;
        }
    }
    /// returns true if command is processed
    virtual bool onCommand( int command, int params );
    virtual void activateDictView(bool active)
    {
        if (_dictViewActive != active) {
            _dictViewActive = active;
            if (!active && isWordSelection())
                _wordSelector->moveBy(DIR_ANY, 0);
            setDocDirty();
            Update();
        }
    }
    virtual void startWordSelection();
    virtual void startWordSelection(lvPoint &pt);
    void offerBookDictionary() { _dictView->offerBookDictionary(); }
    virtual void Update();
    void layoutPanel(bool restoreWord = false);
    virtual bool isDocDirty() { return _docDirty; }
    virtual void setDocDirty() { _docDirty = true; }
    virtual void reconfigure( int flags )
    {
        CRGUIWindowBase::reconfigure(flags);
        // The reader is reconfigured after this overlay. Use its new layout at draw time.
        _layoutAfterRotation = true;
        setDocDirty();
    }
    virtual bool isSelectingWord()
    {
        return (!_autoTranslate && !_wordTranslated);
    }
    virtual bool onTouchEvent( int x, int y, CRGUITouchEventType evType )
    {
      CRLog::trace("CRPbDictionaryDialog::onTouchEvent( %d, %d, %d )", x, y, int( evType ) );

        if (evType == CRTOUCH_MULTI_TOUCH)
            return _dictView->hasCapturedTouch() && _dictView->onTouchEvent(x, y, evType);

        lvPoint pt(x, y);
        const bool inside = _dictView->getRect().isPointInside(pt);
        if ((evType == CRTOUCH_DOWN && inside) ||
            (evType != CRTOUCH_DOWN && _dictView->hasCapturedTouch())) {
            if (!_dictViewActive) {
                activateDictView(true);
                _dictView->doActivate();
            }
            return _dictView->onTouchEvent(x, y, evType);
        }
        if (inside)
            return true;
        if (evType == CRTOUCH_DOWN && _dictViewActive)
            _dictView->doDeactivate();

        ldomXPointer p = _docview->getNodeByPoint( pt );
        if ( !p.isNull() )
        {
            pt = p.toPoint();
            _wordSelector->selectWord(pt.x, pt.y);
            onWordSelection( false );
            if ( CRTOUCH_UP == evType )
                _wm->onCommand(PB_CMD_TRANSLATE, 0);
            return true;
        }
        return false;
    }
};

class CRPbDictionaryProxyWindow : public CRPbDictionaryDialog
{
private:
    CRPbDictionaryDialog *_dictDlg;
protected:
    virtual void draw() { _dictDlg->draw(); }
public:
    CRPbDictionaryProxyWindow(CRPbDictionaryDialog * dictDialog)
        : CRPbDictionaryDialog(dictDialog->getWindowManager() /*, dictDialog->_docwin, lString8()*/), _dictDlg(dictDialog)
/*        : CRPbDictionaryDialog(dictDialog->getWindowManager(), dictDialog->_docwin, lString8::empty_str), _dictDlg(dictDialog) */
    {
        _dictDlg->_wordTranslated = _dictDlg->_dictViewActive = false;
        _dictDlg->_selText.clear();
        _dictDlg->_dictView->prepareBookDictionary();
#ifdef POCKETBOOK_FW6
        _dictDlg->_dictView->setLookupWindow(this);
#endif
        CRPocketBookScreen::instance->setForceSoftUpdate(true);
        lvRect rect = _wm->getScreen()->getRect();
        _dictDlg->setRect(rect);
        rect.top = rect.bottom - _dictDlg->_dictView->getDesiredHeight();
        _dictDlg->_dictView->setRect(rect);
        _dictDlg->_dictView->reconfigure(0);
    }
    virtual ~CRPbDictionaryProxyWindow()
    {
#ifdef POCKETBOOK_FW6
        _dictDlg->_dictView->clearSelection();
        _dictDlg->_dictView->setLookupWindow(nullptr);
#endif
        pbGlobals->killTranslateTimer();
        CRPocketBookScreen::instance->setForceSoftUpdate(false);
    }
    virtual void activateDictView(bool active)
    {
        _dictDlg->activateDictView(active);
    }
    virtual bool onCommand( int command, int params )
    {
        if (command == MCMD_CANCEL) {
            _dictDlg->_docview->clearSelection();
            _wm->closeWindow( this );
            return true;
        }
        return _dictDlg->onCommand(command, params);
    }
    virtual void startWordSelection()
    {
        _dictDlg->setDocDirty();
        _dictDlg->startWordSelection();
    }
    virtual void startWordSelection(lvPoint &pt)
    {
        _dictDlg->setDocDirty();
        _dictDlg->startWordSelection(pt);
    }
    virtual void Update()
    {
        _dictDlg->Update();
    }
    virtual bool isDocDirty()
    {
        return _dictDlg->isDocDirty();
    }
    virtual void setDocDirty()
    {
        _dictDlg->setDocDirty();
    }
    virtual void reconfigure( int flags )
    {
        _dictDlg->reconfigure(flags);
    }
    virtual bool isSelectingWord()
    {
        return _dictDlg->isSelectingWord();
    }
    virtual void setDirty()
    {
        _dictDlg->setDirty();
    }
    virtual bool isDirty()
    {
        return _dictDlg->isDirty();
    }
    virtual void setVisible( bool visible )
    {
        _dictDlg->setVisible(visible);
    }
    virtual bool isVisible() const
    {
        return _dictDlg->isVisible();
    }
    virtual const lvRect & getRect()
    {
        return _dictDlg->getRect();
    }
    virtual void activated()
    {
        _dictDlg->activated();
    }
    virtual bool onTouchEvent(int x, int y, CRGUITouchEventType type)
    {
        return _dictDlg->onTouchEvent(x, y, type);
    }
};

#ifdef POCKETBOOK_FW6
class CRPocketBookIllustrationWindow : public CRGUIWindowBase
{
    enum class Action { None, Back, Smaller, Fit, Larger, Pan };
    V3DocViewWin &_reader;
    ldomDocument *_document;
    LVImageSourceRef _image;
    lvRect _viewport;
    lvRect _imageRect;
    lvRect _buttons[4];
    lvPoint _press;
    Action _pressed = Action::None;
    double _zoom = 1.0;
    double _centerX = 0.5;
    double _centerY = 0.5;

    double fitScale() const
    {
        return std::min({1.0, double(_viewport.width()) / _image->GetWidth(),
                        double(_viewport.height()) / _image->GetHeight()});
    }

    double maximumZoom() const
    {
        // Bound the draw buffer's scale map even for unusually large scans.
        constexpr int maxScaledSide = 32768;
        const double maxScale = std::min(2.0, double(maxScaledSide) /
                                              std::max(_image->GetWidth(), _image->GetHeight()));
        return std::max(1.0, maxScale / fitScale());
    }

    static int imageOffset(int image, int viewport, double &center)
    {
        if (image <= viewport) {
            center = 0.5;
            return (viewport - image) / 2;
        }
        const int centered = int(std::lround(image * center - viewport / 2.0));
        const int offset = std::max(0, std::min(centered, image - viewport));
        center = (offset + viewport / 2.0) / image;
        return -offset;
    }

    void positionImage()
    {
        if (_viewport.isEmpty())
            return;
        _zoom = std::min(_zoom, maximumZoom());
        const double scale = _zoom * fitScale();
        const int width = std::max(1, int(std::lround(_image->GetWidth() * scale)));
        const int height = std::max(1, int(std::lround(_image->GetHeight() * scale)));
        const int left = _viewport.left + imageOffset(width, _viewport.width(), _centerX);
        const int top = _viewport.top + imageOffset(height, _viewport.height(), _centerY);
        _imageRect = lvRect(left, top, left + width, top + height);
    }

    void refresh()
    {
        const lvRect previous = _imageRect;
        positionImage();
        if (previous == _imageRect)
            return;
        setDirty();
        _wm->postEvent(new CRGUIUpdateEvent(false));
    }

    void pan(int dx, int dy)
    {
        _centerX -= double(dx) / _imageRect.width();
        _centerY -= double(dy) / _imageRect.height();
        refresh();
    }

    Action actionAt(const lvPoint &point) const
    {
        for (int i = 0; i < 4; ++i)
            if (_buttons[i].isPointInside(point))
                return static_cast<Action>(i + 1);
        return _viewport.isPointInside(point) ? Action::Pan : Action::None;
    }

    void apply(Action action)
    {
        if (action == Action::Back) {
            auto *wm = _wm;
            _reader.requestFullRedraw();
            wm->closeWindow(this);
            wm->update(true);
            return;
        }
        if (action == Action::Fit) {
            _zoom = 1.0;
            _centerX = _centerY = 0.5;
        } else if (action == Action::Larger) {
            _zoom = std::min(maximumZoom(), _zoom * 1.5);
        } else if (action == Action::Smaller) {
            _zoom = std::max(1.0, _zoom / 1.5);
        }
        refresh();
    }

    void draw() override
    {
        LVDrawBuf &canvas = *_wm->getScreen()->getCanvas();
        const lUInt32 paper = canvas.GetWhiteColor(), ink = canvas.GetBlackColor();
        canvas.FillRect(_rect, paper);
        if (_reader.getDocView()->getDocument() == _document && !_imageRect.isEmpty()) {
            LVDrawStateSaver state(canvas);
            canvas.SetClipRect(&_viewport);
            canvas.Draw(_image, _imageRect.left, _imageRect.top, _imageRect.width(), _imageRect.height());
        }

        auto skin = _wm->getSkin()->getWindowSkin(U"#dialog")->getClientSkin();
        LVFontRef font = fontMan->GetFont((32 * readerUiDpi() + 150) / 300, 500, false,
                                        css_ff_sans_serif, UnicodeToUtf8(skin->getFontFace()));
        if (font.isNull())
            return;
        const lString32 labels[] = {lString32(_("Back")), lString32(U"−"), lString32(_("Fit")), lString32(U"+")};
        for (int i = 0; i < 4; ++i) {
            canvas.Rect(_buttons[i], ink);
            skin->drawText(canvas, _buttons[i], labels[i], font, ink, paper,
                           SKIN_HALIGN_CENTER | SKIN_VALIGN_CENTER);
        }
    }

public:
    CRPocketBookIllustrationWindow(CRGUIWindowManager *wm, V3DocViewWin &reader, LVImageSourceRef image)
        : CRGUIWindowBase(wm), _reader(reader), _document(reader.getDocView()->getDocument()), _image(image)
    {
        _fullscreen = true;
        reconfigure(0);
    }

    void reconfigure(int flags) override
    {
        CRGUIWindowBase::reconfigure(flags);
        const int padding = std::max(6, readerUiDpi() / 30);
        const int toolbarHeight = (72 * readerUiDpi() + 150) / 300;
        _viewport = _rect;
        _viewport.top += toolbarHeight;
        for (int i = 0; i < 4; ++i) {
            _buttons[i] = lvRect(_rect.left + i * _rect.width() / 4 + padding,
                                 _rect.top + padding,
                                 _rect.left + (i + 1) * _rect.width() / 4 - padding,
                                 _viewport.top - padding);
        }
        _pressed = Action::None;
        positionImage();
    }

    bool getClientRect(lvRect &rect) override
    {
        rect = _viewport;
        return !rect.isEmpty();
    }

    bool onTouchEvent(int x, int y, CRGUITouchEventType event) override
    {
        const lvPoint point(x, y);
        if (event == CRTOUCH_DOWN) {
            _press = point;
            _pressed = actionAt(point);
        } else if (event == CRTOUCH_MULTI_TOUCH) {
            _pressed = Action::None;
        } else if (event == CRTOUCH_UP) {
            const Action pressed = _pressed;
            _pressed = Action::None;
            if (pressed == Action::Pan)
                pan(point.x - _press.x, point.y - _press.y);
            else if (pressed != Action::None && pressed == actionAt(point))
                apply(pressed);
        }
        return true;
    }

    bool onKeyPressed(int key, int) override
    {
        switch (key) {
        case IV_KEY_BACK:  apply(Action::Back); break;
        case IV_KEY_PLUS:  apply(Action::Larger); break;
        case IV_KEY_MINUS: apply(Action::Smaller); break;
        case IV_KEY_LEFT:  pan(_viewport.width() / 2, 0); break;
        case IV_KEY_RIGHT: pan(-_viewport.width() / 2, 0); break;
        case IV_KEY_UP:    pan(0, _viewport.height() / 2); break;
        case IV_KEY_DOWN:  pan(0, -_viewport.height() / 2); break;
        }
        return true;
    }
};
#endif

static imenu link_contextMenu[] = {
    {ITEM_ACTIVE, MCMD_GO_LINK, NULL, NULL},
    {ITEM_ACTIVE, PB_CMD_NONE, NULL, NULL},
    { 0, 0, NULL, NULL }
};

class CRPocketBookDocView : public V3DocViewWin {
#ifdef POCKETBOOK_FW6
    std::unique_ptr<readerbackup::Bundle> _backupPreview;
    std::unique_ptr<progressimport::Plan> _progressImport;
    size_t _progressConflict = 0;

    static lString32 importPositionLabel(CRBookmark position)
    {
        const int percent = position.getPercent();
        lString32 label = lString32::itoa(percent / 100);
        const int fraction = percent % 100;
        if (fraction) {
            label << U".";
            if (fraction < 10) label << U"0";
            label << lString32::itoa(fraction);
        }
        label << U"%";
        auto chapter = position.getTitleText();
        chapter.limit(90);
        if (!chapter.empty())
            label << U" · " << chapter;
        return label;
    }

    static void confirmProgressImport(int button)
    {
        auto *reader = instance;
        if (!reader)
            return;
        auto plan = std::move(reader->_progressImport);
        if (button != 1 || !plan)
            return;
        using progressimport::Result;
        const auto result = reader->_stateWriter.saveHistory(*reader->_docview, reader->_historyFileName)
            ? reader->_stateWriter.importProgress(*reader->_docview, reader->_historyFileName, *plan)
            : Result::Failed;
        if (result == Result::ReviewAgain &&
                reader->_stateWriter.reviewProgressImport(reader->_historyFileName, *plan)) {
            reader->_progressImport = std::move(plan);
            reader->_progressConflict = 0;
            reader->showProgressImportStep(true);
            return;
        }
        if (result == Result::Applied) {
            reader->requestFullRedraw();
            reader->_wm->update(true);
            Message(ICON_INFORMATION, _("Import progress"), _("Progress imported."), 4500);
        } else if (result == Result::NoChanges) {
            Message(ICON_INFORMATION, _("Import progress"), _("No new reading progress or bookmarks."), 4500);
        } else {
            Message(ICON_ERROR, _("Import progress"), _("Could not import progress."), 4500);
        }
    }

    static void chooseProgressPosition(int button)
    {
        auto *reader = instance;
        if (!reader || !reader->_progressImport)
            return;
        if (button != 1 && button != 2) {
            reader->_progressImport.reset();
            return;
        }
        reader->_progressImport->choose(reader->_progressConflict++, button == 1);
        reader->showProgressImportStep();
    }

    void showProgressImportStep(bool reviewAgain = false)
    {
        const auto &preview = _progressImport->preview();
        lString32 message;
        if (reviewAgain)
            message << lString32(_("Reading history changed. Review the import again.")) << U"\n\n";
        if (_progressConflict < preview.conflicts.size()) {
            const auto &conflict = preview.conflicts[_progressConflict];
            auto title = conflict.title;
            title.limit(90);
            message << lString32::itoa(static_cast<unsigned>(_progressConflict + 1)) << U" / "
                    << lString32::itoa(static_cast<unsigned>(preview.conflicts.size())) << U"\n"
                    << title << U"\n\n"
                    << lString32(_("On this device")) << U": " << importPositionLabel(conflict.local) << U"\n"
                    << lString32(_("In backup")) << U": " << importPositionLabel(conflict.backup);
            Dialog(ICON_QUESTION, _("Import progress"), UnicodeToUtf8(message).c_str(),
                   _("Use backup"), _("Keep local"), chooseProgressPosition);
            return;
        }
        const auto appendCount = [&](const char *label, int count) {
            message << lString32(label) << U": " << lString32::itoa(count) << U"\n";
        };
        if (!preview.books) {
            message << lString32(_("No new reading progress or bookmarks.")) << U"\n";
            if (preview.skipped) appendCount(_("Skipped books"), preview.skipped);
            _progressImport.reset();
            Message(ICON_INFORMATION, _("Import progress"), UnicodeToUtf8(message).c_str(), 5000);
            return;
        }
        appendCount(_("Books in import"), preview.books);
        appendCount(_("New bookmarks"), preview.bookmarks);
        if (preview.unlinked) appendCount(_("Books to match when opened"), preview.unlinked);
        if (preview.skipped) appendCount(_("Skipped books"), preview.skipped);
        Dialog(ICON_QUESTION, _("Import progress"), UnicodeToUtf8(message).c_str(),
               _("Import progress"), _("Cancel"), confirmProgressImport);
    }

    void previewReaderProgressImport()
    {
        _progressImport.reset();
        const auto file = readerBackupFile();
        if (!LVFileExists(file)) {
            lString32 message(_("Copy a backup to $1 to import progress."));
            message.replaceParam(1, file);
            Message(ICON_INFORMATION, _("Import progress"), UnicodeToUtf8(message).c_str(), 5000);
            return;
        }
        readerbackup::Bundle backup;
        auto plan = std::make_unique<progressimport::Plan>();
        if (!backup.load(file) || !plan->load(backup)) {
            Message(ICON_ERROR, _("Import progress"), _("The backup is invalid."), 4500);
            return;
        }
        if (!_stateWriter.saveHistory(*_docview, _historyFileName) ||
                !_stateWriter.reviewProgressImport(_historyFileName, *plan)) {
            Message(ICON_ERROR, _("Import progress"), _("Could not import progress."), 4500);
            return;
        }
        _progressConflict = 0;
        _progressImport = std::move(plan);
        showProgressImportStep();
    }

    static void exportReaderBackup(int button)
    {
        auto *reader = instance;
        if (button != 1 || !reader)
            return;
        auto paths = readerBackupPaths(reader->_settingsFileName);
        paths[readerbackup::History] = reader->_historyFileName;
        paths[readerbackup::Presets] = reader->_readingPresetFile;
        readerbackup::Bundle backup;
        const auto file = readerBackupFile();
        if (!reader->checkpointState() || !backup.capture(paths) || !backup.save(file)) {
            Message(ICON_ERROR, _("Export backup"), _("Could not save the backup."), 4500);
            return;
        }
        lString32 message(_("Backup saved to $1"));
        message.replaceParam(1, file);
        Message(ICON_INFORMATION, _("Export backup"), UnicodeToUtf8(message).c_str(), 5000);
    }

    static void confirmReaderRestore(int button)
    {
        auto *reader = instance;
        if (!reader)
            return;
        auto backup = std::move(reader->_backupPreview);
        if (button != 1 || !backup)
            return;
        if (!backup->save(readerRestoreJournal())) {
            Message(ICON_ERROR, _("Restore backup"), _("Could not prepare the restore."), 4500);
            return;
        }
        exitApp();
    }

    void previewReaderRestore()
    {
        _backupPreview.reset();
        const auto file = readerBackupFile();
        if (!LVFileExists(file)) {
            lString32 message(_("Copy a backup to $1 to restore it."));
            message.replaceParam(1, file);
            Message(ICON_INFORMATION, _("Restore backup"), UnicodeToUtf8(message).c_str(), 5000);
            return;
        }
        std::unique_ptr<readerbackup::Bundle> backup(new readerbackup::Bundle());
        if (!backup->load(file)) {
            Message(ICON_ERROR, _("Restore backup"), _("The backup is invalid."), 4500);
            return;
        }
        const auto &summary = backup->summary();
        lString32 message;
        const auto appendCount = [&](const char *label, int count) {
            message << lString32(label) << U": " << lString32::itoa(count) << U"\n";
        };
        appendCount(_("Books in backup"), summary.books);
        appendCount(_("Bookmarks"), summary.bookmarks);
        appendCount(_("Settings"), summary.settings);
        appendCount(_("Reading presets"), summary.presets);
        appendCount(_("Dictionary sources"), summary.dictionaries);
        message << U"\n" << lString32(_("This replaces the current data. Reopen CoolReader to finish restoring."));
        _backupPreview = std::move(backup);
        Dialog(ICON_QUESTION, _("Restore backup"), UnicodeToUtf8(message).c_str(),
               _("Restore backup"), _("Cancel"), confirmReaderRestore);
    }
#endif
private:
    ibitmap *_bm3x3;
    const char *_strings3x3[9];
    int _quick_menuactions[9];
    tocentry *_toc;
    int _tocLength;
    CRPbDictionaryDialog * _dictDlg;
    bool _rotatetimerset;
    bool _lastturn;
    bool _readingTouchEnabled = true;
    bool _touchFeedbackVisible = false;
#ifdef POCKETBOOK_FW6
    bool _showSaveConfirmation = false;
    bool _retrySavePressed = false;
    lvRect _retrySaveButton;
#endif
    int _pausedRotation = -1;
    int  m_goToPage;
    bool _restore_globOrientation;
    bool m_skipEvent;
    bool m_saveForceSoft;
    bool m_bmFromSkin;
    lString32 m_link;
#ifdef POCKETBOOK_FW6
    LVImageSourceRef _linkedIllustration;
    ldomDocument *_illustrationDocument = nullptr;

    void openIllustration(LVImageSourceRef image)
    {
        _wm->activateWindow(new CRPocketBookIllustrationWindow(_wm, *this, image));
    }

    bool viewIllustration(lvPoint point, int command, int param)
    {
        auto hit = _docview->getNodeByPoint(point, true);
        if (hit.isNull())
            return false;
        auto image = hit.getNode()->getObjectImageSource();
        if (image.isNull() || image->GetWidth() <= 0 || image->GetHeight() <= 0)
            return false;
        m_link = hit.getHRef();
        if (m_link.empty()) {
            openIllustration(image);
            return true;
        }
        _linkedIllustration = image;
        _illustrationDocument = _docview->getDocument();
        static imenu actions[] = {
            {ITEM_ACTIVE, PB_CMD_VIEW_ILLUSTRATION, nullptr, nullptr},
            {ITEM_ACTIVE, MCMD_GO_LINK, nullptr, nullptr},
            {0, 0, nullptr, nullptr},
            {0, 0, nullptr, nullptr}
        };
        actions[0].text = const_cast<char *>(_("View illustration"));
        actions[1].text = const_cast<char *>(getCommandName(MCMD_GO_LINK, 0));
        actions[2] = {};
        if (command && command != MCMD_GO_LINK) {
            actions[2].type = ITEM_ACTIVE;
            actions[2].index = command;
            actions[2].text = const_cast<char *>(getCommandName(command, param));
        }
        link_altParm = param;
        OpenMenu(actions, PB_CMD_VIEW_ILLUSTRATION, point.x, point.y, handle_LinksContextMenu);
        return true;
    }

    void applyInterfaceLanguage()
    {
        lString32 choice;
        if (_newProps.isNull() || !_newProps->getString(pbuilanguage::property, choice))
            return;

        // The settings editor stages this choice with the other settings, but
        // the preference is shared by all books and saved separately.
        CRPropRef interfaceProps = LVCreatePropsContainer();
        interfaceProps->setString(pbuilanguage::property, choice);
        _newProps = _newProps - interfaceProps;
        if (!pbGlobals)
            return;

        const lString8 previous(pbGlobals->getLang());
        if (!pbGlobals->setInterfaceLanguage(UnicodeToUtf8(choice), true)) {
            Message(ICON_WARNING, "CoolReader", _("Could not change the interface language."), 3000);
            return;
        }
        const lString8 current(pbGlobals->getLang());
        if (previous == current)
            return;

        delete _dictDlg;
        _dictDlg = nullptr;
        if (m_bmFromSkin)
            free(_bm3x3);
        _bm3x3 = nullptr;
        m_bmFromSkin = false;
        _helpFile = pocketBookManual(current);
        // Skin fonts are selected using the current language, including the
        // Chinese fallback. Rebuild the skin before opening another menu.
        const lString32 skin = _wm->getSkinFilePath();
        if (!skin.empty())
            _wm->loadSkin(skin);
    }
#endif
    void freeContents()
    {
        for (int i = 0; i < _tocLength; i++) {
            if (_toc[i].text)
                free(_toc[i].text);
        }
        free(_toc);
        _toc = NULL;
    }
#ifdef POCKETBOOK_FW6
    std::vector<frontlightpresets::Preset> _frontlightPresets;
    lvRect _cancelBookLoadButton;
    CRTimerUtil _bookLoadInputPoll;
    CRTimerUtil _bookLoadPaint;
    bool _cancelBookLoadPressed = false;
    bool _bookLoadCanCancel = false;
    bool _bookLoadStarted = false;
    int _bookLoadPercent = -1;

    lString32 frontlightPresetsFile() const
    {
        return _historyFileName.empty() ? lString32(STATEPATH "/cr3/frontlight-presets.ini")
                                        : LVExtractPath(_historyFileName) + U"frontlight-presets.ini";
    }

    void showFrontlightPresets()
    {
        if (!pbFrontlightPresetsAvailable())
            return;
        if (!frontlightpresets::load(frontlightPresetsFile(), _frontlightPresets)) {
            Message(ICON_WARNING, _("Frontlight presets"), _("Could not load frontlight presets."), 4000);
            return;
        }
        auto *menu = new CRReaderMenu(_wm, nullptr, _("Frontlight presets"), "", getMenuAccelerators());
        if (isFrontLightSupported())
            menu->addItem(new CRReaderCommandItem(menu, PB_CMD_FRONT_LIGHT, 0, _("Adjust frontlight"), ""));
        menu->addItem(new CRReaderCommandItem(menu, PB_CMD_FRONTLIGHT_PRESET_SAVE, 0,
                                               _("Save current light as preset"), ""));
        const bool hasWarmth = frontlightWarmth() >= 0;
        for (size_t i = 0; i < _frontlightPresets.size(); ++i) {
            const auto &preset = _frontlightPresets[i];
            lString32 detail(_("$1% brightness"));
            detail.replaceParam(1, lString32::itoa(preset.levels.brightness));
            if (hasWarmth && preset.levels.warmth >= 0) {
                lString32 warmth(_("$1% warmth"));
                warmth.replaceParam(1, lString32::itoa(preset.levels.warmth));
                detail << U" · " << warmth;
            }
            menu->addItem(new CRReaderCommandItem(menu, PB_CMD_FRONTLIGHT_PRESET_APPLY, static_cast<int>(i),
                                                   UnicodeToUtf8(preset.name).c_str(), UnicodeToUtf8(detail).c_str()));
        }
        menu->reconfigure(0);
        _wm->activateWindow(menu);
    }

    void saveFrontlightPreset()
    {
        const int brightness = GetFrontlightState();
        if (!frontlightpresets::validLevel(brightness))
            return;
        const frontlightpresets::Levels levels{GetFrontlightEnabled() > 0 ? brightness : 0, frontlightWarmth()};
        pbOpenPresetKeyboard(_wm, [this, levels](const lString32 &name) {
            if (!frontlightpresets::save(frontlightPresetsFile(), name, levels)) {
                Message(ICON_WARNING, _("Frontlight presets"), _("Could not save frontlight preset."), 4000);
                return;
            }
            showFrontlightPresets();
            _wm->update(true);
        });
    }

    void applyFrontlightPreset(int index)
    {
        if (index < 0 || static_cast<size_t>(index) >= _frontlightPresets.size() || !pbFrontlightPresetsAvailable())
            return;
        const auto levels = _frontlightPresets[index].levels;
        int warmth = -1;
#ifdef POCKETBOOK_PRO_FW5
        const int previousWarmth = frontlightWarmth();
        if (previousWarmth >= 0 && levels.warmth >= 0) {
            warmth = levels.warmth;
            if (previousWarmth != warmth)
                inkview_SetFrontlightColor(warmth);
        }
#endif
        if (levels.brightness == 0) {
            if (GetFrontlightEnabled() > 0)
                SetFrontlightEnabled(0);
        } else {
            if (GetFrontlightState() != levels.brightness)
                SetFrontlightState(levels.brightness);
            if (GetFrontlightEnabled() <= 0)
                SetFrontlightEnabled(1);
        }
        standbyFrontlight.rememberPreset(levels.brightness, warmth);
        syncFrontlightStatus();
        setDirty();
        _wm->update(false);
    }

    readingtime::Tracker _readingTime;
    bool _readingForeground = false;
    bool _readingOpeningBook = false;
    bool _readingTimeTimerArmed = false;

    lString32 readingTimeFile() const
    {
        return _historyFileName.empty() ? lString32() : LVExtractPath(_historyFileName) + U"reading-time.ini";
    }

    static void readingTimeCheckpoint()
    {
        if (auto *reader = instance) {
            reader->_readingTimeTimerArmed = false;
            reader->updateReadingTime();
            reader->_readingTime.save(reader->readingTimeFile());
        }
    }

    void updateReadingTime(bool input = false)
    {
        if (!_readingTime.hasBook() || readingTimeFile().empty())
            return;
        const auto current = readingTimeNow();
        const bool visible = _readingForeground && !_readingOpeningBook && !isStandByMode && !exiting && IsTaskActive() &&
            GetEventHandler() == main_handler && _wm->getTopVisibleWindow() == this;
        _readingTime.observe(current, visible, input);
        if (!_readingTimeTimerArmed && _readingTime.counting(current)) {
            _readingTimeTimerArmed = true;
            SetWeakTimer("ReadingTime", readingTimeCheckpoint, readingtime::checkpointInterval);
        }
    }

    static lString32 formatReadingTime(readingtime::Millis milliseconds)
    {
        const auto seconds = milliseconds / 1000;
        lString32 text(seconds >= 3600 ? _("$1 h $2 min") : _("$1 min $2 s"));
        text.replaceParam(1, lString32::itoa(seconds >= 3600 ? seconds / 3600 : seconds / 60));
        text.replaceParam(2, lString32::itoa(seconds >= 3600 ? seconds / 60 % 60 : seconds % 60));
        return text;
    }

    void showReadingTime()
    {
        updateReadingTime();
        readingtime::Totals totals;
        if (!_readingTime.summary(readingTimeFile(), readingTimeNow(), totals)) {
            Message(ICON_WARNING, _("Reading time"), _("Could not load reading time."), 4000);
            return;
        }

        lString8 body;
        addPropLine(body, _("Today"), formatReadingTime(totals.today));
        addPropLine(body, _("Past seven days"), formatReadingTime(totals.week));
        auto title = _docview->getTitle();
        if (title.empty())
            title = LVExtractFilename(_fileName);
        lString32 book = title.empty() ? lString32(_("This book")) : lString32(_("This book")) + U" · " + title;
        addPropLine(body, UnicodeToUtf8(book).c_str(), formatReadingTime(totals.book));
        auto *dialog = new CRViewDialog(_wm, lString32(_("Reading time")),
            CRViewDialog::makeFb2Xml(body), lvRect(), true, true);
        _wm->activateWindow(dialog);
    }

    ldomDocument *_editionRecoveryOffer = nullptr;

    void onBookOpened() override
    {
        _editionRecoveryOffer = _docview->previousEdition(true) ? _docview->getDocument() : nullptr;
        if (_editionRecoveryOffer)
            _wm->postCommand(PB_CMD_RECOVER_EDITION, 1);
    }

    void showEditionRecovery(bool automatic)
    {
        if (automatic) {
            if (_editionRecoveryOffer != _docview->getDocument())
                return;
            _editionRecoveryOffer = nullptr;
        }
        auto preview = _docview->previewEditionRecovery();
        if (preview.entries.empty())
            return;
        auto *menu = new CREditionRecoveryMenu(_wm, *_docview, std::move(preview), _wm->getScreen()->getRect(),
            [this](const LVDocView::EditionRecovery &plan) {
                if (_docview->applyEditionRecovery(plan)) {
                    saveHistory(lString32(), false);
                    requestFullRedraw();
                }
            });
        _wm->activateWindow(menu);
    }
#endif
    LVPageMap *printedPageMap()
    {
        auto *document = _docview->getDocument();
        return document && _docview->getDocFormat() == doc_format_epub ? document->getPageMap() : nullptr;
    }

    void openPrintedPageKeyboard()
    {
        auto *pages = printedPageMap();
        if (!pages || !pages->getChildCount())
            return;
        auto *document = _docview->getDocument();
        _wm->activateWindow(new CRPocketBookKeyboardWindow(_wm, CRPocketBookKeyboardWindow::Mode::PrintedPage,
            lString32(), [this, document](const lString32 &label) {
                if (_docview->getDocument() == document)
                    jumpToPrintedPage(label);
            }));
    }

    void jumpToPrintedPage(lString32 label)
    {
        auto *pages = printedPageMap();
        if (!pages)
            return;
        _docview->checkRender();
        ldomXPointer target;
        bool ambiguous = false;
        label.trimDoubleSpaces(false, false);
        label.lowercase();
        for (int i = 0; i < pages->getChildCount(); ++i) {
            auto *page = pages->getChild(i);
            auto text = page->getLabel();
            text.trimDoubleSpaces(false, false);
            if (text.lowercase() != label)
                continue;
            const auto candidate = page->getNavigationTarget();
            if (candidate.isNull())
                continue;
            if (!target.isNull() && target != candidate) {
                ambiguous = true;
                break;
            }
            target = candidate;
        }
        if (ambiguous || target.isNull()) {
            _wm->update(true);
            Message(ICON_WARNING, _("Printed page"), ambiguous ? _("More than one printed page has this label.")
                                                               : _("Printed page not found."), 3500);
            return;
        }
        _docview->savePosToNavigationHistory();
        _docview->goToBookmark(target);
        _docview->updateBookMarksRanges();
        requestFullRedraw();
        _wm->update(true);
    }

    void onBookSwitched() override
    {
#ifdef POCKETBOOK_FW6
        _linkedIllustration.Clear();
#endif
        delete _dictDlg;
        _dictDlg = nullptr;
        if (_toc)
            freeContents();
        pbGlobals->setFileName(_fileName);
    }
protected:
#ifdef POCKETBOOK_FW6
    virtual readingtime::Instant readingTimeNow() const { return readingtime::now(); }
#endif
    LVImageSourceRef getQuickMenuImage()
    {
        const char *lang = pbGlobals->getLang();

        if ( lang && lang[0] ) {
            lString32 imgName("cr3_pb_quickmenu_$1.png");
            imgName.replaceParam(1, cs32(lang));
            CRLog::debug("Quick menu image name: %s",UnicodeToLocal(imgName).c_str());
            LVImageSourceRef img = _wm->getSkin()->getImage(imgName);
            if ( !img.isNull())
                return img;
        }
        return _wm->getSkin()->getImage(U"cr3_pb_quickmenu.png");
    }

    ibitmap * getQuickMenuBitmap() {
        if (_bm3x3 == NULL) {
            LVImageSourceRef img = getQuickMenuImage();
            if ( !img.isNull() ) {
                _bm3x3 = NewBitmap(img->GetWidth(), img->GetHeight());
                LVGrayDrawBuf tmpBuf( img->GetWidth(), img->GetHeight(), _bm3x3->depth );

                tmpBuf.Draw(img, 0, 0, img->GetWidth(), img->GetHeight(), true);
                if(4 == _bm3x3->depth) {
                    Draw4Bits(tmpBuf, _bm3x3->data, 0, 0, img->GetWidth(), img->GetHeight());
                } else {
                    memcpy(_bm3x3->data, tmpBuf.GetScanLine(0), _bm3x3->height * _bm3x3->scanline);
                }
                m_bmFromSkin = true;
            } else
                _bm3x3 = GetResource(const_cast<char*>(PB_QUICK_MENU_BMP_ID), NULL);

            if (_bm3x3 == NULL) {
                _bm3x3 = NewBitmap(128, 128);
                m_bmFromSkin = true;
            }
            CRGUIAcceleratorTableRef menuItems = _wm->getAccTables().get(lString32("quickMenuItems"));
            int count = 0;
            if ( !menuItems.isNull() && menuItems->length()>1 ) {
                for (int i=0; i < menuItems->length(); i++) {
                    const CRGUIAccelerator * acc = menuItems->get( i );
                    int cmd = acc->commandId;
                    int param = acc->commandParam;
                    if (cmd == PB_CMD_NONE) {
                         _strings3x3[count] = TR("@Menu");
                         _quick_menuactions[count++] = 0;
                    } else {
                        _strings3x3[count] = getCommandName( cmd, param );
                        _quick_menuactions[count++] =
                            CRPocketBookWindowManager::instance->getPocketBookCommandIndex( cmd, param );
                    }
                }
            }
            if ( 9 != count) {
                lString8 menuTextId(PB_QUICK_MENU_TEXT_ID);
                for (int i = 0; i < 9; i++) {
                    menuTextId[PB_QUICK_MENU_TEXT_ID_IDX] = '0' + i;
                    _strings3x3[i] = GetThemeString((char *)menuTextId.c_str(), (char *)def_menutext[i]);
                }
                lString8 menuActionId(PB_QUICK_MENU_ACTION_ID);
                for (int i = 0; i < 9; i++) {
                    menuActionId[PB_QUICK_MENU_ACTION_ID_IDX] = '0' + i;
                    char *action = (char*)GetThemeString((char *)menuActionId.c_str(), (char *)def_menuaction[i]);
                    _quick_menuactions[i] = CRPocketBookWindowManager::instance->getPocketBookCommandIndex(action);
                }
            }
        }
        return _bm3x3;
    }

    bool rotateApply(int params,  bool saveOrient = true)
    {
        cancelPausedRotation();
        int orient = GetOrientation();
        if (orient == params)
            return true;
        if (params == -1 || pbGlobals->getKeepOrientation() == 0 || pbGlobals->getKeepOrientation() == 2) {
            SetGlobalOrientation(params);
        } else {
            SetOrientation(params);
        }
        cr_rotate_angle_t oldOrientation = pocketbook_orientations[orient];
        cr_rotate_angle_t newOrientation = pocketbook_orientations[GetOrientation()];
        if (saveOrient) {
            CRPropRef newProps = getNewProps();
            newProps->setInt(PROP_POCKETBOOK_ORIENTATION, newOrientation);
            applySettings();
            saveSettings(lString32::empty_str);
        }
        int dx = _wm->getScreen()->getWidth();
        int dy = _wm->getScreen()->getHeight();
        if ((oldOrientation & 1) == (newOrientation & 1)) {
            _wm->reconfigure(dx, dy, newOrientation);
            _wm->update(true);
        } else
            _wm->reconfigure(dy, dx, newOrientation);

        return true;
    }

    bool quickMenuApply(int params)
    {
        if (params >= 0 && params < 9) {
            int index = _quick_menuactions[params];
            if (pbActions[index].commandId >= 0) {
                _wm->postCommand(pbActions[index].commandId, pbActions[index].commandParam);
            }
        } else
            // Shouldn't happen
            CRLog::error("Unexpected parameter in CRPocketBookDocView::onCommand(%d, %d)",
                         PB_QUICK_MENU_SELECT, params);
        return true;
    }

#ifdef POCKETBOOK_FW6
public:
    bool syncFrontlightStatus() {
        int enabled=GetFrontlightEnabled();
        int warmth=(gotFrontLightColor && inkview_GetFrontlightColor) ? inkview_GetFrontlightColor() : -1;
        return _docview->setFrontlightState(enabled,GetFrontlightState(),warmth);
    }
    void flush() {
        syncFrontlightStatus();
        V3DocViewWin::flush();
    }
private:
#endif
    void drawTouchFeedback()
    {
        CRRectSkinRef skin = _wm->getSkin()->getWindowSkin(U"#dialog")->getClientSkin();
        LVFontRef font = skin->getFont();
        if (font.isNull())
            return;

        const lString32 label = Utf8ToUnicode(_readingTouchEnabled
            ? _("Touch unlocked") : _("Touch locked"));
        LVDrawBuf &canvas = *_wm->getScreen()->getCanvas().get();
        const int lineHeight = font->getHeight();
        const int padding = lineHeight / 2;
        const int textWidth = font->getTextWidth(label.c_str(), label.length());
        const int width = std::min(canvas.GetWidth() - 2 * padding, textWidth + 2 * padding);
        const int left = (canvas.GetWidth() - width) / 2;
        const int top = std::max(_docview->getPageHeaderHeight(), lineHeight) + padding;
        const lvRect box(left, top, left + width, top + lineHeight + 2 * padding);
        const lUInt32 background = _docview->getBackgroundColor();
        const lUInt32 foreground = _docview->getTextColor();
        canvas.FillRect(box, background);
        canvas.Rect(box, foreground);
        skin->drawText(canvas, box, label, font, foreground, background,
            SKIN_HALIGN_CENTER | SKIN_VALIGN_CENTER);
    }

#ifdef POCKETBOOK_FW6
    bool onHistorySaveStateChanged(bool saved) override
    {
        const bool visible = !exiting && !isStandByMode && IsTaskActive() &&
                             GetEventHandler() == main_handler && _wm->getTopVisibleWindow() == this;
        ClearTimer(save_confirmation_timer);
        _showSaveConfirmation = saved && visible;
        if (_showSaveConfirmation)
            SetWeakTimer("SaveConfirmation", save_confirmation_timer, 2500);
        setDirty();
        if (visible)
            _wm->postEvent(new CRGUIUpdateEvent(false));
        return visible;
    }

    void drawHistorySaveStatus()
    {
        _retrySaveButton.clear();
        if (!_historySaveFailed && !_showSaveConfirmation)
            return;
        CRRectSkinRef skin = _wm->getSkin()->getWindowSkin(U"#dialog")->getClientSkin();
        LVFontRef font = readingSaveStatusFont(skin);
        if (font.isNull())
            return;

        const lString32 label(_historySaveFailed ? _("Reading progress not saved") : _("Reading progress saved."));
        const lString32 retry(_("Retry save"));
        LVDrawBuf &canvas = *_wm->getScreen()->getCanvas().get();
        const int lineHeight = font->getHeight();
        const int padding = std::max(8, lineHeight / 2);
        const int labelWidth = font->getTextWidth(label.c_str(), label.length());
        const int retryWidth = font->getTextWidth(retry.c_str(), retry.length());
        const int width = std::min(canvas.GetWidth() - 2 * padding,
                                   std::max(labelWidth, retryWidth) + 4 * padding);
        const int left = (canvas.GetWidth() - width) / 2;
        const int labelHeight = labelWidth > width - 2 * padding ? 2 * lineHeight : lineHeight;
        const int buttonHeight = lineHeight + 2 * padding;
        const int bottom = canvas.GetHeight() - padding;
        const int top = bottom - labelHeight - 2 * padding - (_historySaveFailed ? buttonHeight + padding : 0);
        const lvRect box(left, top, left + width, bottom);
        const lUInt32 background = _docview->getBackgroundColor();
        const lUInt32 foreground = _docview->getTextColor();
        canvas.FillRect(box, background);
        canvas.Rect(box, foreground);

        const lvRect text(left + padding, top + padding, left + width - padding, top + padding + labelHeight);
        const int alignment = SKIN_HALIGN_CENTER | SKIN_VALIGN_CENTER;
        skin->drawText(canvas, text, label, font, foreground, background, alignment | SKIN_WORD_WRAP);
        if (_historySaveFailed) {
            const int buttonWidth = std::min(width - 2 * padding, retryWidth + 4 * padding);
            const int buttonLeft = (canvas.GetWidth() - buttonWidth) / 2;
            _retrySaveButton = lvRect(buttonLeft, text.bottom + padding,
                                      buttonLeft + buttonWidth, bottom - padding);
            canvas.FillRect(_retrySaveButton, foreground);
            skin->drawText(canvas, _retrySaveButton, retry, font, background, foreground, alignment);
        }
    }

    bool handleRetrySaveTouch(const lvPoint &point, CRGUITouchEventType event)
    {
        if (event == CRTOUCH_DOWN) {
            _retrySavePressed = _readingTouchEnabled && _historySaveFailed && _retrySaveButton.isPointInside(point);
            if (_retrySavePressed)
                touchPointing = 0;
            return _retrySavePressed;
        }
        if (!_retrySavePressed)
            return false;
        if (event == CRTOUCH_UP) {
            _retrySavePressed = false;
            if (_readingTouchEnabled && _historySaveFailed && _retrySaveButton.isPointInside(point))
                _wm->postCommand(PB_CMD_RETRY_HISTORY_SAVE, 0);
        }
        return true;
    }
#endif

    void draw()
    {
        if (m_goToPage != -1) {
            CRRectSkinRef skin = _wm->getSkin()->getWindowSkin( U"#dialog" )->getClientSkin();
            LVDrawBuf * buf = _wm->getScreen()->getCanvas().get();
            lString32 text = lString32::itoa(m_goToPage + 1);
            lvPoint text_size = skin->measureText(text);
            lvRect rc;
            rc.left = _wm->getScreen()->getWidth() - 65;
            rc.top = _wm->getScreen()->getHeight() - text_size.y - 30;
            rc.right = rc.left + 60;
            rc.bottom = rc.top + text_size.y * 3/2;
            buf->FillRect(rc, _docview->getBackgroundColor());
            buf->Rect(rc, _docview->getTextColor());
            rc.shrink(1);
            buf->Rect(rc, _docview->getTextColor());
            skin->drawText(*buf, rc, text);
        } else {
            V3DocViewWin::draw();
            if (_touchFeedbackVisible)
                drawTouchFeedback();
#ifdef POCKETBOOK_FW6
            drawHistorySaveStatus();
#endif
        }
    }

    bool incrementPage(int delta)
    {
        if (m_goToPage == -1) {
            m_saveForceSoft = CRPocketBookScreen::instance->setForceSoftUpdate(true);
            m_goToPage = _docview->getCurPage();
        }
        m_goToPage = m_goToPage + delta * _docview->getVisiblePageCount();
        bool res = true;
        int page_count = _docview->getPageCount();
        if (m_goToPage >= page_count) {
            m_goToPage = page_count - 1;
            res = false;
        }
        if (m_goToPage < 0) {
            m_goToPage = 0;
            res = false;
        }
        if (res)
            setDirty();
        return res;
    }

    bool isTouchToggleTap(const lvPoint &point) const
    {
        const int slop = std::max(16, ScreenWidth() / 40);
        return touchPointing == 1 && abs(finger1.start.x - point.x) <= slop
            && abs(finger1.start.y - point.y) <= slop;
    }

    virtual bool onClientTouch(lvPoint &pt, CRGUITouchEventType evType)
    {
#ifdef POCKETBOOK_FW6
        if (handleRetrySaveTouch(pt, evType))
            return true;
#endif
        const bool longTap = evType == CRTOUCH_DOWN_LONG;
        const bool finishingTap = evType == CRTOUCH_UP || longTap;
        if (evType == CRTOUCH_DOWN) {
            finger1.start.x = pt.x;
            finger1.start.y = pt.y;
            touchPointing = 1;
            return !_readingTouchEnabled;
        }

        if (!_readingTouchEnabled) {
            if (evType == CRTOUCH_MULTI_TOUCH &&
#ifdef POCKETBOOK_FW6
                pt.y > 1)
#else
                max(pt.x, pt.y) > 2)
#endif
                touchPointing = 0;
            if (finishingTap) {
                if (isTouchToggleTap(pt)) {
                    const int zone = getTapZone(pt.x, pt.y, getProps());
                    if (zone == getTapZone(finger1.start.x, finger1.start.y, getProps())) {
                        int command, param;
                        getCommandForTapZone(zone, getProps(), longTap, command, param);
                        if (command == PB_CMD_TOGGLE_TOUCH_INPUT)
                            _wm->postCommand(command, param);
                    }
                }
                touchPointing = 0;
            }
            return true;
        }

        if (finishingTap) {
            const bool canToggleTouch = isTouchToggleTap(pt);

            // End of pinch
            #if defined(POCKETBOOK_PRO) && !defined(POCKETBOOK_PRO_PRO2)
            if( touchPointing == 2 ) {

                drawTemporaryZoom();
                // free(screenshot);
                touchPointing = 0;

                int zoom = int((fingersDistance.current - fingersDistance.start)/40);
                int currentFontSize = main_win->getDocView()->getFontSize();
                int newFontSize = min(max(currentFontSize + zoom, 16), 150);

                if( newFontSize != currentFontSize ) {
                    main_win->getDocView()->setFontSize(newFontSize);
                    main_win->getProps()->setInt(PROP_FONT_SIZE, main_win->getDocView()->getFontSize());
                    main_win->saveSettings(lString32::empty_str);
                }
                else {
                    CRPocketBookWindowManager::instance->update(true);
                }

                return true;
            }
            #endif

            touchPointing = 0;

            // If it should be ignored (triggered front light swipe)
            if( ignoreNextTouchRelease && CRTOUCH_DOWN_LONG != evType ) {
                ignoreNextTouchRelease = false;
                return true;
            }

            // If page turn swipe
            if( CRTOUCH_DOWN_LONG != evType && abs(finger1.start.x-pt.x) >= ScreenWidth() * MIN_PAGE_TURN_SWIPE_WIDTH &&
                CRPocketBookDocView::instance->getProps()->getIntDef(PROP_CTRL_PAGE_TURN_SWIPES, 1) == 1 ) {

                _wm->postCommand(finger1.start.x > pt.x ? DCMD_PAGEDOWN : DCMD_PAGEUP, 0);
                return true;
            }

            // If tap/long tap
            int tapZone = getTapZone(pt.x, pt.y, getProps());
            if( tapZone == getTapZone(finger1.start.x, finger1.start.y, getProps()) ) {
                int command = 0, param = 0;
                getCommandForTapZone(tapZone, getProps(), longTap, command, param);
                if (command == PB_CMD_TOGGLE_TOUCH_INPUT) {
                    if (canToggleTouch)
                        _wm->postCommand(command, param);
                    return true;
                }

#ifdef POCKETBOOK_FW6
                if (longTap && canToggleTouch && viewIllustration(pt, command, param))
                    return true;
#endif
                if (command == MCMD_DICT || command == MCMD_GO_LINK || longTap) {
                    ldomXPointer p = _docview->getNodeByPoint(pt);
                    if (!p.isNull()) {
                        if (command == MCMD_DICT) {
                            lvPoint wordPoint = p.toPoint();
                            showDictDialog(wordPoint);
                            return true;
                        }
                        m_link = p.getHRef();
                        if ( !m_link.empty() ) {
                            if (command != 0 && command != MCMD_GO_LINK) {
                                if (NULL == link_contextMenu[0].text)
                                    link_contextMenu[0].text = const_cast<char *>(getCommandName(MCMD_GO_LINK, 0));
                                link_contextMenu[1].index = command;
                                link_altParm = param;
                                link_contextMenu[1].text = const_cast<char *>(getCommandName(command, param));
                                OpenMenu(link_contextMenu, MCMD_GO_LINK, pt.x, pt.y, handle_LinksContextMenu );
                                return true;
                            } else {
                                _docview->goLink( m_link );
                                return showLinksDialog(true);
                            }
                        }
                    }
                }
                if (command != 0) {
                    _wm->postCommand(command, param);
                    return true;
                }
            }
        }

        // MULTI
        #if defined(POCKETBOOK_PRO) && !defined(POCKETBOOK_PRO_PRO2)
        else if (CRTOUCH_MULTI_TOUCH == evType && touchPointing &&
#ifdef POCKETBOOK_FW6
                 pt.y > 1)
#else
                 max(pt.x,pt.y) > 2)
#endif
        {

            if( CRPocketBookDocView::instance->getProps()->getIntDef(PROP_CTRL_PINCH_ZOOM, 1) == 0 ) {
                return true;
            }

            iv_mtinfo *mti;
#ifdef POCKETBOOK_FW6
            // EVT_MTSYNC carries the frame index in x and contact count in y.
            if ((mti = GetTouchInfoI(static_cast<unsigned int>(pt.x))) &&
                mti[0].active && mti[1].active) {
                int X1 = mti[0].x;
                int Y1 = mti[0].y;
                int X2 = mti[1].x;
                int Y2 = mti[1].y;
#else
            iv_mtinfo_54 *mti54; // iv_mtinfo changed starting with firmware 5.4

            if (inkview_GetTouchInfo && (mti = (*inkview_GetTouchInfo)())) {

                mti54 = (iv_mtinfo_54*)mti;
                bool mtinfo_new = (fw_major > 5) || (fw_major == 5 && fw_minor >= 4);
                int X1 = (mtinfo_new) ? mti54[0].x : mti[0].x;
                int Y1 = (mtinfo_new) ? mti54[0].y : mti[0].y;
                int X2 = (mtinfo_new) ? mti54[1].x : mti[1].x;
                int Y2 = (mtinfo_new) ? mti54[1].y : mti[1].y;
#endif
                float distance = sqrt((X2-X1)*(X2-X1)+(Y2-Y1)*(Y2-Y1));

                if (touchPointing == 1) {
                    if( (X1 != 0 || Y1 != 0) && (X2 != 0 || Y2 != 0) ) {

                        touchPointing = 2;
                        finger1.current.x = finger1.start.x = X1;
                        finger1.current.y = finger1.start.y = Y1;
                        finger2.current.x = finger2.start.x = X2;
                        finger2.current.y = finger2.start.y = Y2;
                        fingersDistance.current = fingersDistance.start = distance;

                        // screenshot = BitmapFromScreen(0, 0, ScreenWidth(), ScreenHeight());
                    }
                } else {
                    if( !(X2+Y2 == 0 || X1+Y1 == 0 || (X1==X2 && Y1==Y2) || distance < 5) ) {

                        finger1.current.x = X1;
                        finger1.current.y = Y1;
                        finger2.current.x = X2;
                        finger2.current.y = Y2;
                        fingersDistance.current = distance;

                        drawTemporaryZoom();
                    }
                }
            }
            return true;
        }
        #endif

        // DRAG
        #ifdef POCKETBOOK_PRO_FW5
        else if( evType == CRTOUCH_MOVE && touchPointing == 1 ) {

            // VERTICAL
            if( abs(finger1.start.x-pt.x) < abs(finger1.start.y-pt.y) ) {
                int front_light_swipes_mode = CRPocketBookDocView::instance->getProps()->getIntDef(PROP_CTRL_FRONT_LIGHT_SWIPES, 2);

                // Front light COLOR
                if( gotFrontLightColor && finger1.start.x < ScreenWidth()/2 ) {
                    if( front_light_swipes_mode == 1 ) {
                        setFrontLightColorValue(
                            /* bottom to top */
                            100 -
                            /* value (%) */
                            (
                                100 *
                                (
                                    /* touch point (PX) */
                                    pt.y -
                                    /* offset (PX) used to center the region */
                                    ScreenHeight() * FRONTLIGHT_SWIPE_USABLE_SCREEN_HEIGHT / 2
                                )
                                /
                                /* usable screen (PX) */
                                ( ScreenHeight() * FRONTLIGHT_SWIPE_USABLE_SCREEN_HEIGHT )
                            )
                            );
                        ignoreNextTouchRelease = true;
                    }
                    else if( front_light_swipes_mode == 2 ) {
                        setFrontLightColorValue(
                            getFrontLightColorValue() -
                            /* value (%) */
                            (
                                100 *
                                (
                                    /* step height (PX) */
                                    pt.y - finger1.start.y
                                )
                                /
                                /* usable screen (PX) */
                                ( ScreenHeight() * FRONTLIGHT_SWIPE_USABLE_SCREEN_HEIGHT )
                            )
                            );
                        finger1.start.y = pt.y;
                        ignoreNextTouchRelease = true;
                    }
                }

                // Front light BRIGHTNESS
                else {
                    if( front_light_swipes_mode == 1 ) {
                        setFrontLightValue(
                            /* bottom to top */
                            100 -
                            /* value (%) */
                            (
                                100 *
                                (
                                    /* touch point (PX) */
                                    pt.y -
                                    /* offset (PX) used to center the region */
                                    ScreenHeight() * FRONTLIGHT_SWIPE_USABLE_SCREEN_HEIGHT / 2
                                )
                                /
                                /* usable screen (PX) */
                                ( ScreenHeight() * FRONTLIGHT_SWIPE_USABLE_SCREEN_HEIGHT )
                            )
                            );
                        ignoreNextTouchRelease = true;
                    }
                    else if( front_light_swipes_mode == 2 ) {
                        setFrontLightValue(
                            getFrontLightValue() -
                            /* value (%) */
                            (
                                100 *
                                (
                                    /* step height (PX) */
                                    pt.y - finger1.start.y
                                )
                                /
                                /* usable screen (PX) */
                                ( ScreenHeight() * FRONTLIGHT_SWIPE_USABLE_SCREEN_HEIGHT )
                            )
                            );
                        finger1.start.y = pt.y;
                        ignoreNextTouchRelease = true;
                    }
                }
                return true;
            }

            // HORIZONTALY
            else {

            }

        }
        #endif

        return false;
    }
public:
#ifdef POCKETBOOK_FW6
    bool loadDocument(lString32 filename) override
    {
        pauseReadingTime(true);
        _readingOpeningBook = true;
        _bookLoadCanCancel = _docview->isDocumentOpened();
        _bookLoadStarted = false;
        _cancelBookLoadButton.clear();
        _cancelBookLoadPressed = false;
        _bookLoadPercent = -1;
        if (_bookLoadCanCancel) {
            ClearTimer(prefetchPageTimer);
            ClearTimer(coverPreparationTimer);
            ClearTimer(readerCheckpointTimer);
            ClearTimer(rotate_timer);
            cancelPausedRotation();
            dismissTouchFeedback();
            dismissSaveConfirmation();
            stopStandByTimer();
#ifdef BACKGROUND_CACHE_FILE_CREATION
            CRPocketBookWindowManager::instance->cancelCacheSwap();
#endif
        }
        const bool loaded = V3DocViewWin::loadDocument(filename);
        _readingOpeningBook = false;
        if (!deferredBookLoadEvents.empty())
            SetWeakTimer("BookLoadEvents", dispatchBookLoadEvents, 1);
        if (_bookLoadCanCancel && IsTaskActive()) {
            restartStandByTimer();
            scheduleReaderCheckpoint();
        }
        if (loaded) {
            const auto &fingerprint = _docview->getHistoryFingerprint();
            lString8 key = fingerprint.empty() ? lString8("path.") + readingpresets::keyForText(_fileName)
                                               : lString8("content.") + UnicodeToUtf8(fingerprint);
            _readingTime.openBook(key, readingTimeNow());
        }
        updateReadingTime();
        return loaded;
    }

    bool canCancelBookLoad() const override { return _readingOpeningBook && _bookLoadCanCancel; }
    bool IsLoadCanceled() const override { return canCancelBookLoad() && _bookLoadCanceled; }

    void OnLoadFileStart(lString32 filename) override
    {
        _bookLoadStarted = canCancelBookLoad();
        V3DocViewWin::OnLoadFileStart(filename);
    }

    bool OnLoadCheckpoint() override
    {
        if (!canCancelBookLoad() || !_bookLoadStarted || _bookLoadCanceled)
            return IsLoadCanceled();
        if (_cancelBookLoadButton.isEmpty() &&
                shouldShowLoadProgress())
            showProgress(lString32(), 10);
        if (!_bookLoadCanceled && !_cancelBookLoadButton.isEmpty() &&
                _bookLoadInputPoll.expired()) {
            _bookLoadInputPoll.restart(50);
            ProcessEventLoopQuick();
        }
        return IsLoadCanceled();
    }

    bool handleBookLoadEvent(int type, int first, int second)
    {
        if (!canCancelBookLoad())
            return false;
        // InkView is pumped inside the loader. Replay lifecycle events after the
        // book switch completes so they cannot reenter the document view.
        switch (type) {
        case EVT_POINTERDOWN:
            _cancelBookLoadPressed = _cancelBookLoadButton.isPointInside(lvPoint(first, second));
            break;
        case EVT_POINTERUP:
            if (_cancelBookLoadPressed && _cancelBookLoadButton.isPointInside(lvPoint(first, second)))
                _bookLoadCanceled = true;
            _cancelBookLoadPressed = false;
            break;
        case EVT_POINTERCANCEL:
            _cancelBookLoadPressed = false;
            break;
        case EVT_KEYRELEASE:
            if (first == IV_KEY_BACK)
                _bookLoadCanceled = true;
            break;
        case EVT_EXIT:
        case EVT_BACKGROUND:
        case EVT_HIDE:
            _bookLoadCanceled = true;
            deferredBookLoadEvents.push_back({type, first, second});
            break;
        case EVT_FOREGROUND:
        case EVT_SHOW:
        case EVT_ORIENTATION:
            deferredBookLoadEvents.push_back({type, first, second});
            break;
        }
        return true;
    }

    void pauseReadingTime(bool save)
    {
        if (_readingTime.hasBook())
            _readingTime.observe(readingTimeNow(), false);
        if (_readingTimeTimerArmed) {
            ClearTimer(readingTimeCheckpoint);
            _readingTimeTimerArmed = false;
        }
        if (save)
            _readingTime.save(readingTimeFile());
    }

    void readingTimeForeground(bool foreground)
    {
        _readingForeground = foreground;
        if (foreground)
            updateReadingTime();
        else
            pauseReadingTime(true);
    }

    void readingTimeInput() { updateReadingTime(true); }
    void resumeReadingTime() { updateReadingTime(); }

    bool onMultitouchFrame(int frame, int contacts) {
        lvPoint point(frame, contacts);
        return onClientTouch(point, CRTOUCH_MULTI_TOUCH);
    }
#endif
    static CRPocketBookDocView * instance;
    CRPocketBookDocView( CRGUIWindowManager * wm, lString32 dataDir )
        : V3DocViewWin(wm, dataDir, /*noDefaultDocument=*/true), _bm3x3(NULL), _toc(NULL), _tocLength(0), _dictDlg(NULL), _rotatetimerset(false),
        _lastturn(true), m_goToPage(-1), _restore_globOrientation(false), m_skipEvent(false),
        m_bmFromSkin(false)
    {
        instance = this;
    }

    virtual void closing()
    {
        CRLog::trace("V3DocViewWin::closing();");
#ifdef POCKETBOOK_FW6
        pauseReadingTime(true);
#endif
        readingOff();
        if (_restore_globOrientation) {
            SetGlobalOrientation(-1);
            _restore_globOrientation = false;
        }
        // InitDoc can destroy this window before a book has opened.
        if (!getDocView()->isDocumentOpened())
            return;
        V3DocViewWin::closing();
        pbGlobals->saveState(getDocView()->getCurPage(), getDocView()->getPageCount());
        if (!exiting) {
            free(standByImage);
            CloseApp();
        }
    }

    void reconfigure( int flags )
    {
        if ( m_bmFromSkin ) {
            free(_bm3x3);
            _bm3x3 = NULL;
            m_bmFromSkin = false;
        }
        V3DocViewWin::reconfigure(flags);
    }

    void showProgress( lString32 filename, int progressPercent )
    {
#ifdef POCKETBOOK_FW6
        if (canCancelBookLoad() && _bookLoadStarted) {
            if (_bookLoadCanceled)
                return;
            const bool firstPaint = _cancelBookLoadButton.isEmpty();
            if (firstPaint || (progressPercent != _bookLoadPercent && _bookLoadPaint.expired())) {
                auto *screen = _wm->getScreen();
                auto &canvas = *screen->getCanvas();
                auto skin = _wm->getSkin()->getWindowSkin(U"#dialog")->getClientSkin();
                auto font = skin->getFont();
                const lString32 title(_("Loading: please wait...")), cancel(_("Cancel"));
                const int line = font->getHeight();
                const int titleWidth = font->getTextWidth(title.c_str(), title.length());
                const int cancelWidth = font->getTextWidth(cancel.c_str(), cancel.length());
                const int width = std::min(canvas.GetWidth() - 2 * line,
                    std::max(line * 8, titleWidth + 2 * line));
                const int left = (canvas.GetWidth() - width) / 2;
                const int top = (canvas.GetHeight() - 6 * line) / 2;
                const lvRect panel(left, top, left + width, top + 6 * line);
                const lvRect text(left + line / 2, top + line / 2, panel.right - line / 2, top + 2 * line);
                const lvRect gauge(text.left, text.bottom + line / 2, text.right, text.bottom + line);
                const int buttonWidth = std::min(width - line,
                    std::max(4 * line, cancelWidth + 2 * line));
                _cancelBookLoadButton = lvRect((canvas.GetWidth() - buttonWidth) / 2, gauge.bottom + line,
                    (canvas.GetWidth() + buttonWidth) / 2, panel.bottom - line / 2);
                const int align = SKIN_HALIGN_CENTER | SKIN_VALIGN_CENTER;
                canvas.FillRect(panel, 0xFFFFFF);
                canvas.Rect(panel, 0);
                skin->drawText(canvas, text, title, font, 0, 0xFFFFFF, align | SKIN_WORD_WRAP);
                canvas.Rect(gauge, 0);
                canvas.FillRect(gauge.left + 1, gauge.top + 1,
                    gauge.left + 1 + (gauge.width() - 2) * progressPercent / 100, gauge.bottom - 1, 0);
                canvas.FillRect(_cancelBookLoadButton, 0);
                skin->drawText(canvas, _cancelBookLoadButton, cancel, font, 0xFFFFFF, 0, align);
                screen->invalidateRect(panel);
                screen->flush(firstPaint);
                _bookLoadPercent = progressPercent;
                _bookLoadPaint.restart(500);
                if (firstPaint)
                    _bookLoadInputPoll.restart(0);
            }
            OnLoadCheckpoint();
            return;
        }
#endif
        CRGUIWindowBase *wnd = new CRGUIWindowBase(_wm);
        // this is to avoid flashing when updating progressbar
        _wm->activateWindow(wnd);
        V3DocViewWin::showProgress(filename, progressPercent);
        _wm->closeWindow(wnd);
    }

    bool onCommand(int command, int params)
    {
        #if defined(POCKETBOOK_PRO) && !defined(POCKETBOOK_PRO_PRO2)
        if( systemPanelShown() ) {
            toggleSystemPanel();
            return true;
        }
        #endif

        switch(command) {
#ifdef POCKETBOOK_FW6
        case MCMD_SETTINGS_APPLY:
            applyInterfaceLanguage();
            break;
#endif
        case PB_CMD_MAIN_MENU:
            OpenMainMenu();
            return true;
#ifdef POCKETBOOK_FW6
        case PB_CMD_EXPORT_READER_BACKUP:
            if (LVFileExists(readerBackupFile()))
                Dialog(ICON_QUESTION, _("Export backup"), _("Replace the existing CoolReader backup?"),
                       _("Export backup"), _("Cancel"), exportReaderBackup);
            else
                exportReaderBackup(1);
            return true;
        case PB_CMD_RESTORE_READER_BACKUP:
            previewReaderRestore();
            return true;
        case PB_CMD_IMPORT_READER_PROGRESS:
            previewReaderProgressImport();
            return true;
        case PB_CMD_RECOVER_EDITION:
            showEditionRecovery(params != 0);
            return true;
#endif
        case PB_CMD_UPDATE_WINDOW:
            {
                bool save = CRPocketBookScreen::instance->setForceSoftUpdate(true);
                _wm->update(true, true);
                CRPocketBookScreen::instance->setForceSoftUpdate(save);
                return true;
            }
        case PB_QUICK_MENU:
            {
                CRPocketBookQuickMenuWindow *wnd = new CRPocketBookQuickMenuWindow(_wm,
                                                                                   getQuickMenuBitmap(), (const char **)_strings3x3);
#if defined(POCKETBOOK_FW6) && defined(POCKETBOOK_PRO) && !defined(POCKETBOOK_PRO_PRO2)
                wnd->setAssignments(pbQuickMenuAssignments(_props));
#endif
                _wm->activateWindow(wnd);
            }
            return true;
        case PB_CMD_ROTATE:
            {
                CRPocketBookRotateWindow *wnd = new CRPocketBookRotateWindow(_wm);
                _wm->activateWindow(wnd);
            }
            return true;
        case PB_QUICK_MENU_SELECT:
            return quickMenuApply(params);
        case mm_Orientation:
            {
                bool saveOrientation = (params != 1525); //magic number :)
                _newProps->getInt(PROP_POCKETBOOK_ORIENTATION, params);
                rotateApply(cr_oriantations[params], saveOrientation);
                return true;
            }
        case PB_CMD_ROTATE_ANGLE_SET:
            return rotateApply(params);
        case MCMD_SEARCH:
            pbOpenSearchKeyboard(_wm, lString32(), [this](const lString32 &query) {
                auto *window = new CRPocketBookSearchWindow(_wm, this, query);
                _wm->activateWindow(window);
                window->start();
            });
            return true;
        case MCMD_GO_PAGE:
            if (auto *pages = printedPageMap()) {
                if (pages->getChildCount()) {
                    auto *menu = new CRReaderMenu(_wm, nullptr, _("Go to page"), "", getMenuAccelerators());
                    menu->addItem(new CRReaderCommandItem(menu, PB_CMD_GO_SCREEN_PAGE, 0, _("Screen page"), ""));
                    menu->addItem(new CRReaderCommandItem(menu, PB_CMD_GO_PRINTED_PAGE, 0, _("Printed page"), ""));
                    menu->reconfigure(0);
                    _wm->activateWindow(menu);
                    return true;
                }
            }
            // fall through
        case PB_CMD_GO_SCREEN_PAGE:
            _wm->activateWindow(new CRPocketBookPageSelectorWindow(_wm));
            return true;
        case PB_CMD_GO_PRINTED_PAGE:
            openPrintedPageKeyboard();
            return true;
        case MCMD_GO_PAGE_APPLY:
            if (params <= 0)
                params = 1;
            if (params > _docview->getPageCount())
                params = _docview->getPageCount();
            if (V3DocViewWin::onCommand( command, params ))
                _wm->update(true);
            if (_toc)
                freeContents() ;
            return true;
        case MCMD_DICT:
            showDictDialog();
            return true;
        case PB_CMD_CONTENTS:
            showContents();
            return true;
        case PB_CMD_FRONT_LIGHT:
            showFrontLight();
            return true;

        #ifdef POCKETBOOK_PRO
        case PB_CMD_TASK_MANAGER:
            showTaskManager();
            return true;

        #ifndef POCKETBOOK_PRO_PRO2
        case PB_CMD_SYSTEM_PANEL:
            toggleSystemPanel();
            return true;
        #endif

        #ifdef POCKETBOOK_PRO_FW5
        case PB_CMD_FRONT_LIGHT_TOGGLE:
            toggleFrontLight();
            return true;
        case PB_CMD_OPEN_SYSTEM_PANEL:
            OpenControlPanel(NULL);
            return true;
        #endif

        case PB_CMD_LOCK_DEVICE:
            FlushEvents();
            SetWeakTimer("LockDevice", LockDevice, 350);
            return true;

        case PB_CMD_OTA_UPDATE:
            OTA_scheduleUpdate(OTA_BRANCH_STABLE);
            return true;

        case PB_CMD_OTA_UPDATE_DEV:
            OTA_scheduleUpdate(OTA_BRANCH_DEV);
            return true;
        #endif

        case PB_CMD_SET_BOOKMARK:
            CRLog::trace("PB_CMD_SET_BOOKMARK");
            main_win->getDocView()->saveCurrentPageShortcutBookmark(0);
            return true;

        case PB_CMD_UNSET_BOOKMARK:
            CRLog::trace("PB_CMD_UNSET_BOOKMARK");
            main_win->getDocView()->removeCurrentPageShortcutBookmark();
            return true;

        case PB_CMD_TOGGLE_BOOKMARK:
            if (CRBookmark *bookmark = _docview->currentPageIsBookmarked())
                _docview->removeBookmark(bookmark);
            else
                _docview->saveCurrentPageShortcutBookmark(0);
            return true;

#ifdef POCKETBOOK_FW6
        case PB_CMD_VIEW_ILLUSTRATION:
            if (!_linkedIllustration.isNull() && _illustrationDocument == _docview->getDocument())
                openIllustration(_linkedIllustration);
            _linkedIllustration.Clear();
            return true;

        case PB_CMD_READING_TIME:
            showReadingTime();
            return true;
        case PB_CMD_FRONTLIGHT_PRESETS:
            showFrontlightPresets();
            return true;
        case PB_CMD_FRONTLIGHT_PRESET_SAVE:
            saveFrontlightPreset();
            return true;
        case PB_CMD_FRONTLIGHT_PRESET_APPLY:
            applyFrontlightPreset(params);
            return true;

        case PB_CMD_RETRY_HISTORY_SAVE:
            if (_historySaveFailed)
                saveHistory(lString32(), false);
            return true;
#endif

        case PB_CMD_TOGGLE_TOUCH_INPUT:
            _readingTouchEnabled = !_readingTouchEnabled;
            _docview->setTouchInputDisabled(!_readingTouchEnabled);
            _touchFeedbackVisible = true;
            ClearTimer(touch_feedback_timer);
            SetWeakTimer("TouchFeedback", touch_feedback_timer, 2400);
            setDirty();
            touchPointing = 0;
            ignoreNextTouchRelease = false;
            return true;

        case PB_CMD_ENTER_STANDBY:
            CRLog::trace("PB_CMD_ENTER_STANDBY");
            enterStandByMode();
            return true;

        case PB_CMD_CLEAR_CACHE:
            if( ldomDocCache::enabled() && !openedCacheFile.empty() && !currentCacheDir.empty() ) {

                // Get cache files
                LVArray<lString32> files = LVArray<lString32>();
                if( getdir(UnicodeToUtf8(currentCacheDir).c_str(), files) == 0 ) {

                    lString32 skip = lString32("cr3cache.inx");
                    lString32 delimiter = lString32("/");
                    for( unsigned int i = 0; i < (unsigned int)files.length(); i++ ) {
                        if( files[i] == openedCacheFile || files[i] == skip )
                            continue;
                        unlink(UnicodeToUtf8( currentCacheDir + delimiter + files[i] ).c_str());
                    }

                    // Message
                    CRLog::trace("PB_CMD_CLEAR_CACHE: Cache cleared.");
                    Message(ICON_INFORMATION, const_cast<char*>("CoolReader"),
                        _("Cache cleared."), 2000);
                }
                else {
                    CRLog::trace("PB_CMD_CLEAR_CACHE: Unable to list the directory contents!");
                    Message(ICON_WARNING, const_cast<char*>("CoolReader"),
                        _("Unable to list the directory contents!"), 2000);
                }
            }
            else {
                CRLog::trace("PB_CMD_CLEAR_CACHE: Unable to clear cache!");
                Message(ICON_WARNING, const_cast<char*>("CoolReader"),
                    _("Unable to clear cache!"), 2000);
            }
            return true;
        case PB_CMD_FULL_UPDATE:
            CRPocketBookScreen::instance->resetFullUpdateCounter();
            FullUpdate();
            return true;
        case PB_CMD_INVERT_DISPLAY:
            toggleInvertDisplay();
            return true;
        case PB_CMD_STATUS_LINE:
            toggleStatusLine();
            return true;
        case MCMD_GO_LINK:
            if (!m_link.empty()) {
                _docview->goLink(m_link);
                m_link.clear();
                return showLinksDialog(true);
            }
            return showLinksDialog(false);
        case PB_CMD_MP3:
            if (params == 0)
                TogglePlaying();
            else
                OpenPlayer();
            return true;
        case PB_CMD_VOLUME:
            SetVolume(GetVolume() + params);
            return true;
        case DCMD_SAVE_TO_CACHE:
#ifdef BACKGROUND_CACHE_FILE_CREATION
            CRPocketBookWindowManager::instance->cancelCacheSwap();
#endif
            break;
        case MCMD_SWITCH_TO_RECENT_BOOK:
        case MCMD_OPEN_RECENT_BOOK:
#ifdef BACKGROUND_CACHE_FILE_CREATION
            CRPocketBookWindowManager::instance->cancelCacheSwap();
#endif
            if (getDocView()->isDocumentOpened())
                pbGlobals->saveState(getDocView()->getCurPage(), getDocView()->getPageCount());
            break;
        case PB_CMD_PAGEUP_REPEAT:
        case PB_CMD_PAGEDOWN_REPEAT:
            if (m_skipEvent) {
                m_skipEvent = false;
                return false;
            }
            if (params < 1)
                params = 1;
            m_skipEvent = true;
            return incrementPage(command == PB_CMD_PAGEUP_REPEAT ? -params : params);
        case PB_CMD_REPEAT_FINISH:
            if (m_goToPage != -1) {
                CRPocketBookScreen::instance->setForceSoftUpdate(m_saveForceSoft);
                int page = m_goToPage;
                m_goToPage = -1;
                m_skipEvent = false;
                _docview->goToPage(page);
                return true;
            }
            break;
        default:
            break;
        }
        return V3DocViewWin::onCommand( command, params );
    }

    bool showLinksDialog(bool backPreffered)
    {
        CRLinksDialog * dlg = CRLinksDialog::create( _wm, this, backPreffered );
        if ( !dlg )
            return false;
        dlg->setAccelerators( getDialogAccelerators() );
        _wm->activateWindow( dlg );
        return true;
    }

    lString8 bookDictionaryKey() { return dictview::bookDictionaryKey(_fileName); }

    CRPbDictionaryDialog *getDictDialog()
    {
        if (_dictDlg == NULL) {
            lString32 filename("dict.css");
            lString8 dictCss;
            if (_cssDir.length() > 0 && LVFileExists( _cssDir + filename ))
                LVLoadStylesheetFile( _cssDir + filename, dictCss );
            _dictDlg = new CRPbDictionaryDialog( _wm, this, dictCss );
        }
        return _dictDlg;
    }

    void showDictDialog(lvPoint &pt)
    {
        CRPbDictionaryDialog *dictionary = getDictDialog();
        CRPbDictionaryProxyWindow *dlg = new CRPbDictionaryProxyWindow(dictionary);
        _wm->activateWindow( dlg );
        dlg->startWordSelection(pt);
        dictionary->offerBookDictionary();
    }

    void showDictDialog()
    {
        CRPbDictionaryDialog *dictionary = getDictDialog();
        CRPbDictionaryProxyWindow *dlg = new CRPbDictionaryProxyWindow(dictionary);
        _wm->activateWindow( dlg );
        dlg->startWordSelection();
        dictionary->offerBookDictionary();
    }

    void showContents() {
        if (_toc != NULL)
            freeContents();
        LVPtrVector<LVTocItem, false> tocItems;
        _docview->getFlatToc(tocItems);
        std::vector<lString32> chapterParents;
        _tocLength = tocItems.length();

        int tocSize;

        if (_tocLength) {
            tocSize = (_tocLength + 1) * sizeof(tocentry);
            _toc = (tocentry *) malloc(tocSize);
            int j = 0;
            for (int i = 0; i < tocItems.length(); i++) {
                LVTocItem * item = tocItems[i];
                if (item->getName().empty())
                    continue;
                _toc[j].level = item->getLevel();
                _toc[j].position = item->getPage() + 1;
                _toc[j].page = _toc[j].position;
                lString32 parents;
                for (auto *parent = item->getParent(); parent; parent = parent->getParent()) {
                    if (!parent->getName().empty())
                        parents = parents.empty() ? parent->getName() : parent->getName() + U" / " + parents;
                }
                parents.trimDoubleSpaces(false, false);
                chapterParents.push_back(parents);
                _toc[j].text = strdup(UnicodeToUtf8(item->getName()).c_str());
                char *p = _toc[j++].text;
                while (*p) {
                    if (*p == '\r' || *p == '\n') *p = ' ';
                    p++;
                }
            }
            _tocLength = j;
            if (j == 0) {
                free(_toc);
                _toc = NULL;
            }
        }

        // If there are no TOC entries try setting the section bounds as TOC
        if( _tocLength == 0 ) {
            if( _toc != NULL ) {
                freeContents();
            }
            LVArray<int> dummy;
            LVArray<int> & sbounds = dummy;
            sbounds = main_win->getDocView()->getSectionBoundsPages();

            if( sbounds.length() > 1 ) {

                _tocLength = sbounds.length()+2;
                tocSize = _tocLength * sizeof(tocentry);
                _toc = (tocentry *) malloc(tocSize);

                int prevPage = 0;
                int index = 0;
                int page = 1;

                // Start
                _toc[index].level = 1;
                _toc[index].position = page;
                _toc[index].page = page;
                _toc[index].text = strdup(UnicodeToUtf8(lString32(_("Start"))).c_str());
                prevPage = page;

                // Content
                for( int sbound_index = 0; sbound_index < sbounds.length(); sbound_index++ ) {

                    page = sbounds[sbound_index]+1;
                    if( page == prevPage ) {
                        continue;
                    }

                    index++;
                    _toc[index].level = 1;
                    _toc[index].position = page;
                    _toc[index].page = page;
                    _toc[index].text = strdup(UnicodeToUtf8(lString32(_("Section")) +U" " + lString32::itoa(index)).c_str());
                    prevPage = page;
                }

                // End
                index++;
                page = main_win->getDocView()->getPageCount();
                _toc[index].level = 1;
                _toc[index].position = page;
                _toc[index].page = page;
                _toc[index].text = strdup(UnicodeToUtf8(lString32(_("End"))).c_str());

                // Set real TOC real length
                _tocLength = index+1;
            }
        }

        const bool hasLandmarks = _docview->getDocument()->getLandmarks()->getChildCount() > 0;
        if ( _tocLength == 0 && !hasLandmarks ) {
            Message(ICON_INFORMATION, const_cast<char*>("CoolReader"),
                    const_cast<char*>("@No_contents"), 2000);
            return;
        }

        #ifdef POCKETBOOK_FW6
        // OpenContents was removed; use CoolReader's own contents window.
        showTocTouchMenu(_toc, _tocLength, _docview->getCurPage() + 1, chapterParents);
        return;
        #else
        #ifdef POCKETBOOK_PRO

        // If device supports touch, resolution is greater than 800x600 and a FW5 skin is used
        if( hasLandmarks || (canUseNewTouchToc() && main_win->getProps()->getIntDef(PROP_USE_NEW_TOUCH_TOC, 1) == 1) ) {
            showTocTouchMenu(_toc, _tocLength, _docview->getCurPage() + 1, chapterParents);
            return;
        }

        #endif

        CRPocketBookContentsWindow *wnd = new CRPocketBookContentsWindow(_wm, _toc,
                                                                         _tocLength, _docview->getCurPage() + 1);
        _wm->activateWindow( wnd );
        #endif // POCKETBOOK_FW6
    }

    void showFrontLight() {
        if( isFrontLightSupported() ) {
            pbLaunchWaitBinary(PB_FRONT_LIGHT_BIN);
        }
        else {
            CRLog::trace("showFrontLight(): Front light isn't supported! You shouldn't be able to get here.");
            Message(ICON_WARNING,  const_cast<char*>("CoolReader"), (lString8(_("Couldn't find the front light binary  @")) + " " + PB_FRONT_LIGHT_BIN).c_str(), 2000);
        }
    }

    #ifdef POCKETBOOK_PRO
    void showTaskManager() {
        if( isTaskManagerSupported() ) {
            CRLog::trace("showTaskManager(): OpenTaskList()");
            OpenTaskList();
        }
        else {
            CRLog::trace("showTaskManager(): Task manager isn't supported! You shouldn't be able to get here.");
        }
    }
    #endif

    void readingOff()
    {
        CRLog::trace("readingOff()");
        dismissTouchFeedback();
        cancelPausedRotation();
        if (_rotatetimerset) {
            ClearTimer(rotate_timer);
            _rotatetimerset = false;
        }
    }

    void readingOn()
    {
        CRLog::trace("readingOn()");
        CRPropRef props = CRPocketBookDocView::instance->getProps();
        int rotate_mode = props->getIntDef(PROP_POCKETBOOK_ROTATE_MODE, PB_ROTATE_MODE_180);
        if (rotate_mode > PB_ROTATE_MODE_180_SLOW_PREV_NEXT && !_rotatetimerset) {
            SetWeakTimer("RotatePage", rotate_timer, 200);
            _rotatetimerset = true;
        }
    }

    virtual void activated()
    {
        V3DocViewWin::activated();
        readingOn();
#ifdef POCKETBOOK_FW6
        updateReadingTime();
#endif
    }

    virtual void covered()
    {
        V3DocViewWin::covered();
        readingOff();
#ifdef POCKETBOOK_FW6
        pauseReadingTime(false);
#endif
    }

    virtual void reactivated()
    {
        V3DocViewWin::reactivated();
        readingOn();
#ifdef POCKETBOOK_FW6
        updateReadingTime();
#endif
    }

    virtual ~CRPocketBookDocView()
    {
        ClearTimer(touch_feedback_timer);
#ifdef POCKETBOOK_FW6
        ClearTimer(save_confirmation_timer);
        ClearTimer(readingTimeCheckpoint);
#endif
        instance = NULL;
        if (main_win==this) main_win=NULL;
        if (_dictDlg != NULL)
            delete _dictDlg;
        if (m_bmFromSkin) {
            free(_bm3x3);
            _bm3x3 = NULL;
            m_bmFromSkin = false;
        }
    }

    CRPropRef getNewProps() {
        _props = _docview->propsGetCurrent() | _props;
        _newProps = LVClonePropsContainer( _props );
        return _newProps;
    }

    void onRotateTimer()
    {
        CRPropRef props = CRPocketBookDocView::instance->getProps();
        int rotate_mode = props->getIntDef(PROP_POCKETBOOK_ROTATE_MODE, PB_ROTATE_MODE_180);
        int rotate_angle = props->getIntDef(PROP_POCKETBOOK_ROTATE_ANGLE, 2);
        _rotatetimerset = false;
        int cn = GetOrientation();
        int x,y,z,rotatepercent;
        bool turn = false;
        ReadGSensor(&x,&y,&z);

        if (rotate_angle < 0)
            rotate_angle = 0;
        else if (rotate_angle > 10)
            rotate_angle = 10;
        rotatepercent = angles_measured[rotate_angle];
        switch (cn) {
        case ROTATE0:
        case ROTATE180:
            turn = (abs(x) > rotatepercent);
            break;
        case ROTATE90:
        case ROTATE270:
            turn = (abs(y) > rotatepercent);
            break;

        }
        CRLog::trace("rotatepercent = %d, x = %d", rotatepercent, x);
        if (_lastturn != turn) {   // only one page turn at a time!
            _lastturn = turn;
            if (turn) {
                if (rotate_mode >= PB_ROTATE_MODE_180_FAST_PREV_NEXT) {
                    switch (cn) {
                    case ROTATE0:
                        turn = x < 0;
                        break;
                    case ROTATE90:
                        turn = y < 0;
                        break;
                    case ROTATE270:
                        turn = y > 0;
                        break;
                    case ROTATE180:
                        turn = x > 0;
                        break;
                    }
                    if (rotate_mode == PB_ROTATE_MODE_180_FAST_NEXT_PREV)
                        turn = !turn;
                }
                if (turn)
                    SendEvent(main_handler, EVT_NEXTPAGE, 0, 0);
                else
                    SendEvent(main_handler, EVT_PREVPAGE, 0, 0);
                SetAutoPowerOff(0);
                SetAutoPowerOff(1);  // reset auto-power-off timer!
            }
        }
        if (rotate_mode > PB_ROTATE_MODE_180_SLOW_PREV_NEXT) {
            SetWeakTimer("RotatePage", rotate_timer, 200);
            _rotatetimerset = true;
        }
    }

    void cancelPausedRotation()
    {
        if (_pausedRotation < 0)
            return;
        _pausedRotation = -1;
        ClearTimer(paused_rotate_timer);
    }

#ifdef POCKETBOOK_FW6
    void dismissSaveConfirmation()
    {
        _showSaveConfirmation = false;
        setDirty();
    }
#endif

    void dismissTouchFeedback()
    {
        if (!_touchFeedbackVisible)
            return;
        _touchFeedbackVisible = false;
        ClearTimer(touch_feedback_timer);
        setDirty();
    }

private:
    void refreshAfterRotation(cr_rotate_angle_t orientation)
    {
#if defined(POCKETBOOK_PRO) && !defined(POCKETBOOK_PRO_PRO2)
        CRPocketBookQuickMenuWindow::DiscardPagePreview();
#endif
        int width = _wm->getScreen()->getWidth();
        int height = _wm->getScreen()->getHeight();
        if ((_wm->getScreenOrientation() ^ orientation) & 1)
            std::swap(width, height);
        _wm->reconfigure(width, height, orientation);
        // A resize already queues a full update. Coalesce before painting.
        _wm->postEvent(new CRGUIUpdateEvent(true));
        _wm->processPostedEvents();
    }

public:
    void onPausedRotation()
    {
        const int requested = _pausedRotation;
        if (requested < 0)
            return;
        if (exiting || isStandByMode ||
#ifdef POCKETBOOK_FW6
                !IsTaskActive() || GetEventHandler() != main_handler ||
#endif
                getProps()->getIntDef(PROP_POCKETBOOK_ROTATE_MODE, PB_ROTATE_MODE_180) != PB_ROTATE_MODE_360) {
            _pausedRotation = -1;
            return;
        }
        if (GetOrientation() != requested)
            SetOrientation(requested);
        _pausedRotation = -1;
        const int actual = GetOrientation();
        if (actual < 0 || actual > 3)
            return;
        const auto orientation = pocketbook_orientations[actual];
        const auto previous = _wm->getScreenOrientation();
        if (previous == orientation)
            return;
        if ((previous ^ orientation) & 1) {
            SetGlobalOrientation(requested);
            _restore_globOrientation = true;
        }
        refreshAfterRotation(orientation);
    }

    void onAutoRotation(int par1)
    {
        CRLog::trace("onAutoRotation(%d)", par1);
        if (par1 < 0 || par1 > 3) {
            cancelPausedRotation();
            return;
        }
        cr_rotate_angle_t oldOrientation = _wm->getScreenOrientation();
        cr_rotate_angle_t newOrientation = pocketbook_orientations[par1];
        CRLog::trace("onAutoRotation(), oldOrient = %d, newOrient = %d", oldOrientation, newOrientation);
        int rotate_mode = getProps()->getIntDef(PROP_POCKETBOOK_ROTATE_MODE, PB_ROTATE_MODE_180);
        const bool axesChanged = (oldOrientation ^ newOrientation) & 1;
        if (axesChanged && rotate_mode == PB_ROTATE_MODE_360) {
            // Debounce changes to the candidate, including a return to the current angle.
            if (_pausedRotation != par1) {
                cancelPausedRotation();
                _pausedRotation = par1;
                SetWeakTimer("ApplyOrientation", paused_rotate_timer, 400);
            }
            return;
        }
        cancelPausedRotation();
        if (oldOrientation == newOrientation)
            return;
        if (axesChanged) {
            CRLog::trace("rotate_mode && (oldOrientation & 1) != (newOrientation & 1)");
            if (rotate_mode == PB_ROTATE_MODE_180 || rotate_mode > PB_ROTATE_MODE_180_SLOW_PREV_NEXT)
                return;
            bool prev = false;
            if (rotate_mode == PB_ROTATE_MODE_180_SLOW_PREV_NEXT) {    // back+forward
                switch (oldOrientation) {
                case CR_ROTATE_ANGLE_0:
                    prev = (newOrientation == CR_ROTATE_ANGLE_90);
                    break;
                case CR_ROTATE_ANGLE_90:
                    prev = (newOrientation == CR_ROTATE_ANGLE_180);
                    break;
                case CR_ROTATE_ANGLE_270:
                    prev = (newOrientation == CR_ROTATE_ANGLE_0);
                    break;
                case CR_ROTATE_ANGLE_180:
                    prev = (newOrientation == CR_ROTATE_ANGLE_270);
                    break;
                }
            }
            if (prev)
                SendEvent(main_handler, EVT_PREVPAGE, 0, 0);
            else
                SendEvent(main_handler, EVT_NEXTPAGE, 0, 0);
            SetAutoPowerOff(0);
            SetAutoPowerOff(1);  // reset auto-power-off timer!
        } else {
            SetOrientation(par1);
            refreshAfterRotation(newOrientation);
        }
    }
    void OnFormatStart()
    {
#ifdef BACKGROUND_CACHE_FILE_CREATION
        CRPocketBookWindowManager::instance->cancelCacheSwap();
#endif
        if (!_restore_globOrientation) {
            CRPropRef props = CRPocketBookDocView::instance->getProps();
            int rotate_mode = props->getIntDef(PROP_POCKETBOOK_ROTATE_MODE, PB_ROTATE_MODE_180);
            if (PB_ROTATE_MODE_360 == rotate_mode && -1 == GetGlobalOrientation()) {
                SetGlobalOrientation(GetOrientation());
                _restore_globOrientation = true;
            }
        }
        V3DocViewWin::OnFormatStart();
    }
    void OnFormatEnd()
    {
        V3DocViewWin::OnFormatEnd();
#ifdef BACKGROUND_CACHE_FILE_CREATION
        CRPocketBookWindowManager::instance->scheduleCacheSwap();
#endif
        if (_restore_globOrientation) {
            SetGlobalOrientation(-1);
            _restore_globOrientation = false;
        }
    }
    void OnExternalLink( lString32 url, ldomNode * node )
    {
        lString32 protocol;
        lString32 path;

        if ( url.split2(lString32(":"), protocol, path ) ) {
            if (!protocol.compare(U"file") && path.startsWith(U"//") && path.length() > 5) {
                lString32 anchor;
                int p = path.pos(U"#");
                if (p > 2) {
                    anchor = path.substr(p + 1);
                    path = path.substr(2, p -2);
                } else
                    path = path.substr(2, path.length() - 1);
                OpenBook(UnicodeToLocal(path).c_str(), UnicodeToLocal(anchor).c_str(), 1);
            }
        } else
            Message(ICON_WARNING, "CR3", "@Is_ext_link", 2000);
    }
};

CRPocketBookDocView * CRPocketBookDocView::instance = NULL;

static void rotate_timer()
{
    CRPocketBookDocView::instance->onRotateTimer();
}

static void paused_rotate_timer()
{
    CRPocketBookDocView::instance->onPausedRotation();
}

static void touch_feedback_timer()
{
    auto *reader = CRPocketBookDocView::instance;
    if (!reader)
        return;
    reader->dismissTouchFeedback();
    auto *wm = CRPocketBookWindowManager::instance;
    if (!exiting && !isStandByMode && wm->getTopVisibleWindow() == reader
#ifdef POCKETBOOK_FW6
        && IsTaskActive() && GetEventHandler() == main_handler
#endif
    )
        wm->update(false);
}

#ifdef POCKETBOOK_FW6
static void save_confirmation_timer()
{
    auto *reader = CRPocketBookDocView::instance;
    if (!reader)
        return;
    reader->dismissSaveConfirmation();
    auto *wm = CRPocketBookWindowManager::instance;
    if (!exiting && !isStandByMode && IsTaskActive() && GetEventHandler() == main_handler &&
            wm->getTopVisibleWindow() == reader)
        wm->update(false);
}
#endif

CRPbDictionaryView::CRPbDictionaryView(CRGUIWindowManager * wm, CRPbDictionaryDialog *parent)
    : CRViewDialog(wm, lString32::empty_str, lString8::empty_str, lvRect(), false, true), _parent(parent),
    _dictsTable(16), _dictNames(NULL), _dictIndex(-1), _dictCount(0),
    _active(false), _selectedIndex(PB_DICT_DEACTIVATE), _itemsCount(dictview::Header::buttonCount), _translateResult(0)
{
    setSkinName(lString32("#dict"));
    _fullscreen = false;
    lvRect rect = _wm->getScreen()->getRect();
    CRWindowSkinRef skin = getSkin();
    if ( !skin.isNull() ) {
        CRRectSkinRef clientSkin = skin->getClientSkin();
        if ( !clientSkin.isNull() ) {
            getDocView()->setBackgroundColor(clientSkin->getBackgroundColor());
            getDocView()->setTextColor(clientSkin->getTextColor());
            getDocView()->setFontSize(clientSkin->getFontSize());
            getDocView()->setDefaultFontFace(UnicodeToUtf8(clientSkin->getFontFace()));
            getDocView()->setPageMargins( clientSkin->getBorderWidths() );
        }
    }
    lvRect margins = getDocView()->getPageMargins();
    margins.right += dictview::Scrollbar::gutterWidth;
    getDocView()->setPageMargins(margins);
    rect.top = rect.bottom - getDesiredHeight();
    _dictMenu = new CRPbDictionaryMenu(_wm, this);
    setRect(rect);
    _dictMenu->reconfigure(0);
    CRPropRef props = CRPocketBookDocView::instance->getProps();
    getDocView()->setVisiblePageCount(props->getIntDef(PROP_POCKETBOOK_DICT_PAGES, 1));
    prepareBookDictionary();
}

lString32 CRPbDictionaryView::savedBookDictionary()
{
    if (_bookDictionaryKey.empty()) return lString32();
    CRPropRef props = CRPocketBookDocView::instance->getProps();
    const lString32 id = props->getStringDef((_bookDictionaryKey + ".source").c_str());
    if (id.empty()) return props->getStringDef(_bookDictionaryKey.c_str());
    for (int index = 0; index < _dictCount; ++index)
        if (sourceId(index) == id) return Utf8ToUnicode(_dictNames[index]);
    return lString32();
}

lString32 CRPbDictionaryView::defaultDictionary()
{
    return CRPocketBookDocView::instance->getProps()->getStringDef(PROP_POCKETBOOK_DICT, pbGlobals->getDictionary());
}

void CRPbDictionaryView::rememberDictionary()
{
    CRPocketBookDocView *reader = CRPocketBookDocView::instance;
    const char *key = _bookDictionaryKey.empty() ? PROP_POCKETBOOK_DICT : _bookDictionaryKey.c_str();
    reader->getProps()->setString(key, _caption);
    if (!_bookDictionaryKey.empty())
        reader->getProps()->setString((_bookDictionaryKey + ".source").c_str(), sourceId(_dictIndex));
    reader->saveSettings(lString32());
}

void CRPbDictionaryView::prepareBookDictionary()
{
#ifdef POCKETBOOK_FW6
    cancelCombinedLookup();
#endif
    lString8 key = CRPocketBookDocView::instance->bookDictionaryKey();
    if (_bookInitialized && key == _bookDictionaryKey) {
#ifdef POCKETBOOK_FW6
        // A pack may have been installed while this book's dialog was closed.
        loadDictionaries();
        restoreDictionaryAfterEntries();
        openLookupDictionary();
        _word.clear();
        _dictionaryMatches.clear();
#endif
        return;
    }
    _bookInitialized = true;
    _bookDictionaryKey = key;
    _bookSuggestionShown = false;
    _word.clear();
    _missedWord.clear();
    _suggestedDictionary.clear();
    _dictionaryMatches.clear();
    _dictionaryBeforeEntries.clear();
#ifdef POCKETBOOK_FW6
    _downloadSuggestion = nullptr;
    pbClearDictionaryCache();
#endif
    _pendingArticle.clear();
    _translateResult = 0;
    _selectedIndex = PB_DICT_DEACTIVATE;
    resetTouch();
    loadDictionaries();
    openLookupDictionary();
    if (_dictIndex >= 0) {
        getDocView()->createDefaultDocument(lString32::empty_str, Utf8ToUnicode(TR("@Word_not_found")));
        setDirty();
        return;
    }
#ifdef POCKETBOOK_FW6
    _caption = lString32(_("Dictionary"));
    getDocView()->createDefaultDocument(lString32::empty_str, lString32(_dictCount && _sources.order(true).empty()
        ? _("No dictionary sources enabled.")
        : _("No accessible dictionary is available. Tap the dictionary name above, then Get dictionaries to install one.")));
#else
    getDocView()->createDefaultDocument(lString32::empty_str, Utf8ToUnicode(TR("@Dic_error")));
#endif
    setDirty();
}

int CRPbDictionaryView::recommendedBookDictionary()
{
    if (_bookDictionaryKey.empty() || (_dictIndex >= 0 && savedBookDictionary() == _caption)) return -1;
    dictview::DictionaryPreference preference(CRPocketBookDocView::instance->getBookLanguage(), crCurrentLang);
    auto enabled = _sources.order(true);
    return dictview::suggestDictionary(preference, _dictNames, _dictCount, -1, &enabled);
}

void CRPbDictionaryView::offerBookDictionary()
{
    if (_bookSuggestionShown) return;
    _bookSuggestionShown = true;
#ifdef POCKETBOOK_FW6
    if (_dictCount > 1) return;
#endif
    if (recommendedBookDictionary() >= 0) selectDictionary();
}

lString32 CRPbDictionaryView::sourceId(int index) const
{
#ifdef POCKETBOOK_FW6
    return Utf8ToUnicode(pbDictionarySourceId(_dictNames[index]).c_str());
#else
    return Utf8ToUnicode(_dictNames[index]);
#endif
}

void CRPbDictionaryView::loadDictionaries()
{
    const lString32 active = _dictIndex >= 0 ? sourceId(_dictIndex) : lString32();
    _dictsTable.clear();
    _dictNames = pbEnumDictionaries();
    std::vector<lString32> installed;
    _dictIndex = -1;
    for (_dictCount = 0; _dictNames && _dictNames[_dictCount]; _dictCount++) {
        const lString32 name = Utf8ToUnicode(_dictNames[_dictCount]);
        _dictsTable.set(name, _dictCount);
        installed.push_back(sourceId(_dictCount));
        if (installed.back() == active) {
            _dictIndex = _dictCount;
            _caption = name;
        }
    }
    _sources.load(lString32(dictionarySourcesPath));
    _sources.refresh(installed);
    _sourcePreferencesSaved = LVFileExists(lString32(dictionarySourcesPath));
    if (!active.empty() && !_sources.enabled(_dictIndex)) {
        pbCloseDictionary();
        _dictIndex = -1;
    }
    CRLog::trace("_dictCount = %d", _dictCount);
}

bool CRPbDictionaryView::openDictionaryIndex(int index, bool cache)
{
    if (!_sources.enabled(index)) return false;
    if (_dictIndex == index) return true;
    if (_dictIndex >= 0) pbCloseDictionary();
    _dictIndex = -1;
#ifdef POCKETBOOK_FW6
    if (!pbOpenDictionary(_dictNames[index], cache)) return false;
#else
    if (!pbOpenDictionary(_dictNames[index])) return false;
#endif
    _dictIndex = index;
    _caption = Utf8ToUnicode(_dictNames[index]);
    return true;
}

bool CRPbDictionaryView::openAvailableDictionary(const lString32 &preferred, const lString32 &fallback)
{
    int first = -1, second = -1;
    _dictsTable.get(preferred, first);
    _dictsTable.get(fallback, second);
    if (openDictionaryIndex(first) || (second != first && openDictionaryIndex(second))) return true;
    for (int index : _sources.order(true))
        if (index != first && index != second && openDictionaryIndex(index)) return true;
    return false;
}

void CRPbDictionaryView::openLookupDictionary()
{
    const lString32 fallback = _sourcePreferencesSaved ? lString32() : defaultDictionary();
    if (!openAvailableDictionary(savedBookDictionary(), fallback)) {
        if (_dictIndex >= 0) pbCloseDictionary();
        _dictIndex = -1;
        _caption = lString32(_("Dictionary"));
    }
}

bool CRPbDictionaryView::openEntriesDictionary(const lString32 &name)
{
    int index = -1;
    if (!_dictsTable.get(name, index)) return false;
    if (index == _dictIndex) return true;

    const lString32 previous = _caption;
    if (!openDictionaryIndex(index, true)) {
        openAvailableDictionary(previous, defaultDictionary());
        return false;
    }
    if (_dictionaryBeforeEntries.empty()) _dictionaryBeforeEntries = previous;
    return true;
}

bool CRPbDictionaryView::showMatchedEntries()
{
    if (_dictionaryMatches.size() == 1) {
        const auto &match = _dictionaryMatches.front();
        if (!openEntriesDictionary(match.name)) return false;
        return _dictMenu->newPage(match.article.word(), match.article.translation());
    }

    _dictMenu->clearRows();
    const lString32 preferred = _caption;
    for (const auto &match : _dictionaryMatches) {
        int index = -1;
        if (_dictsTable.get(match.name, index) && openDictionaryIndex(index, true))
            _dictMenu->addEntryGroup(match.name, match.article);
    }
    openAvailableDictionary(preferred, defaultDictionary());
    return _dictMenu->showStaticRows();
}

void CRPbDictionaryView::restoreDictionaryAfterEntries()
{
    if (_dictionaryBeforeEntries.empty()) return;
    openAvailableDictionary(_dictionaryBeforeEntries, defaultDictionary());
    _dictionaryBeforeEntries.clear();
}

CRPbDictionaryView::~CRPbDictionaryView()
{
#ifdef POCKETBOOK_FW6
    cancelCombinedLookup();
#endif
    if (_dictIndex >= 0)
        pbCloseDictionary();
#ifdef POCKETBOOK_FW6
    pbClearDictionaryCache();
#endif
    delete _dictMenu;
    _dictMenu = NULL;
}

void CRPbDictionaryView::setRect( const lvRect & rc )
{
    if (rc != _rect)
        resetTouch();
    CRViewDialog::setRect(rc);
    _dictMenu->setRect(getRect());
}

void CRPbDictionaryView::Update()
{
    if (isArticleListActive())
        _dictMenu->setDirty();
    else
        setDirty();
    _parent->Update();
}

bool CRPbDictionaryView::isDirty()
{
    if (isArticleListActive()) {
        return _dictMenu->isDirty();
    }
    return CRViewDialog::isDirty();
}

bool CRPbDictionaryView::showToolbar()
{
    return CRPocketBookDocView::instance->getProps()->getBoolDef(PROP_POCKETBOOK_DICT_TOOLBAR, false);
}

bool CRPbDictionaryView::isExpanded() const
{
    return CRPocketBookDocView::instance->getProps()->getBoolDef(PROP_POCKETBOOK_DICT_EXPANDED, false);
}

bool CRPbDictionaryView::getTitleRect(lvRect &rc)
{
    if (!CRViewDialog::getTitleRect(rc)) return false;
    rc.bottom = rc.top+dictview::titleHeight(_rect, showToolbar());
    return true;
}

void CRPbDictionaryView::drawTitleBar()
{
    lvRect rc;
    CRWindowSkinRef skin = getSkin();
    if (skin.isNull() || !getTitleRect(rc)) return;
    lString32 title = _dictionaryMatches.empty() ? _caption : _dictionaryMatches.front().name;
#ifdef POCKETBOOK_FW6
    if (_lookup)
        title = _lookup->matches.empty() ? _lookup->preferredName : _lookup->matches.front().name;
#endif
    dictview::header(*_wm->getScreen()->getCanvas(),skin->getTitleSkin(),rc, dictview::name(title),
        _selectedIndex,_active,showToolbar(),canBrowseEntries(),isExpanded());
}

void CRPbDictionaryView::draw()
{
    int antialiasingMode = fontMan->GetAntialiasMode();
    if (antialiasingMode == 1)
        fontMan->SetAntialiasMode(font_aa_none);
    if (isArticleListActive()) {
        _dictMenu->draw();
    } else {
        if (_missedWord.empty()) {
            CRViewDialog::draw();
            articleScrollbar().draw(*_wm->getScreen()->getCanvas());
        } else
            drawMiss();
        _dirty = false;
    }
    if (antialiasingMode == 1)
        fontMan->SetAntialiasMode(font_aa_big);
}

void CRPbDictionaryView::updateMissSuggestions()
{
    dictview::DictionaryPreference preference(_missedWord, CRPocketBookDocView::instance->getBookLanguage(),
                                              crCurrentLang, _caption);
    auto enabled = _sources.order(true);
    int index = dictview::suggestDictionary(preference, _dictNames, _dictCount, _dictIndex, &enabled);
    _suggestedDictionary = index < 0 ? lString32() : Utf8ToUnicode(_dictNames[index]);
#ifdef POCKETBOOK_FW6
    _downloadSuggestion = index < 0 ? pbSuggestedDictionaryDownload(preference) : nullptr;
#endif
}

bool CRPbDictionaryView::hasMissSuggestion() const
{
#ifdef POCKETBOOK_FW6
    if (_downloadSuggestion) return true;
#endif
    return !_suggestedDictionary.empty();
}

void CRPbDictionaryView::showWordSuggestions()
{
    _selectedIndex = PB_DICT_ARTICLE_LIST;
    _translateResult = 1;
    _pendingArticle.clear();
    setDirty();
}

void CRPbDictionaryView::showMiss(const lString32 &word)
{
    _translateResult = 0;
    _missedWord = word;
    updateMissSuggestions();
    _pendingArticle.clear();
    _selectedIndex = PB_DICT_DEACTIVATE;
    setDirty();
}

void CRPbDictionaryView::drawMiss()
{
#ifdef POCKETBOOK_FW6
    if (_downloadSuggestion && pbDictionaryDownloadInstalled(*_downloadSuggestion)) {
        loadDictionaries();
        updateMissSuggestions();
    }
#endif
    lvRect client;
    CRWindowSkinRef skin = getSkin();
    if (skin.isNull() || !getClientRect(client)) return;
    LVDrawBuf &canvas = *_wm->getScreen()->getCanvas();
    canvas.FillRect(_rect, 0xffffff);
    drawTitleBar();
    CRRectSkinRef clientSkin = skin->getClientSkin();
    if (clientSkin.isNull()) return;
    dictview::MissLayout layout(client, hasMissSuggestion());
    const char *message = _dictCount ? _("Word not found.") : _("No dictionaries installed.");
    dictview::label(canvas, clientSkin, layout.message, lString32(message), std::min(32, layout.message.height()/2));
    lString32 action;
#ifdef POCKETBOOK_FW6
    if (_downloadSuggestion) {
        action = lString32(_("Download $1"));
        action.replaceParam(1, Utf8ToUnicode(pbDictionaryDownloadLabel(*_downloadSuggestion)));
    }
#endif
    if (!_suggestedDictionary.empty()) {
        action = lString32(_("Try $1"));
        action.replaceParam(1, dictview::name(_suggestedDictionary));
    }
    if (!action.empty())
        dictview::missAction(canvas, clientSkin, layout.suggestion, action, _active && _selectedIndex == PB_DICT_TRY_MISS);
    dictview::missAction(canvas, clientSkin, layout.edit, lString32(_("Edit word")), _active && _selectedIndex == PB_DICT_EDIT_MISS);
}

void CRPbDictionaryView::trySuggestedDictionary()
{
#ifdef POCKETBOOK_FW6
    if (_downloadSuggestion) {
        if (!pbDictionaryDownloadInstalled(*_downloadSuggestion)) {
            pbOfferDictionaryDownload(*_downloadSuggestion);
            return;
        }
        loadDictionaries();
        updateMissSuggestions();
    }
#endif
    int index = -1;
    if (_suggestedDictionary.empty() || !_dictsTable.get(_suggestedDictionary, index)) return;
    if (!_sources.enabled(index)) return;
    if (!openDictionaryIndex(index)) {
        openAvailableDictionary(_caption);
    } else {
        rememberDictionary();
        lString32 retry = _missedWord;
        _word.clear();
        translate(retry);
    }
    // One retry per miss keeps the action from cycling between dictionaries.
    _suggestedDictionary.clear();
#ifdef POCKETBOOK_FW6
    _downloadSuggestion = nullptr;
#endif
    if (_selectedIndex == PB_DICT_TRY_MISS) _selectedIndex = PB_DICT_EDIT_MISS;
    Update();
}

class CRDictionaryChoiceItem : public CRMenuItem {
    bool _suggested, _star;
    const lString32 &_activeName;
    const DictionarySources &_sources;
    CRMenu *_sourceMenu;
public:
    CRDictionaryChoiceItem(CRMenu *menu, int id, const lString32 &raw, const lString32 &activeName,
                           bool suggested, const DictionarySources &sources, CRMenu *sourceMenu)
        : CRMenuItem(menu,id,dictview::name(raw),LVImageSourceRef(),LVFontRef(),raw.c_str()),
          _suggested(suggested), _star(raw.pos(U" (StarDict)")>=0), _activeName(activeName),
          _sources(sources), _sourceMenu(sourceMenu) {}
    virtual lString32 getSubmenuValue() {
        return lString32(!_sources.enabled(_id) ? _("Off") :
            _suggested ? _("Suggested for this book") : _activeName == _propValue ? _("Selected") : _("Offline")) + U" · " +
            (_star ? _("StarDict") : _("PocketBook"));
    }
    int onSelect() override {
        return !_sources.enabled(_id) ? _sourceMenu->onSelect() : 0;
    }
    virtual void Draw(LVDrawBuf &buf,lvRect &rc,CRRectSkinRef skin,CRRectSkinRef,bool selected) {
        dictview::entry(buf,skin,rc,_label,getSubmenuValue(),selected);
        _itemDirty=false;
    }
};

class CRDictionarySourceActions : public CRMenu {
    const DictionarySources &_sources;
    std::function<bool(int, int)> _change;
    bool _star;

    void addAction(int other, const lString32 &label) {
        addItem(new CRMenuItem(this, other, label, LVImageSourceRef(), LVFontRef()));
    }

    bool onItemSelect(int index, int) override {
        if (index < 0 || index >= _items.length()) return true;
        const int other = _items[index]->getId();
        if (!_change(_id, other)) return true;
        auto &rows = _menu->getItems();
        if (other >= 0) {
            int current = 0, target = 0;
            while (rows[current] != this) ++current;
            while (rows[target]->getId() != other) ++target;
            std::swap(rows[current], rows[target]);
        }
        _menu->invalidateControls();
        _menu->setDirty();
        closeMenu(0);
        return true;
    }

public:
    CRDictionarySourceActions(CRMenu *parent, int index, const lString32 &raw,
                              const DictionarySources &sources, std::function<bool(int, int)> change)
        : CRMenu(parent->getWindowManager(), parent, index, dictview::name(raw),
                 LVImageSourceRef(), LVFontRef(), parent->getValueFont()),
          _sources(sources), _change(std::move(change)), _star(raw.pos(U" (StarDict)") >= 0) {
        setSkinName(lString32("#settings"));
        setAccelerators(parent->getAccelerators());
    }

    lString32 getSubmenuValue() override {
        return lString32(_sources.enabled(_id) ? _("On") : _("Off")) + U" · " +
            (_star ? _("StarDict") : _("PocketBook"));
    }

    void Draw(LVDrawBuf &buf, lvRect &rc, CRRectSkinRef skin, CRRectSkinRef, bool selected) override {
        dictview::entry(buf, skin, rc, _label, getSubmenuValue(), selected);
        _itemDirty = false;
    }

    int onSelect() override {
        invalidateControls();
        _items.clear();
        _selectedItem = -1;
        _topItem = 0;
        addAction(-1, lString32(_sources.enabled(_id) ? _("Disable dictionary") : _("Enable dictionary")));
        const auto order = _sources.order(false);
        const auto position = std::find(order.begin(), order.end(), _id);
        if (position != order.end()) {
            if (position != order.begin()) addAction(*(position - 1), lString32(U"↑ ") + _("Up"));
            if (position + 1 != order.end()) addAction(*(position + 1), lString32(U"↓ ") + _("Down"));
        }
        reconfigure(0);
        _wm->activateWindow(this);
        return 1;
    }
};

class CRDictionarySourcesMenu : public CRMenu {
public:
    explicit CRDictionarySourcesMenu(CRMenu *parent)
        : CRMenu(parent->getWindowManager(), parent, -1, lString32(_("Dictionary sources")),
                 LVImageSourceRef(), LVFontRef(), parent->getValueFont()) {
        setSkinName(lString32("#settings"));
        setAccelerators(parent->getAccelerators());
    }

    int onSelect() override {
        _wm->activateWindow(this);
        return 1;
    }
};

bool CRPbDictionaryView::changeSources(int index, int other)
{
    DictionarySources updated = _sources;
    if (other < 0) updated.toggle(index);
    else updated.swap(index, other);
    if (!updated.save(lString32(dictionarySourcesPath))) {
        Message(ICON_WARNING, _("Dictionary sources"), _("Could not save settings. Changes may be lost when CoolReader closes."), 3000);
        return false;
    }
    const lString32 word = _missedWord.empty() ? _word : _missedWord;
#ifdef POCKETBOOK_FW6
    cancelCombinedLookup();
#endif
    _sources = std::move(updated);
    _sourcePreferencesSaved = true;
    _dictionaryBeforeEntries.clear();
    openLookupDictionary();
    _word.clear();
    if (!word.empty()) translate(word);
    else {
        _translateResult = 0;
        _pendingArticle.clear();
        _dictionaryMatches.clear();
        _selectedIndex = PB_DICT_DEACTIVATE;
        const lString32 prompt = _sources.order(true).empty() ? lString32(_("No dictionary sources enabled."))
            : Utf8ToUnicode(TR("@Word_not_found"));
        getDocView()->createDefaultDocument(lString32(), prompt);
    }
    _parent->setDocDirty();
    Update();
    return true;
}

void CRPbDictionaryView::selectDictionary()
{
    CRLog::trace("selectDictionary()");
#ifdef POCKETBOOK_FW6
    const lString32 pendingWord = _lookup ? _lookup->query : lString32();
    cancelCombinedLookup();
#endif
    LVFontRef valueFont(fontMan->GetFont( VALUE_FONT_SIZE, 400, true, css_ff_sans_serif, lString8("Liberation Sans")));
    _dictionaryChoice = LVCreatePropsContainer();
    CRMenu * dictsMenu = new CRMenu(_wm, NULL, PB_CMD_SELECT_DICT,
                                    lString32(_("Choose dictionary")), LVImageSourceRef(), LVFontRef(), valueFont,
                                    _dictionaryChoice, PROP_POCKETBOOK_DICT);
    dictsMenu->setAccelerators(_wm->getAccTables().get("menu"));
    dictsMenu->setSkinName(lString32("#settings"));
    loadDictionaries();
    CRMenu *sources = nullptr;
    if (_dictCount) {
        sources = new CRDictionarySourcesMenu(dictsMenu);
        for (int index : _sources.order(false))
            sources->addItem(new CRDictionarySourceActions(sources, index, Utf8ToUnicode(_dictNames[index]),
                _sources, [this](int source, int other) { return changeSources(source, other); }));
        dictsMenu->addItem(sources);
    }
    int recommended = recommendedBookDictionary();
    if (recommended >= 0) {
        lString32 name = Utf8ToUnicode(_dictNames[recommended]);
        dictsMenu->addItem(new CRDictionaryChoiceItem(dictsMenu, recommended, name, _caption, true, _sources, sources));
    }
    for (int i = 0; i < _dictCount; i++) {
        if (i == recommended) continue;
        lString32 name = Utf8ToUnicode(_dictNames[i]);
        dictsMenu->addItem(new CRDictionaryChoiceItem(dictsMenu, i, name, _caption, false, _sources, sources));
    }
#ifdef POCKETBOOK_FW6
    CRMenu *downloads = pbCreateDictionaryDownloadsMenu(dictsMenu, _dictCount);
    downloads->setLabel(lString32(_("Get dictionaries")));
    dictsMenu->addItem(downloads);
#endif
    dictsMenu->reconfigure( 0 );
    _wm->activateWindow(dictsMenu);
#ifdef POCKETBOOK_FW6
    if (!pendingWord.empty())
        translate(pendingWord);
#endif
}

bool CRPbDictionaryView::isArticleListActive()
{
    return (_selectedIndex == PB_DICT_ARTICLE_LIST && _translateResult != 0 &&
            !_parent->isSelectingWord());
}

bool CRPbDictionaryView::canBrowseEntries()
{
#ifdef POCKETBOOK_FW6
    if (_lookup) return false;
#endif
    return _translateResult != 0 && !_word.empty() && _missedWord.empty() && !_parent->isSelectingWord();
}

void CRPbDictionaryView::onDictionarySelect()
{
    if (_dictionaryChoice.isNull()) return;
    lString32 chosen = _dictionaryChoice->getStringDef(PROP_POCKETBOOK_DICT);
    _dictionaryChoice.Clear();
    int index = -1;
    if (!_dictsTable.get(chosen, index) || !_sources.enabled(index)) return;
    const lString32 word = _missedWord.empty() ? _word : _missedWord;
#ifdef POCKETBOOK_FW6
    cancelCombinedLookup();
#endif
    if (openDictionaryIndex(index)) {
        _dictionaryBeforeEntries.clear();
        rememberDictionary();
    } else {
        openAvailableDictionary(_caption);
    }
    _word.clear();
    _parent->setDocDirty();
    _selectedIndex = PB_DICT_DEACTIVATE;
    if (!word.empty()) translate(word);
    Update();
}

void CRPbDictionaryView::noTranslation()
{
#ifdef POCKETBOOK_FW6
    cancelCombinedLookup();
#endif
    setTranslation(CRViewDialog::makeFb2Xml(lString8::empty_str));
    _pendingArticle.clear();
    setCurItem(PB_DICT_EXIT);
}

void CRPbDictionaryView::setCurItem(int index)
{
    CRLog::trace("setCurItem(%d)", index);
    if (_missedWord.empty() || (index != PB_DICT_TRY_MISS && index != PB_DICT_EDIT_MISS)) {
        if (index < 0)
            index = _itemsCount -1;
        else if (index >= _itemsCount)
            index = 0;
    }
    if (index == PB_DICT_ARTICLE_LIST) {
#ifdef POCKETBOOK_FW6
        if (_lookup) return;
#endif
        if (!_dictionaryMatches.empty()) {
            if (!canBrowseEntries() || (!isArticleListActive() && !showMatchedEntries()))
                return;
        } else if (_pendingArticle.present()) {
            PbDictionary::ArticleSnapshot article = _pendingArticle;
            _pendingArticle.clear();
            _dictMenu->newPage(article.word(), article.translation());
        } else
            _dictMenu->invalidateMenu();
    }
    _selectedIndex = index;
    Update();
}

void CRPbDictionaryView::searchDictionary()
{
    _wm->activateWindow(new CRPocketBookKeyboardWindow(_wm, CRPocketBookKeyboardWindow::Mode::DictionarySearch,
        _missedWord.empty() ? _word : _missedWord, [this](const lString32 &word) {
            translate(word);
            setDirty();
            _wm->update(true);
        }));
}

void CRPbDictionaryView::launchDictBrowser(const char *urlBase) {
    lString32 word=_word;
    if (isArticleListActive()) {
        int selected=_dictMenu->getSelectedItem();
        if (selected>=0 && selected<_dictMenu->getItems().length())
            word=Utf8ToUnicode(static_cast<CRPbDictionaryMenuItem *>(_dictMenu->getItems()[selected])->getWord());
    }
    word.trim();
    if (word.empty()) return;
    lString32 language=main_win ? main_win->getBookLanguage() : lString32();
    std::string url=pbweb::searchURL(urlBase,UnicodeToUtf8(language).c_str(),
        UnicodeToUtf8(crCurrentLang).c_str(),UnicodeToUtf8(word).c_str());
    launchBrowser(Utf8ToUnicode(url.c_str()));
}

void CRPbDictionaryView::closeDictionary()
{
    resetTouch();
    _active = false;
    _parent->activateDictView(false);
    _wm->postCommand(MCMD_CANCEL, 0);
}

void CRPbDictionaryView::togglePanelSize()
{
    auto *reader = CRPocketBookDocView::instance;
    reader->getProps()->setBool(PROP_POCKETBOOK_DICT_EXPANDED, !isExpanded());
    _parent->layoutPanel();
    reader->saveSettings(lString32());
    Update();
}

bool CRPbDictionaryView::onItemSelect()
{
    CRLog::trace("onItemSelect() : %d", _selectedIndex);
    switch(_selectedIndex) {
    case PB_DICT_SELECT:
        selectDictionary();
        return true;
    case PB_DICT_EXIT:
        closeDictionary();
        return true;
    case PB_DICT_ARTICLE_LIST:
        return true;
    case PB_DICT_RESIZE:
        togglePanelSize();
        return true;
    case PB_DICT_DEACTIVATE:
        doDeactivate();
        return true;
    case PB_DICT_SEARCH:
    case PB_DICT_EDIT_MISS:
        searchDictionary();
        return true;
    case PB_DICT_TRY_MISS:
        trySuggestedDictionary();
        return true;
    case PB_DICT_GOOGLE:
        launchDictBrowser(PB_BROWSER_QUERY_GOOGLE);
        return true;
    case PB_DICT_WIKIPEDIA:
        launchDictBrowser(PB_BROWSER_QUERY_WIKIPEDIA);
        return true;
    }
    return false;
}

bool CRPbDictionaryView::onCommand( int command, int params )
{
    CRLog::trace("CRPbDictionaryView::onCommand(%d, %d)", command, params);

    if (command == PB_CMD_SELECT_DICT) {
        onDictionarySelect();
        return true;
    }
    if (isArticleListActive())
        return _dictMenu->onCommand(command, params);

    switch (command) {
    case MCMD_CANCEL:
      closeDictionary();
        return true;
    case MCMD_OK:
        return onItemSelect();
    case PB_CMD_RIGHT:
    case PB_CMD_LEFT: {
        const bool right = command == PB_CMD_RIGHT;
        int current = getCurItem();
        if (_missedWord.empty() && showToolbar()) {
            setCurItem(current + (right ? 1 : -1));
        } else {
            int actions[] = {PB_DICT_SELECT, PB_DICT_RESIZE, PB_DICT_EXIT, PB_DICT_EDIT_MISS, PB_DICT_TRY_MISS};
            int count = 3;
            if (!_missedWord.empty())
                count = hasMissSuggestion() ? 5 : 4;
            else if (canBrowseEntries()) {
                actions[1] = PB_DICT_ARTICLE_LIST;
                actions[2] = PB_DICT_RESIZE;
                actions[3] = PB_DICT_EXIT;
                count = 4;
            }
            const int *found = std::find(actions, actions + count, current);
            int item = found == actions + count ? (right ? 0 : count - 1) :
                (static_cast<int>(found - actions) + count + (right ? 1 : -1)) % count;
            setCurItem(actions[item]);
        }
        return true;
    }
    case PB_CMD_UP:
        command = DCMD_PAGEUP;
        break;
    case PB_CMD_DOWN:
        command = DCMD_PAGEDOWN;
        break;
    default:
        break;
    }
    if (CRViewDialog::onCommand(command, params)) {
        Update();
        return true;
    }
    return false;
}

dictview::Scrollbar CRPbDictionaryView::articleScrollbar()
{
    lvRect client;
    if (!_missedWord.empty() || !getClientRect(client))
        return {};
    LVDocView *article = getDocView();
    return dictview::Scrollbar(client, article->getCurPage(), article->getPageCount(), article->getVisiblePageCount());
}

bool CRPbDictionaryView::onScrollbarTouch(const lvPoint &point, CRGUITouchEventType event)
{
    if (event != CRTOUCH_DOWN && _scrollbarGrabOffset < 0)
        return false;
    const bool entries = isArticleListActive();
    const auto scrollbar = entries ? _dictMenu->scrollbar() : articleScrollbar();
    if (event == CRTOUCH_DOWN) {
        if (!scrollbar.hitArea.isPointInside(point))
            return false;
        _touch.reset();
        const bool onThumb = point.y >= scrollbar.thumb.top && point.y < scrollbar.thumb.bottom;
        _scrollbarGrabOffset = onThumb ? point.y - scrollbar.thumb.top : scrollbar.thumb.height() / 2;
        _scrollbarDragY = point.y;
        if (onThumb)
            return true;
        if (scrollbar.relative) {
            _dictMenu->scrollEntries(point.y >= scrollbar.thumb.bottom);
            return true;
        }
    } else if (scrollbar.hitArea.isEmpty() || event == CRTOUCH_MULTI_TOUCH || event == CRTOUCH_DOUBLE) {
        _scrollbarGrabOffset = -1;
        return true;
    } else if (event != CRTOUCH_MOVE && event != CRTOUCH_UP) {
        return true;
    }

    const int top = point.y - _scrollbarGrabOffset;
    if (event == CRTOUCH_UP)
        _scrollbarGrabOffset = -1;
    if (scrollbar.relative) {
        const int distance = point.y - _scrollbarDragY;
        if (std::abs(distance) >= std::max(16, scrollbar.track.height() / 4)) {
            _scrollbarDragY = point.y;
            _dictMenu->scrollEntries(distance > 0);
        }
        return true;
    }
    const int page = scrollbar.pageAt(top);
    if (entries) {
        if (top != scrollbar.thumb.top)
            _dictMenu->seekRows(page);
        return true;
    }
    LVDocView *article = getDocView();
    if (top != scrollbar.thumb.top && page != article->getCurPage() && article->goToPage(page))
        Update();
    return true;
}

void CRPbDictionaryView::scrollArticle(bool forward)
{
    LVDocView *article = getDocView();
    if (article->getPageCount() <= article->getVisiblePageCount())
        return;
    int page = article->getCurPage();
    if (forward ? page + article->getVisiblePageCount() < article->getPageCount() : page > 0)
        onCommand(forward ? PB_CMD_DOWN : PB_CMD_UP, 0);
}

void CRPbDictionaryView::scrollDictionary(bool forward)
{
    if (isArticleListActive())
        _dictMenu->scrollEntries(forward);
    else
        scrollArticle(forward);
}

bool CRPbDictionaryView::onTouchEvent(int x,int y,CRGUITouchEventType evType)
{
    if (!_active) return false;
    lvPoint point(x, y);
    if (onScrollbarTouch(point, evType)) return true;
    lvRect title,client;
    switch (evType) {
    case CRTOUCH_DOWN:
        _touch.begin(point, _missedWord.empty() && getClientRect(client) && client.isPointInside(point), _rect);
        return true;
    case CRTOUCH_MOVE:
        _touch.move(point);
        return true;
    case CRTOUCH_DOWN_LONG:
    case CRTOUCH_DOUBLE:
    case CRTOUCH_MULTI_TOUCH:
        _touch.cancel();
        return true;
    case CRTOUCH_UP:
        break;
    }
    auto action = _touch.release(point);
    if (action == dictview::TouchAction::NextPage || action == dictview::TouchAction::PreviousPage) {
        scrollDictionary(action == dictview::TouchAction::NextPage);
        return true;
    }
    if (action != dictview::TouchAction::Tap)
        return true;
    if (getTitleRect(title) && title.isPointInside(point)) {
        const dictview::Header header(title, showToolbar(), canBrowseEntries());
        int item = header.hit(x,y);
        if (item >= 0) {
            if (item==PB_DICT_GOOGLE || item==PB_DICT_WIKIPEDIA) {
                launchDictBrowser(item==PB_DICT_GOOGLE ? PB_BROWSER_QUERY_GOOGLE : PB_BROWSER_QUERY_WIKIPEDIA);
            } else if (item == PB_DICT_RESIZE) {
                togglePanelSize();
            } else {
                setCurItem(item);
                onItemSelect();
            }
            return true;
        }
    }
    if (!getClientRect(client)) return true;
    if (!_missedWord.empty()) {
        dictview::MissLayout layout(client, hasMissSuggestion());
        if (layout.suggestion.isPointInside(point))
            trySuggestedDictionary();
        else if (layout.edit.isPointInside(point))
            searchDictionary();
    } else if (isArticleListActive()) {
        _dictMenu->openEntryAt(point);
    } else if (client.isPointInside(lvPoint(x,y))) {
        scrollArticle(y >= client.top+client.height()/2);
    }
    return true;
}

lString8 CRPbDictionaryView::createArticle(const char *word, const char *translation)
{
#ifdef POCKETBOOK_FW6
    return PbDictionary::articleHtml(word, translation, pbUsingStarDict());
#else
    return PbDictionary::articleHtml(word, translation, false);
#endif
}

void CRPbDictionaryView::showArticle(const char *word, const char *translation, int selected,
                                     const lString32 &source)
{
    if (!source.empty() && !openEntriesDictionary(source)) return;
    PbDictionary::ArticleSnapshot article(word,translation);
    _word = Utf8ToUnicode(article.word());
    _pendingArticle = article;
    setTranslation(createArticle(article.word(), article.translation()), true);
    setCurItem(selected);
}

lString32 CRPbDictionaryView::detectDictionaryRedirectFor(const char *translation) {
    if (CRPocketBookDocView::instance->getProps()->getStringDef(PROP_POCKETBOOK_DICT)
            != lString32("Webster's 1913 Dictionary")) return lString32();
    return PbDictionary::redirectFor(translation);
}

#ifdef POCKETBOOK_FW6
CRPbDictionaryView *CRPbDictionaryView::_lookupOwner = nullptr;

void CRPbDictionaryView::scheduleLookup()
{
    // InkView dictionaries share a cursor and must stay on the UI thread.
    _lookupOwner = this;
    SetWeakTimer("DictionaryLookup", lookupTimer, 30);
}

void CRPbDictionaryView::lookupTimer()
{
    auto *view = _lookupOwner;
    if (!view || exiting) return;
    if (isStandByMode || !IsTaskActive() || GetEventHandler() != main_handler ||
        view->_wm->getTopVisibleWindow() != view->_lookupWindow || view->hasCapturedTouch()) {
        SetWeakTimer("DictionaryLookup", lookupTimer, 150);
        return;
    }

    auto &lookup = *view->_lookup;
    view->lookupNextSource();
    if (lookup.next == lookup.order.size()) {
        view->finishCombinedLookup();
        view->Update();
        return;
    }
    view->scheduleLookup();
    // Paint the first definition immediately and replace it once with the complete article.
    if (!lookup.previewShown && !lookup.matches.empty()) {
        view->showCombinedArticle(lookup);
        lookup.previewShown = true;
        view->Update();
    }
}

void CRPbDictionaryView::cancelCombinedLookup()
{
    if (!_lookup) return;
    if (_lookupOwner == this) {
        ClearTimer(lookupTimer);
        _lookupOwner = nullptr;
    }
    const lString32 preferred = _lookup->preferredName;
    _lookup.reset();
    if (!exiting && CRPocketBookDocView::instance)
        openAvailableDictionary(preferred, defaultDictionary());
    _word.clear();
}

bool CRPbDictionaryView::startCombinedLookup(const lString32 &query)
{
    auto order = _sources.order(true, _dictIndex);
    if (order.size() < 2 || _dictIndex < 0 || query.empty()) return false;

    _lookup.reset(new CombinedLookup);
    auto &lookup = *_lookup;
    lookup.query = query;
    lookup.lowerQuery = query;
    lookup.lowerQuery.lowercase();
    lookup.original = UnicodeToUtf8(query);
    lookup.lower = UnicodeToUtf8(lookup.lowerQuery);
    lookup.preferredName = _caption;
    lookup.order = std::move(order);
    PbDictionary::appendHeadword(lookup.html, lookup.original.c_str());

    lookupNextSource();
    if (_lookupWindow) {
        _pendingArticle.clear();
        _translateResult = 0;
        _selectedIndex = PB_DICT_DEACTIVATE;
        if (lookup.matches.empty()) {
            lString8 body;
            body << "<p>" << _("Searching...") << "</p>";
            setTranslation(CRViewDialog::makeFb2Xml(body));
            setDirty();
        } else {
            showCombinedArticle(lookup);
            lookup.previewShown = true;
        }
        scheduleLookup();
    } else {
        while (lookup.next < lookup.order.size())
            lookupNextSource();
        finishCombinedLookup();
    }
    return true;
}

void CRPbDictionaryView::lookupNextSource()
{
    LVPerfScope timing("dictionary.source");
    auto &lookup = *_lookup;
    const int index = lookup.order[lookup.next++];
    if (!openDictionaryIndex(index, true)) return;

    const bool starDict = pbUsingStarDict();
    char *word = nullptr;
    char *translation = nullptr;
    int found = pbLookupWordExact(const_cast<char *>(lookup.original.c_str()), &word, &translation);
    if (!starDict && !found)
        found = pbLookupWord(const_cast<char *>(lookup.lower.c_str()), &word, &translation);
    if (!found || !word || !translation || !*translation) return;
    if (found != 2) {
        lString32 candidate = Utf8ToUnicode(word);
        candidate.lowercase();
        if (candidate != lookup.lowerQuery) return;
    }
    const lString32 dictionaryName = dictview::name(_caption);
    if (!lookup.matches.empty()) lookup.html += "<hr/>";
    lookup.matches.push_back({_caption, PbDictionary::ArticleSnapshot(word, translation)});
    if (lookup.next == 1) lookup.preferredMatched = true;
    PbDictionary::appendDictionaryArticle(lookup.html, lookup.original.c_str(), word, translation,
                                          UnicodeToUtf8(dictionaryName).c_str(), starDict);
}

void CRPbDictionaryView::showCombinedArticle(const CombinedLookup &lookup)
{
    const std::string html = lookup.html + "</body></html>";
    setTranslation(lString8(html.c_str()), true);
    setDirty();
}

void CRPbDictionaryView::finishCombinedLookup()
{
    auto lookup = std::move(_lookup);
    if (_lookupOwner == this)
        _lookupOwner = nullptr;
    openAvailableDictionary(lookup->preferredName, defaultDictionary());

    // A sole preferred match keeps the primary dictionary's redirects and nearby entries.
    const bool primaryOnly = lookup->matches.size() == 1 && lookup->preferredMatched;
    const int page = lookup->previewShown ? getDocView()->getCurPage() : 0;
    if (lookup->matches.empty() || primaryOnly) {
        translatePrimary(lookup->query);
    } else {
        if (!lookup->previewShown || lookup->matches.size() > 1)
            showCombinedArticle(*lookup);
        _pendingArticle.clear();
        _translateResult = 2;
        _selectedIndex = PB_DICT_DEACTIVATE;
        _dictionaryMatches = std::move(lookup->matches);
        setDirty();
    }
    if (page > 0 && !isArticleListActive() && _missedWord.empty())
        getDocView()->goToPage(page);
}
#endif

void CRPbDictionaryView::translate(const lString32 &w)
{
#ifdef POCKETBOOK_FW6
    if (_lookup && w == _lookup->query) return;
    cancelCombinedLookup();
#endif
    getDocView()->setFontSize(pbCrFontSize);

    // The cached dialog can gain an enabled source after an installation.
    if (_dictIndex < 0) {
        loadDictionaries();
        openLookupDictionary();
        if (_dictIndex >= 0) _word.clear();
    }

    if (w == _word) {
        CRLog::trace("CRPbDictionaryView::translate() - the same word");
        return;
    }
    restoreDictionaryAfterEntries();
    _word = w;
    _missedWord.clear();
    _suggestedDictionary.clear();
    _dictionaryMatches.clear();
#ifdef POCKETBOOK_FW6
    _downloadSuggestion = nullptr;
    if (startCombinedLookup(w)) return;
#endif
    translatePrimary(w);
}

void CRPbDictionaryView::translatePrimary(const lString32 &w)
{
    lString8 body;
    lString32 s16 = w;
    PbDictionary::RedirectChain redirects;

    CRLog::trace("CRPbDictionaryView::translate() start, _dictIndex = %d", _dictIndex);
    if (_dictIndex >= 0) {
      for (;;) {
        redirects.add(s16);
        _word = s16;
        lString8 what = UnicodeToUtf8( s16 );
        char *word = NULL, *translation = NULL;

#ifdef POCKETBOOK_FW6
        if (pbUsingStarDict()) {
            std::vector<stardict::Suggestion> suggestions;
            _translateResult = pbLookupStarDict(what.c_str(), &word, &translation, suggestions, maxWordSuggestions);
            if (!_translateResult) {
                if (_dictMenu->showSuggestions(suggestions)) showWordSuggestions();
                else showMiss(w);
                return;
            }
        } else
#endif
        _translateResult = pbLookupWordExact(const_cast<char *>(what.c_str()), &word, &translation);

        if( _translateResult == 0 ) {
            word = NULL;
            translation = NULL;

            CRLog::trace("CRPbDictionaryView::translate() LookupWord");
            _translateResult = pbLookupWord((char *)what.c_str(), &word, &translation);
            CRLog::trace("pbLookupWord(%s) returned %d", what.c_str(), _translateResult);
        }

        if (!_translateResult || (_translateResult == 1 && word && !dictview::relevantSuggestion(s16, Utf8ToUnicode(word)))) {
            s16.lowercase();
            what = UnicodeToUtf8(s16);
            word = NULL;
            translation = NULL;

            CRLog::trace("CRPbDictionaryView::translate() LookupWord - lowercase");
            _translateResult = pbLookupWord((char *)what.c_str(), &word, &translation);
            CRLog::trace("pbLookupWord(%s) returned %d", what.c_str(), _translateResult);
        }

        if (!word || (_translateResult == 1 && !dictview::relevantSuggestion(s16, Utf8ToUnicode(word))))
            _translateResult = 0;
        if (_translateResult != 0) {

            // Check if it's a translation redirection
            lString32 redirect = detectDictionaryRedirectFor(translation);
            if (redirects.canFollow(redirect)) {
                s16 = redirect;
                continue;
            }

            if (_translateResult == 1) {
                if (_dictMenu->showSuggestions(s16, word, translation)) showWordSuggestions();
                else showMiss(w);
                return;
            }
            _pendingArticle.set(word, translation);
            _selectedIndex = PB_DICT_DEACTIVATE;
            setTranslation(createArticle(word, translation), true);
            setDirty();
            return;
        } else {
            showMiss(w);
            return;
        }
      }
    } else if (_dictCount <= 0) {
        if (!w.empty()) {
            showMiss(w);
            if (hasMissSuggestion()) return;
        }
        body << "<p>" << _("No dictionaries installed.") << "</p><p>"
             << _("Tap the dictionary name above, then Get dictionaries. Downloads are free and work offline.") << "</p>";
    } else if (_sources.order(true).empty()) {
        _translateResult = 0;
        _pendingArticle.clear();
        body << _("No dictionary sources enabled.");
    } else {
        body << TR("@Dic_error");
    }
    setDirty();
    _selectedIndex = PB_DICT_DEACTIVATE;
    setTranslation(CRViewDialog::makeFb2Xml( body ));
    CRLog::trace("CRPbDictionaryView::translate() end");
}

void CRPbDictionaryView::setTranslation(lString8 translation, bool html)
{
    resetTouch();
    _dictionaryMatches.clear();
    _missedWord.clear();
    _suggestedDictionary.clear();
#ifdef POCKETBOOK_FW6
    _downloadSuggestion = nullptr;
#endif
    if (_selectedIndex == PB_DICT_TRY_MISS || _selectedIndex == PB_DICT_EDIT_MISS)
        _selectedIndex = PB_DICT_DEACTIVATE;
    _stream = LVCreateStringStream( translation );
    getDocView()->LoadDocument(_stream, html ? U"dictionary.html" : U"dictionary.fb2");
}

void CRPbDictionaryView::reconfigure( int flags )
{
    CRViewDialog::reconfigure(flags);
    _dictMenu->reconfigure(flags);
}

void CRPbDictionaryView::doActivate()
{
    _active = true;
    setCurItem(getCurItem());
}

void CRPbDictionaryView::doDeactivate()
{
    resetTouch();
    setDirty();
    _parent->activateDictView(_active = false);
}

int CRPbDictionaryView::getDesiredHeight()
{
    const lvRect screenRect = _wm->getScreen()->getRect();
    if (isExpanded())
        return screenRect.height() * 7 / 10;
    int dh = (_wm->getScreenOrientation() & 0x1) ? 200 : 300;

    CRWindowSkinRef skin = getSkin();
    if (skin.isNull())
        return dh;
    lvRect skinRect;
    skin->getRect(skinRect, screenRect);
    int sh = (screenRect.height() >> 1) - PB_LINE_HEIGHT;
    if (skinRect.height() <= 0)
        return dh;
    if (skinRect.height() > sh)
        return sh;
    return skinRect.height();
}

lString32 CRPbDictionaryMenuItem::createItemValue(const char * translation)
{
    return dictview::entrySummary(PbDictionary::preview(translation));
}

CRPbDictionaryMenuItem::CRPbDictionaryMenuItem(CRMenu * menu, int id, const char *word, const char *translation,
                                               const char *match, const lString32 &source)
    : CRMenuItem(menu, id, lString32::empty_str, LVImageSourceRef(), LVFontRef() ), _word( word ),
      _translation(translation), _source(source)
{
    _word16 = Utf8ToUnicode(match ? match : word);
    _translation16 = createItemValue(_translation.c_str());
}

void CRPbDictionaryMenuItem::Draw(LVDrawBuf &buf,lvRect &rc,CRRectSkinRef skin,CRRectSkinRef,bool selected)
{
    _itemDirty = false;
    dictview::entry(buf,skin,rc,_word16,_translation16,selected);
}


CRPbDictionaryMenu::CRPbDictionaryMenu(CRGUIWindowManager * wm, CRPbDictionaryView *parent)
    : CRMenu(wm, NULL, 0, lString32::empty_str, LVImageSourceRef(), LVFontRef(), LVFontRef() ), _parent(parent),
      _entryPages(pbLookupNext, pbLookupPrevious)
{
    _fullscreen = false;
    setSkinName(lString32("#dict-list"));
}

void CRPbDictionaryMenu::draw()
{
    LVDrawBuf &buf = *_wm->getScreen()->getCanvas();
    lvRect client;
    if (!getClientRect(client)) return;
    if (_pageUpdate) buf.FillRect(client,0xffffff);
    _parent->drawTitleBar();
    dictview::Entries layout(client);
    const auto bar = scrollbar();
    CRMenuSkinRef skin = getSkin();
    for (int i = _topItem; i < getLastOnPage() && i - _topItem < layout.count; ++i) {
        if (!_pageUpdate && !_items[i]->isItemDirty()) continue;
        lvRect row = layout.row(i - _topItem);
        if (!bar.hitArea.isEmpty())
            row.right = bar.hitArea.left;
        const auto *item = static_cast<CRPbDictionaryMenuItem *>(_items[i]);
        if (!item->source().empty() && (i == _topItem ||
            item->source() != static_cast<CRPbDictionaryMenuItem *>(_items[i - 1])->source())) {
            lvRect heading = row;
            heading.bottom = heading.top + row.height() / 3;
            dictview::entryGroup(buf, skin->getItemSkin(), heading, dictview::name(item->source()));
            row.top = heading.bottom;
        }
        _items[i]->Draw(buf,row,skin->getItemSkin(),skin->getValueSkin(),i==_selectedItem);
    }
    bar.draw(buf);
    _pageUpdate = false; _dirty = false;
}

void CRPbDictionaryMenu::showPage(bool selectLast)
{
    _items.clear();
    for (const auto &entry : _entryPages.entries())
        addItem(new CRPbDictionaryMenuItem(this, _items.length(), entry.word(), entry.translation()));
    _topItem = 0;
    _selectedItem = selectLast ? _items.length() - 1 : 0;
    invalidateMenu();
}

bool CRPbDictionaryMenu::showStaticRows()
{
    _pagedFromCursor = false;
    _topItem = _selectedItem = 0;
    invalidateMenu();
    return !_items.empty();
}

#ifdef POCKETBOOK_FW6
bool CRPbDictionaryMenu::showSuggestions(const std::vector<stardict::Suggestion> &suggestions)
{
    _items.clear();
    for (const auto &entry : suggestions)
        addItem(new CRPbDictionaryMenuItem(this, _items.length(), entry.word.c_str(),
                                          entry.definition.c_str(), entry.match.c_str()));
    return showStaticRows();
}
#endif

bool CRPbDictionaryMenu::showSuggestions(const lString32 &query, const char *word, const char *translation)
{
    _items.clear();
    lString32 prefix = query;
    prefix.lowercase();
    std::vector<lString32> seen;
    for (unsigned scanned = 0; word && scanned < 64; ++scanned) {
        lString32 key = Utf8ToUnicode(word);
        key.lowercase();
        if (prefix.empty() || !key.startsWith(prefix)) break;
        if (std::find(seen.begin(), seen.end(), key) == seen.end()) {
            seen.push_back(key);
            addItem(new CRPbDictionaryMenuItem(this, _items.length(), word, translation));
        }
        char *nextWord = nullptr, *nextTranslation = nullptr;
        if (static_cast<unsigned>(_items.length()) >= maxWordSuggestions || !pbLookupNext(&nextWord, &nextTranslation))
            break;
        word = nextWord;
        translation = nextTranslation;
    }
    return showStaticRows();
}

static bool positionDictionaryEntry(const char *entryWord)
{
    char *query = const_cast<char *>(entryWord);
    char *word = nullptr, *translation = nullptr;
    return (pbLookupWordExact(query, &word, &translation) || pbLookupWord(query, &word, &translation))
        && word && !strcmp(word, entryWord);
}

void CRPbDictionaryMenu::addEntryGroup(const lString32 &name, const PbDictionary::ArticleSnapshot &match)
{
    constexpr int neighborsPerSide = 3;
    auto append = [&](const PbDictionary::ArticleSnapshot &article) {
        addItem(new CRPbDictionaryMenuItem(this, _items.length(), article.word(), article.translation(),
                                           nullptr, name));
    };
    auto nearby = [&](int (*step)(char **, char **)) {
        std::vector<PbDictionary::ArticleSnapshot> entries;
        if (positionDictionaryEntry(match.word())) {
            for (int i = 0; i < neighborsPerSide; ++i) {
                char *word = nullptr, *translation = nullptr;
                if (!step(&word, &translation) || !word || !*word) break;
                entries.emplace_back(word, translation);
            }
        }
        return entries;
    };

    const auto previous = nearby(pbLookupPrevious);
    for (auto entry = previous.rbegin(); entry != previous.rend(); ++entry)
        append(*entry);
    append(match);
    for (const auto &entry : nearby(pbLookupNext))
        append(entry);
}

bool CRPbDictionaryMenu::newPage(const char *firstWord, const char *firstTranslation)
{
    // These arguments may belong to a row or to a backend cursor buffer.
    PbDictionary::ArticleSnapshot first(firstWord, firstTranslation);
    if (!first.word()[0]) return false;
    _pagedFromCursor = true;
    _entryPages.start(first, _pageItems, positionDictionaryEntry(first.word()));
    showPage(false);
    return true;
}

bool CRPbDictionaryMenu::hasPreviousPage() const
{
    return !_pagedFromCursor ? _topItem > 0 : _entryPages.hasPreviousPage();
}

bool CRPbDictionaryMenu::hasNextPage() const
{
    return !_pagedFromCursor ? _topItem + _pageItems < _items.length() : _entryPages.hasNextPage();
}

dictview::Scrollbar CRPbDictionaryMenu::scrollbar()
{
    lvRect client;
    if (!getEntriesRect(client)) return {};
    if (!_pagedFromCursor)
        return dictview::Scrollbar(client, _topItem, _items.length(), _pageItems);
    return dictview::Scrollbar(client, hasPreviousPage(), hasNextPage());
}

void CRPbDictionaryMenu::seekRows(int top, bool selectLast)
{
    if (top == _topItem) return;
    _topItem = top;
    _selectedItem = selectLast ? getLastOnPage() - 1 : _topItem;
    invalidateMenu();
    _parent->Update();
}

void CRPbDictionaryMenu::scrollEntries(bool forward)
{
    if (forward ? !hasNextPage() : !hasPreviousPage())
        return;
    if (!_pagedFromCursor) {
        seekRows(_topItem + (forward ? _pageItems : -_pageItems), !forward);
        return;
    }
    const bool changed = forward ? _entryPages.nextPage(_pageItems) : _entryPages.previousPage(_pageItems);
    if (changed)
        showPage(!forward);
    _parent->Update();
}

void CRPbDictionaryMenu::openEntryAt(const lvPoint &point)
{
    lvRect client;
    if (!getEntriesRect(client)) return;
    int row = dictview::Entries(client).hit(point.x, point.y, getLastOnPage() - _topItem);
    if (row >= 0) {
        setCurItem(_topItem + row);
        onCommand(MCMD_OK);
    }
}

void CRPbDictionaryMenu::setCurItem(int nItem)
{
    int lastOnPage = getLastOnPage();
    if (lastOnPage <= _topItem) return;
    if (nItem < _topItem || nItem >= lastOnPage) {
        scrollEntries(nItem >= lastOnPage);
        return;
    }
    _items[_selectedItem]->onLeave();
    _items[_selectedItem = nItem]->onEnter();
    _parent->Update();
}

bool CRPbDictionaryMenu::onCommand(int command,int params)
{
    int target = PB_DICT_DEACTIVATE;
    switch (command) {
    case MCMD_CANCEL:
        _parent->closeDictionary(); return true;
    case MCMD_OK:
    case PB_CMD_RIGHT:
        break;
    case PB_CMD_LEFT:
        if (_parent->showToolbar()) target = PB_DICT_WIKIPEDIA;
        break;
    case DCMD_PAGEUP:
    case DCMD_PAGEDOWN:
        scrollEntries(command == DCMD_PAGEDOWN);
        return true;
    case PB_CMD_UP:
        if (params > 0) scrollEntries(false);
        else setCurItem(_selectedItem-1);
        return true;
    case PB_CMD_DOWN:
        if (params > 0) scrollEntries(true);
        else setCurItem(_selectedItem+1);
        return true;
    default:
        return false;
    }
    if (_selectedItem >= 0 && _selectedItem < _items.length()) {
        CRPbDictionaryMenuItem *item = static_cast<CRPbDictionaryMenuItem *>(_items[_selectedItem]);
        _parent->showArticle(item->getWord(), item->getTranslation(), target, item->source());
    }
    return true;
}

void CRPbDictionaryMenu::reconfigure( int flags )
{
    int pageitems = _pageItems;
    CRMenu::reconfigure(flags);
    lvRect client;
    if (getClientRect(client)) _pageItems = dictview::Entries(client).count;
    if (_items.length() == 0) return;
    if (!_pagedFromCursor) {
        _selectedItem = std::max(0, std::min(_selectedItem, _items.length() - 1));
        _topItem = _selectedItem / _pageItems * _pageItems;
        invalidateMenu();
        return;
    }
    if (_pageItems != pageitems) {
        CRPbDictionaryMenuItem *item = static_cast<CRPbDictionaryMenuItem *>(_items[0]);
        if (_parent->isArticleListActive())
            // reload menu contents
            newPage(item->getWord(), item->getTranslation());
        else
            _parent->scheduleDictListUpdate(item->getWord(), item->getTranslation());
    }
}

CRPbDictionaryDialog::CRPbDictionaryDialog( CRGUIWindowManager * wm, CRViewDialog * docwin, lString8 css )
    : CRGUIWindowBase( wm ), _docwin(docwin), _docview(docwin->getDocView()), _docDirty(true), _curPage(0),
    _lastWordX(0), _lastWordY(0)
{
    _wordSelector = NULL;
    _fullscreen = true;
    CRGUIAcceleratorTableRef acc = _wm->getAccTables().get("dict");
    if ( acc.isNull() )
        acc = _wm->getAccTables().get("dialog");
    _dictView = new CRPbDictionaryView(wm, this);
    if (!css.empty())
        _dictView->getDocView()->setStyleSheet(css);
    int fs = _docview->getDocProps()->getIntDef( PROP_FONT_SIZE, 22 );
    _dictView->getDocView()->setFontSize(fs);
    setAccelerators(dictview::withPageKeys(acc, CRPocketBookDocView::instance->getAccelerators()));
    CRPropRef props = CRPocketBookDocView::instance->getProps();
    _autoTranslate = props->getBoolDef(PROP_POCKETBOOK_DICT_AUTO_TRANSLATE, true);
    _wordTranslated = _dictViewActive = false;
}

void CRPbDictionaryDialog::startWordSelection()
{
    if (isWordSelection())
        endWordSelection();
    _wordSelector = new LVPageWordSelector(_docview);
    int curPage = _docview->getCurPage();
    CRLog::trace("CRPbDictionaryDialog::startWordSelection(), _curPage = %d, _lastWordX=%d, _lastWordY=%d",
                 _curPage, _lastWordX, _lastWordY);
    if (_curPage != curPage) {
        _curPage = curPage;
        _lastWordY = _docview->GetPos();
        _lastWordX = 0;
        _selText.clear();
    }
    _wordSelector->selectWord(_lastWordX, _lastWordY);
    onWordSelection();
}

void CRPbDictionaryDialog::startWordSelection(lvPoint &pt)
{
    if (isWordSelection())
        endWordSelection();
    _wordSelector = new LVPageWordSelector(_docview);
    _curPage = _docview->getCurPage();
    _selText.clear();
    _lastWordY = pt.y;
    _lastWordX = pt.x;
    _wordSelector->selectWord(_lastWordX, _lastWordY);
    onWordSelection();
}

void CRPbDictionaryDialog::endWordSelection()
{
    if (isWordSelection()) {
        delete _wordSelector;
        _wordSelector = NULL;
        _docview->clearSelection();
        _dictView->clearSelection();
    }
}

void CRPbDictionaryDialog::layoutPanel(bool restoreWord)
{
    const lvRect screen = _wm->getScreen()->getRect();
    lvRect panel(screen);
    const int desired = _dictView->getDesiredHeight();
    panel.top = panel.bottom - desired;
    auto *selected = _wordSelector ? _wordSelector->getSelectedWord() : nullptr;
    if (selected) {
        const auto &selectedWord = selected->getWord();
        const auto start = selectedWord.getStartXPointer();
        const ldomXPointer end(selectedWord.getNode(), selectedWord.getEnd() - 1);
        _docview->setCursorPos(start);
        lvRect word;
        if (_docview->getCursorRect(word, restoreWord)) {
            lvRect last;
            if (_docview->getCursorRect(end, last)) {
                word.top = std::min(word.top, last.top);
                word.bottom = std::max(word.bottom, last.bottom);
            }
            if (restoreWord) {
                delete _wordSelector;
                _wordSelector = new LVPageWordSelector(_docview);
                _wordSelector->selectWord(start);
                if (auto *word = _wordSelector->getSelectedWord()) {
                    const auto middle = word->getMark().getMiddlePoint();
                    _lastWordX = middle.x;
                    _lastWordY = middle.y;
                }
                _curPage = _docview->getCurPage();
            }
            const int above = word.top - screen.top;
            const int below = screen.bottom - word.bottom;
            constexpr int gap = 12;
            if (above > below) {
                panel.top = screen.top;
                panel.bottom = panel.top + std::min(desired, above - gap);
            } else {
                panel.bottom = screen.bottom;
                panel.top = panel.bottom - std::min(desired, below - gap);
            }
        }
    }
    if (panel != _dictView->getRect() || restoreWord) {
        _dictView->setRect(panel);
        _dictView->reconfigure(0);
        setDocDirty();
    }
}

void CRPbDictionaryDialog::onWordSelection(bool translate)
{
    CRLog::trace("CRPbDictionaryDialog::onWordSelection()");
    ldomWordEx * word = _wordSelector->getSelectedWord();
    if (!word) {
        pbGlobals->killTranslateTimer();
        _dictView->noTranslation();
        _wordTranslated = false;
        return;
    }
    layoutPanel();
    lvPoint middle = word->getMark().getMiddlePoint();
    _lastWordX = middle.x;
    _lastWordY = middle.y;
    bool firstTime = _selText.empty();
    const lString32 selected = word->getText();
#ifdef POCKETBOOK_FW6
    if (selected != _selText)
        _dictView->cancelCombinedLookup();
#endif
    _selText = selected;
    CRLog::trace("_selText = %s", UnicodeToUtf8( _selText).c_str());
    if (!translate) {
        pbGlobals->killTranslateTimer();
        setDocDirty();
        Update();
    } else if (_autoTranslate) {
        if (!firstTime) {
            setDocDirty();
            Update();
            pbGlobals->startTranslateTimer();
        } else
            _wm->onCommand(PB_CMD_TRANSLATE, 0);
    } else {
        if (_wordTranslated || firstTime) {
            if (_prompt.empty()) {
                int key = 0;
                int keyFlags = 0;
                lString32 prompt_msg = lString32(_("Press $1 to translate"));
                if (!_acceleratorTable.isNull() && _acceleratorTable->findCommandKey(MCMD_OK, 0, key, keyFlags))
                    prompt_msg.replaceParam(1, lString32(getKeyName(key, keyFlags)));
                else
                    prompt_msg.replaceParam(1, lString32::empty_str);
                lString8 body;
                body << "<p>" << UnicodeToUtf8(prompt_msg) << "</p>";
                _prompt = CRViewDialog::makeFb2Xml(body);
            }
            _dictView->setTranslation(_prompt);
            _wordTranslated = false;
        }
        setDocDirty();
        Update();
    }
}

bool CRPbDictionaryDialog::onCommand( int command, int params )
{
    MoveDirection dir = DIR_ANY;
    int curPage;
    bool ret;

    CRLog::trace("CRPbDictionaryDialog::onCommand(%d,%d) _dictActive=%d", command, params, _dictViewActive);
    if (_dictViewActive || command == PB_CMD_SELECT_DICT)
        return _dictView->onCommand(command, params);

    if (params == 0)
        params = 1;

    switch ( command ) {
    case DCMD_PAGEUP:
    case DCMD_PAGEDOWN:
        curPage = _docview->getCurPage();
        ret = _docview->doCommand((LVDocCmd)command, params);
        if (curPage != _docview->getCurPage()) {
            setDocDirty();
            startWordSelection();
        }
        return ret;
    case MCMD_OK:
        if (!_autoTranslate && !_wordTranslated) {
            _wm->postCommand(PB_CMD_TRANSLATE, 0);
            return true;
        }
        _dictViewActive = true;
        _docview->clearSelection();
        setDocDirty();
        _dictView->doActivate();
        return true;
    case MCMD_CANCEL:
        _docview->clearSelection();
        _wm->closeWindow( this );
        return true;
    case PB_CMD_LEFT:
        dir = DIR_LEFT;
        break;
    case PB_CMD_RIGHT:
        dir = DIR_RIGHT;
        break;
    case PB_CMD_UP:
        dir = DIR_UP;
        break;
    case PB_CMD_DOWN:
        dir = DIR_DOWN;
        break;
    case PB_CMD_TRANSLATE:
        pbGlobals->killTranslateTimer();
        _dictView->translate(_selText);
        _wordTranslated = true;
        Update();
        return true;
    default:
        return false;
    }
    CRLog::trace("Before move");
    _wordSelector->moveBy(dir, 1);
    onWordSelection();
    CRLog::trace("After move");
    return true;
}

void CRPbDictionaryDialog::draw()
{
    if (_layoutAfterRotation) {
        _layoutAfterRotation = false;
        layoutPanel(true);
    }
    if (_docDirty) {
        LVDocImageRef page = _docview->getPageImage(0);
        LVDrawBuf & canvas = *_wm->getScreen()->getCanvas();
        lvRect saveClip;
        canvas.GetClipRect(&saveClip);
        LVDrawBuf * buf = page->getDrawBuf();
        lvRect docRc = getRect();
        lvRect dictRc = _dictView->getRect();
        if (dictRc.top > 0)
            docRc.bottom = dictRc.top;
        else
            docRc.top = dictRc.bottom;
        canvas.SetClipRect(&docRc);
        _wm->getScreen()->draw( buf );
        canvas.SetClipRect(&saveClip);
        _docDirty = false;
    }
    if (_dictView->isDirty())
        _dictView->draw();
}

void CRPbDictionaryDialog::Update()
{
    setDirty();
    _wm->update(false);
}

class CRPbIniFile
{
private:
    LVHashTable<lString8, CRPropRef> m_sections;
public:
    CRPbIniFile() : m_sections(8)
    {
    }

    virtual ~CRPbIniFile()
    {
    }

    virtual lString32 getStringDef( const char * sectionName, const char * propName,
                                   const char * defValue = NULL )
    {
        const lString8 name(sectionName);
        CRPropRef section = m_sections.get(name);

        if (section.isNull())
            return lString32( defValue );
        return section->getStringDef( propName, defValue );
    }

    virtual bool loadFromFile( const char * iniFile )
    {
        LVStreamRef stream = LVOpenFileStream( iniFile, LVOM_READ );
        if ( stream.isNull() ) {
            CRLog::error( "cannot open ini file %s", iniFile );
            return false;
        }
        return loadFromStream( stream.get() );
    }

    virtual bool loadFromStream( LVStream * stream )
    {
        lString8 line;
        lString8 section;
        bool eof = false;
        CRPropRef props;
        do {
            eof = !readIniLine(stream, line);
            if ( eof || (!line.empty() && line[0]=='[') ) {
                // eof or [section] found
                // save old section
                if ( !section.empty() ) {
                    m_sections.set( section, props );
                    section.clear();
                }
                // begin new section
                if ( !eof ) {
                    int endbracket = line.pos( cs8("]") );
                    if ( endbracket<=0 )
                        endbracket = line.length();
                    if ( endbracket >= 2 )
                        section = line.substr( 1, endbracket - 1 );
                    else
                        section.clear(); // wrong sectino
                    if ( !section.empty())
                        props = LVCreatePropsContainer();
                }
            } else if ( !section.empty() ) {
                // read definition
                lString8 name;
                lString8 value;
                if ( splitLine( line, cs8("="), name, value ) )  {
                    props->setString( name.c_str(), Utf8ToUnicode(value) );
                } else if ( !line.empty() )
                    CRLog::error("Invalid property in line %s", line.c_str() );

            }
        } while ( !eof );
        return true;
    }
protected:
    bool readIniLine( LVStream *stream, lString8 & dst )
    {
        lString8 line;
        bool flgComment = false;
        bool crSeen = false;
        for ( ; ; ) {
            int ch = stream->ReadByte();
            if ( ch<0 )
                break;
            if ( ch=='#' && line.empty() )
                flgComment = true;
            if ( ch =='\r' ) {
                crSeen = true;
            } else if ( ch=='\n' || crSeen ) {
                if ( flgComment ) {
                    flgComment = false;
                    line.clear();
                    if ( ch!= '\n')
                        line << ch;
                } else {
                    if ( ch!='\n' )
                        stream->SetPos( stream->GetPos()-1 );
                    if ( !line.empty() ) {
                        dst = line;
                        return true;
                    }
                }
                crSeen = false;
            } else {
                line << ch;
            }
        }
        return false;
    }

    bool splitLine( lString8 line, const lString8 & delimiter, lString8 & key, lString8 & value )
    {
        if ( !line.empty() ) {
            int n = line.pos(delimiter);
            value.clear();
            key = line;
            if ( n>0 && n <line.length()-1 ) {
                value = line.substr( n+1, line.length() - n - 1 );
                key = line.substr( 0, n );
                key.trim();
                value.trim();
                return key.length()!=0 && value.length()!=0;
            }
        }
        return false;
    }
};

static void loadPocketBookKeyMaps(CRGUIWindowManager & winman)
{
    CRGUIAcceleratorTable pbTable;
    int commandId, commandParam;

    char *keypress[32], *keypresslong[32];
    #ifdef POCKETBOOK_PRO_FW5
    /**
     * (const char**) is added so that the code will build with the 5.12 inkview.sh
     */
    GetKeyMapping((const char**)keypress, (const char**)keypresslong);
    #else
    GetKeyMapping(keypress, keypresslong);
    #endif

    for (int i = 0; i < 32; i++) {
        if (keypress[i]) {
            CRPocketBookWindowManager::instance->getPocketBookCommand(keypress[i], commandId, commandParam);
            CRLog::trace("keypress[%d] = %s, cmd = %d, param=%d", i, keypress[i], commandId, commandParam);
            if (commandId != -1)
                pbTable.add(i, 0, commandId, commandParam);
        }
        if (keypresslong[i]) {
            CRPocketBookWindowManager::instance->getPocketBookCommand(keypresslong[i], commandId, commandParam);
            CRLog::trace("keypresslong[%d] = %s, cmd = %d, param=%d", i, keypresslong[i], commandId, commandParam);
            if (commandId != -1)
                pbTable.add(i, 1, commandId, commandParam);
        }
    }
    CRGUIAcceleratorTableRef mainTable = winman.getAccTables().get("main");
    if (!mainTable.isNull()) {
        CRLog::trace("main accelerator table is not null");
        mainTable->addAll(pbTable);
    }
}

void toggleInvertDisplay() {

    CRPropRef props = CRPocketBookDocView::instance->getProps();
    int currentMode = props->getIntDef(PROP_DISPLAY_INVERSE, 0);

    currentMode = currentMode==1?0:1;
    CRLog::trace("toggleInvertDisplay(): %d", currentMode);

    props->setInt(PROP_DISPLAY_INVERSE, currentMode);
    CRPocketBookDocView::instance->saveSettings(lString32());
    CRPocketBookDocView::instance->applySettings();

    lUInt32 back = main_win->getDocView()->getBackgroundColor();
    lUInt32 text = main_win->getDocView()->getTextColor();
    // lUInt32 stat = props->getColorDef(PROP_STATUS_FONT_COLOR, text);

    main_win->getDocView()->setBackgroundColor(text);
    main_win->getDocView()->setTextColor(back);
    main_win->getDocView()->setStatusColor(back);

    CRPocketBookWindowManager::instance->update(true);
}

#if defined(POCKETBOOK_PRO) && !defined(POCKETBOOK_PRO_PRO2)

bool systemPanelShown() {
    return GetPanelType()!=PANEL_DISABLED;
}
void hideSystemPanel(bool screenUpdate) {
    if( systemPanelShown() ) {
        CRLog::trace("hideSystemPanel(): PANEL_DISABLED");
        SetPanelType(PANEL_DISABLED);
        if( screenUpdate )
            CRPocketBookWindowManager::instance->update(true);
    }
}
void showSystemPanel(bool screenUpdate) {
    if( !systemPanelShown() ) {
        CRLog::trace("showSystemPanel(): PANEL_ENABLED");
        SetPanelType(PANEL_ENABLED);
        DrawPanel(NULL, "", "", 0);
        if( screenUpdate )
            PartialUpdate(0, 0, ScreenWidth(), ScreenHeight());
    }
}
void toggleSystemPanel(bool screenUpdate) {
    if( systemPanelShown() )
        hideSystemPanel(screenUpdate);
    else
        showSystemPanel(screenUpdate);
}
void toggleSystemPanel() {
    toggleSystemPanel(true);
}

#endif

void toggleStatusLine() {
    CRPropRef props = CRPocketBookDocView::instance->getProps();
    int currentMode = props->getIntDef(PROP_STATUS_LINE, 0);

    currentMode = currentMode==2?0:2;
    CRLog::trace("toggleStatusBar(): %d", currentMode);

    props->setInt(PROP_STATUS_LINE, currentMode);
    CRPocketBookDocView::instance->saveSettings(lString32());
    CRPocketBookDocView::instance->applySettings();

    main_win->getDocView()->setStatusMode(
        currentMode,
        props->getBoolDef(PROP_SHOW_TIME, false),
        props->getBoolDef(PROP_SHOW_TITLE, true),
        props->getBoolDef(PROP_SHOW_BATTERY, true),
        props->getBoolDef(PROP_STATUS_CHAPTER_MARKS, true),
        props->getBoolDef(PROP_SHOW_POS_PERCENT, false),
        props->getBoolDef(PROP_SHOW_PAGE_NUMBER, true),
        props->getBoolDef(PROP_SHOW_PAGE_COUNT, true),
        props->getBoolDef(PROP_SHOW_CHAPTER_PAGES_REMAIN, false)
        );

    CRPocketBookWindowManager::instance->update(true);
}

#ifndef POCKETBOOK_PRO
extern unsigned long long hwconfig;
#define HWC_KEYBOARD     ((int)((hwconfig >> 12) & 31))
#define HWC_GSENSOR      ((int)((hwconfig >> 20) & 15))
#define HWC_DISPLAY      ((int)((hwconfig >> 4) & 15))
#define HWC_HAS_GSENSOR (HWC_GSENSOR != 0)
#endif

int getPB_keyboardType()
{
    return HWC_KEYBOARD;
}

int getPB_screenType()
{
    return HWC_DISPLAY;
}

bool isGSensorSupported()
{
    return HWC_HAS_GSENSOR;
}

bool isFrontLightSupported() {
    return access( PB_FRONT_LIGHT_BIN, F_OK ) != -1;
}

#ifdef POCKETBOOK_PRO
bool isNetworkSupported() {
    return access( PB_NETWORK_BIN, F_OK ) != -1;
}

bool isAutoConnectSupported() {
    return access( PB_AUTO_CONNECT_BIN, F_OK ) != -1;
}

bool isTaskManagerSupported() {
    return MultitaskingSupported();
}
#endif

bool isBrowserSupported() {
    return access( PB_BROWSER_BINARY, F_OK ) != -1;
}

#ifdef POCKETBOOK_PRO_FW5
bool isBrowserScriptSupported() {
    return access( PB_BROWSER_EXEC_SCRIPT, F_OK ) != -1 && access( PB_BROWSER_SCRIPT, F_OK ) != -1;
}
#endif

lString32 lastClock;
void startStatusUpdateThread(int ms);
void statusUpdateThread() {
    lString32 currentClock = main_win->getDocView()->getTimeString();
    int ms = 1000;
    if( currentClock != lastClock ) {

        CRPocketBookWindowManager::instance->postCommand(DCMD_REFRESH_PAGE, 0);
        main_win->getDocView()->requestRender();
        main_win->getDocView()->checkRender();

        bool save = forcePartialUpdates;
        forcePartialUpdates = true;
        CRPocketBookWindowManager::instance->update(true);
        forcePartialUpdates = save;

        lastClock = currentClock;
        ms = 60000;
    }
    startStatusUpdateThread(ms);
}
void startStatusUpdateThread(int ms) {
    SetWeakTimer(const_cast<char *>("statusUpdateThread"), statusUpdateThread, ms);
}
void stopSatusUpdateThread() {
    ClearTimer(statusUpdateThread);
}

void pbLaunchWaitBinary(const char *binary, const char *param1, const char *param2, const char *param3) {
    pid_t cpid;
    pid_t child_pid;
    cpid = fork();

    switch (cpid) {
        case -1:
            CRLog::error("pbLaunchWaitBinary(): Fork failed!");
            break;

        case 0:
            child_pid = getpid();
            CRLog::trace("pbLaunchWaitBinary(): Child: PID %d", child_pid);
            CRLog::trace("pbLaunchWaitBinary(): Child: Launch %s", binary);
            execl(
                binary,
                binary,
                param1,
                param2,
                param3,
                NULL
                );
            exit(0);

        default:
            CRLog::trace("pbLaunchWaitBinary(): Parent: Waiting for %d to finish", cpid);
            waitpid(cpid, NULL, 0);
            CRLog::trace("pbLaunchWaitBinary(): Parent: Returned from %s", binary);

            #ifdef POCKETBOOK_PRO_FW5

            if( isBrowserScriptSupported() ) {
                CRLog::trace("pbLaunchWaitBinary(): Parent: Restore system panel state (failsafe)");
                toggleSystemPanel(false);
                toggleSystemPanel(false);
            }

            #endif

            CRPocketBookWindowManager::instance->update(true);
    }
}
void pbLaunchWaitBinary(const char *binary, const char *param1, const char *param2) {
    pbLaunchWaitBinary(binary, param1, param2, "");
}
void pbLaunchWaitBinary(const char *binary, const char *param) {
    pbLaunchWaitBinary(binary, param, "");
}
void pbLaunchWaitBinary(const char *binary) {
    pbLaunchWaitBinary(binary, "");
}

#ifdef POCKETBOOK_FW6
static bool pbBrowserCanLaunch() {
    return !exiting && !isStandByMode && IsTaskActive() && CRPocketBookDocView::instance && main_win;
}
static void pbBrowserRestore() { pbRestoreUpdateScreen(); }
#endif

void launchBrowser(lString32 url) {
#ifdef POCKETBOOK_FW6
    pbScheduleBrowser(UnicodeToUtf8(url).c_str());
#else

#ifdef POCKETBOOK_PRO_FW5
    if( isBrowserScriptSupported() ) {
        pbLaunchWaitBinary(PB_BROWSER_EXEC_SCRIPT, PB_BROWSER_SCRIPT, UnicodeToUtf8(url).c_str());
        return;
    }
#endif
    if( isBrowserSupported() ) {
        pbLaunchWaitBinary(PB_BROWSER_EXEC, PB_BROWSER_BINARY, UnicodeToUtf8(url).c_str());
    }
    else {
        CRLog::trace("launchBrowser(): The browser binary is not present @ %s", PB_BROWSER_BINARY);
        Message(ICON_WARNING,  const_cast<char*>("CoolReader"), (lString8(_("Couldn't find the browser binary @")) + " " + PB_BROWSER_BINARY).c_str(), 2000);
    }
#endif
}


int InitDoc(const char *exename, char *fileName)
{
    LVPerfScope initTiming("startup.init-document");
#ifdef POCKETBOOK_FW6
    fprintf(stderr, "[cr3-fw6-r5] InitDoc: logging\n");
#endif
    static const lChar32 * css_file_name = U"fb2.css"; // fb2

#if defined(POCKETBOOK_FW6)
    CRLog::setStderrLogger();
    const char *startupTrace = std::getenv("CR3_STARTUP_TRACE");
    CRLog::setLogLevel(startupTrace && std::strcmp(startupTrace, "1") == 0
                           ? CRLog::LL_TRACE : CRLog::LL_WARN);
#elif defined(__i386__)
    CRLog::setStdoutLogger();
    CRLog::setLogLevel(CRLog::LL_TRACE);
#else
    InitCREngineLog(USERDATA"/share/cr3/crlog.ini");
#endif

    CRLog::trace("InitDoc()");

#ifdef POCKETBOOK_FW6
    fprintf(stderr, "[cr3-fw6-r5] InitDoc: global configuration\n");
#endif
    pbGlobals = new CRPocketBookGlobals(fileName);

    const lChar32 * ini_fname = U"cr3.ini";
#ifdef SEPARATE_INI_FILES
    if ( strstr(fileName, ".txt")!=NULL || strstr(fileName, ".tcr")!=NULL) {
        ini_fname = U"cr3-txt.ini";
        css_file_name = U"txt.css";
    } else if ( strstr(fileName, ".rtf")!=NULL ) {
        ini_fname = U"cr3-rtf.ini";
        css_file_name = U"rtf.css";
    } else if ( strstr(fileName, ".htm")!=NULL ) {
        ini_fname = U"cr3-htm.ini";
        css_file_name = U"htm.css";
    } else if ( strstr(fileName, ".epub")!=NULL ) {
        ini_fname = U"cr3-epub.ini";
        css_file_name = U"epub.css";
    } else if ( strstr(fileName, ".doc")!=NULL ) {
        ini_fname = U"cr3-doc.ini";
        css_file_name = U"doc.css";
    } else if ( strstr(fileName, ".chm")!=NULL ) {
        ini_fname = U"cr3-chm.ini";
        css_file_name = U"chm.css";
    } else if ( strstr(fileName, ".pdb")!=NULL ) {
        ini_fname = U"cr3-txt.ini";
        css_file_name = U"txt.css";
    } else {
        ini_fname = U"cr3-fb2.ini";
        css_file_name = U"fb2.css";
    }
#endif

    lString32Collection fontDirs;
    fontDirs.add(lString32(U""USERFONTDIR));
    fontDirs.add(lString32(U""SYSTEMFONTDIR));
    fontDirs.add(lString32(U""USERDATA"/share/cr3/fonts"));
    fontDirs.add(lString32(U""USERDATA2"/fonts"));
    CRLog::info("INIT...");
#ifdef POCKETBOOK_FW6
    if (!InitCREngine(exename, fontDirs, lString32(STATEPATH "/cr3/font-metadata-v1.ini")))
#else
    if (!InitCREngine(exename, fontDirs))
#endif
        return 0;

    {
        lString32 filename16(fileName);
        lString32 dir = LVExtractPath(filename16);

        CRLog::trace("choosing init file...");
        static const lChar32 * dirs[] = {
            dir.c_str(),
            U""CONFIGPATH"/cr3/",
            U""USERDATA2"/share/cr3/",
            U""USERDATA"/share/cr3/",
            U""CONFIGPATH"/cr3/",
            NULL
        };
        lString32 ini;
        // Packaged preferences are a fallback; user and book settings win.
        // Keep this separate from cr3.ini so an upgrade never replaces it.
        CRPropRef defaults = LVCreatePropsContainer();
        LVStreamRef defaultsStream = LVOpenFileStream(
            U""USERDATA"/share/cr3/cr3-defaults.ini", LVOM_READ);
        if (!defaultsStream.isNull())
            defaults->loadFromStream(defaultsStream.get());
#ifdef CR3_SHARED_PACKAGE
        const pbdevice::Profile *deviceProfile = pbdevice::identify(GetDeviceModel());
        if (deviceProfile) {
            pbdevice::applyDefaults(defaults, *deviceProfile);
            CRLog::info("Shared package device: %s (%s), %d DPI, firmware %s",
                        deviceProfile->name, deviceProfile->model, deviceProfile->dpi, GetSoftwareVersion());
        }
#endif
        CRPropRef props = LVClonePropsContainer(defaults);
        int bpp = 0;

#ifdef POCKETBOOK_FW6
        ini = readingpresets::bookSettingsPath(filename16);
#else
        int fb2Pos = filename16.pos(lString32(U".fb2"));
        if (fb2Pos < 0)
            ini = dir + LVExtractFilenameWithoutExtension(filename16);
        else
            ini = filename16.substr(0, fb2Pos);
        ini.append((lChar32 *)U"_cr3.ini");
#endif
        LVStreamRef stream = LVOpenFileStream( ini.c_str(), LVOM_READ );
        if ( stream.isNull() || !props->loadFromStream( stream.get())) {
            for (int i = 0; dirs[i]; i++ ) {
                ini = lString32(dirs[i]) + ini_fname;
                CRLog::debug("Try %s file", UnicodeToUtf8(ini).c_str());
                LVStreamRef stream = LVOpenFileStream( ini.c_str(), LVOM_READ );
                if ( !stream.isNull() ) {
                    if ( props->loadFromStream( stream.get() ) ) {
                        break;
                    }
                }
            }
        }
#ifdef POCKETBOOK_FW6
        const lString32 restoredSettings(CONFIGPATH "/cr3/cr3.ini");
        const auto restore = readerbackup::restorePending(readerRestoreJournal(), readerBackupPaths(restoredSettings));
        if (restore == readerbackup::RestoreResult::Invalid || restore == readerbackup::RestoreResult::WriteFailed) {
            Message(ICON_ERROR, _("Restore backup"),
                    _("The restore could not finish. Check storage and reopen CoolReader to retry."), 5000);
            ShutdownCREngine();
            return 0;
        }
        if (restore == readerbackup::RestoreResult::Restored) {
            ini = restoredSettings;
            props = LVClonePropsContainer(defaults);
            auto restored = LVOpenFileStream(ini.c_str(), LVOM_READ);
            if (!restored.isNull())
                props->loadFromStream(restored.get());
            pbGlobals->setInterfaceLanguage(
                UnicodeToUtf8(props->getStringDef(pbuilanguage::property, pbuilanguage::system)), true);
        }
#endif
        int bppOption = props->getIntDef(PROP_POCKETBOOK_GRAYBUFFER_BPP, 0);
        if( bppOption == 0 || (bppOption != 2 && bppOption != 3 && bppOption != 4 && bppOption != 8) ) {
            bpp = GetHardwareDepth();
        }
        if (bpp != 2 && bpp != 3 && bpp != 4 && bpp != 8) {
            bpp = bppOption;
            if (bpp != 2 && bpp != 3 && bpp != 4 && bpp != 8) {
                #ifdef POCKETBOOK_PRO
                bpp = 4;
                #else
                bpp = 2;
                #endif
            }
        }
        CRLog::debug("settings at %s", UnicodeToUtf8(ini).c_str() );
        CRLog::trace("creating window manager...");
        CRPocketBookWindowManager * wm = new CRPocketBookWindowManager(ScreenWidth(), ScreenHeight(), bpp);

        CRPbIniFile devices;
        if ( devices.loadFromFile(USERDATA"/share/cr3/devices.ini") ) {
            lString8 kbdType = lString8::itoa(getPB_keyboardType());

            lString32 keymapFile = devices.getStringDef("keyboard", kbdType.c_str());
            if( !keymapFile.empty() ) {
                CRLog::info("Keymap file specified in the device config: %s",
                            UnicodeToUtf8(keymapFile).c_str());
                props->setStringDef(PROP_KEYMAP_FILE, LVExtractFilenameWithoutExtension(keymapFile));
            }
            lString8 displayType = lString8::itoa(getPB_screenType());

            lString32 skinFile = devices.getStringDef("screen", displayType.c_str());
            if ( !skinFile.empty() ) {
                CRLog::info("Skin file specified in the device config: %s",
                            UnicodeToUtf8(skinFile).c_str());
                props->setStringDef(PROP_SKIN_FILE, LVExtractFilenameWithoutExtension(skinFile));
            }
        } else {
            CRLog::error("Error loading devices configuration");
        }

        const char * keymap_locations [] = {
            CONFIGPATH"/cr3/keymaps",
            USERDATA"/share/cr3/keymaps",
            USERDATA2"/share/cr3/keymaps",
            NULL,
        };

        lString32 keymapFile = props->getStringDef(PROP_KEYMAP_FILE, "keymaps.ini");
        int extPos = keymapFile.pos(".");
        if ( -1==extPos )
            keymapFile.append(".ini");
        if ( !loadKeymaps(*wm, UnicodeToUtf8(keymapFile).c_str(), keymap_locations) &&
                !loadKeymaps(*wm, "keymaps.ini",  keymap_locations)) {
            ShutdownCREngine();
            CRLog::error("Error loading keymap");
            return 0;
        }
        loadPocketBookKeyMaps(*wm);
        {
            LVPerfScope timing("startup.hyphenation");
            HyphMan::initDictionaries(lString32(USERDATA"/share/cr3/hyph/"), true,
                                      lString32(STATEPATH"/cr3/hyphenation-metadata.bin"));
        }

        bool skinSet = false;
        CRSkinList &skins = wm->getSkinList();
        skins.openDirectory(NULL, lString32(USERDATA"/share/cr3/skins"));
        skins.openDirectory("flash", lString32(FLASHDIR"/cr3/skins"));
        skins.openDirectory("SD", lString32(USERDATA2"/share/cr3/skins"));
        if ( skins.length() > 0 ) {
            lString32 skinName;

            CRLog::trace("There are some skins - try to select");
            if (props->getString(PROP_SKIN_FILE, skinName)) {
                CRLog::trace("Skin file specified in the settings: %s", skinName.c_str());
                skinSet = wm->setSkin(skinName);
            }
            if (!skinSet) {
                CRLog::info("Try to load default skin");

                lString32 defaultSkin;

                #if defined(POCKETBOOK_PRO) && !defined(POCKETBOOK_PRO_PRO2)
#ifdef CR3_SHARED_PACKAGE
                    const pbdevice::Profile *skinProfile = pbdevice::identify(GetDeviceModel());
                    if (skinProfile) defaultSkin = Utf8ToUnicode(skinProfile->skin);
                    else
#endif
                    {
                    int maxPx = max(ScreenWidth(),ScreenHeight());
                    if( maxPx > 1024 )
                        defaultSkin = U"pb631fw5";
                    else if( maxPx > 800 )
                        defaultSkin = U"pb626fw5";
                    else
                        defaultSkin = U"pb62x";
                    }
                #else
                    defaultSkin = U"default";
                #endif

                skinSet = wm->setSkin(defaultSkin);
            }
        }
        if (!skinSet && !wm->loadSkin(lString32(CONFIGPATH"/cr3/skin"))) {
            if (!wm->loadSkin(lString32(USERDATA2"/share/cr3/skin"))) {
                if (!wm->loadSkin(lString32(USERDATA"/share/cr3/skin"))) {
                    CRLog::error("Error loading skin");
                    delete wm;
                    ShutdownCREngine();
                    return 0;
                }
            }
        }

        CRLog::trace("init cache...");
        ldomDocCache::init(lString32(STATEPATH"/cr3/.cache"), PB_CR3_CACHE_SIZE);
        if (!ldomDocCache::enabled())
            ldomDocCache::init(lString32(USERDATA2"/share/cr3/.cache"), PB_CR3_CACHE_SIZE);
        if (!ldomDocCache::enabled())
            ldomDocCache::init(lString32(USERDATA"/share/cr3/.cache"), PB_CR3_CACHE_SIZE);

        CRLog::trace("creating main window...");
        main_win = new CRPocketBookDocView(wm, lString32(USERDATA"/share/cr3"));
#ifdef POCKETBOOK_FW6
        main_win->setReadingPresetFile(lString32(STATEPATH "/cr3/reading-presets.ini"));
#endif
        CRLog::trace("setting colors...");
        main_win->getDocView()->setBackgroundColor(0xFFFFFF);
        main_win->getDocView()->setTextColor(0x000000);
        main_win->getDocView()->setFontSize( 20 );
        main_win->setHelpFile(pocketBookManual(lString8(pbGlobals->getLang())));
        if (!main_win->loadDefaultCover(lString32(CONFIGPATH"/cr3/cr3_def_cover.png")))
            if (!main_win->loadDefaultCover(lString32(USERDATA2"/share/cr3/cr3_def_cover.png")))
                main_win->loadDefaultCover(lString32(USERDATA"/share/cr3/cr3_def_cover.png"));
        if ( !main_win->loadCSS(lString32(CONFIGPATH"/cr3/")   + lString32(css_file_name) ) )
            if ( !main_win->loadCSS(  lString32(USERDATA"/share/cr3/" ) + lString32(css_file_name) ) )
                main_win->loadCSS( lString32(USERDATA2"/share/cr3/" ) + lString32(css_file_name) );
        main_win->setBookmarkDir(lString32(FLASHDIR"/cr3_notes/"));
        CRLog::debug("Loading settings...");
        main_win->getProps()->set(defaults);
        main_win->loadSettings( ini );

        int orient;
        if (GetGlobalOrientation() == -1 || pbGlobals->getKeepOrientation() == 0 || pbGlobals->getKeepOrientation() == 2) {
            orient = pocketbook_orientations[GetOrientation()];
        } else {
            orient = main_win->getProps()->getIntDef(PROP_POCKETBOOK_ORIENTATION,
                                                     pocketbook_orientations[GetOrientation()]);
            SetOrientation(cr_oriantations[orient]);
        }
        if ( !main_win->loadHistory(lString32(STATEPATH"/cr3/.cr3hist")) )
            CRLog::error("Cannot read history file");
        LVDocView * _docview = main_win->getDocView();
        _docview->setBatteryState(CR_BATTERY_STATE_DISCHARGING,
                                  CR_BATTERY_CHARGER_NO, GetBatteryPower());
        wm->activateWindow( main_win );
        wm->restoreOrientation(orient);
        if ( !main_win->loadDocument( lString32(fileName) ) ) {
            printf("Cannot open book file %s\n", fileName);
            delete wm;
            return 0;
        }


    }
    return 1;
}

const char * getEventName(int evt)
{
    static char buffer[64];

    switch(evt) {
    case EVT_INIT:
        return "EVT_INIT";
    case EVT_EXIT:
        return "EVT_EXIT";
    case EVT_SHOW:
        return "EVT_SHOW";
    case EVT_HIDE:
        return "EVT_HIDE";
    case EVT_KEYPRESS:
        return "EVT_KEYPRESS";
    case EVT_KEYRELEASE:
        return "EVT_KEYRELEASE";
    case EVT_KEYREPEAT:
        return "EVT_KEYREPEAT";
    case EVT_POINTERUP:
        return "EVT_POINTERUP";
    case EVT_POINTERDOWN:
        return "EVT_POINTERDOWN";
    case EVT_POINTERMOVE:
        return "EVT_POINTERMOVE";
    case EVT_POINTERLONG:
        return "EVT_POINTERLONG";
    case EVT_POINTERHOLD:
        return "EVT_POINTERHOLD";
    case EVT_ORIENTATION:
        return "EVT_ORIENTATION";
    case EVT_SNAPSHOT:
        return "EVT_SNAPSHOT";
    case EVT_MP_STATECHANGED:
        return "EVT_MP_STATECHANGED";
    case EVT_MP_TRACKCHANGED:
        return "EVT_MP_TRACKCHANGED";
    case EVT_PREVPAGE:
        return "EVT_PREVPAGE";
    case EVT_NEXTPAGE:
        return "EVT_NEXTPAGE";
    case EVT_OPENDIC:
        return "EVT_OPENDIC";
#if defined(POCKETBOOK_PRO) && !defined(POCKETBOOK_PRO_PRO2)
    case EVT_MTSYNC:
        return "EVT_MTSYNC";
#endif
#ifdef POCKETBOOK_PRO
    case EVT_BACKGROUND:
        return "EVT_BACKGROUND";
    case EVT_FOREGROUND:
        return "EVT_FOREGROUND";
    case EVT_ACTIVATE:
        return "EVT_ACTIVATE";
#endif
    default:
        sprintf(buffer, "%d", evt);
        return buffer;
    }
    return "";
}

static bool commandCanRepeat(int command)
{
    switch (command) {
    case DCMD_LINEUP:
    case PB_CMD_PAGEUP_REPEAT:
    case PB_CMD_PAGEDOWN_REPEAT:
    case DCMD_LINEDOWN:
    case MCMD_SCROLL_FORWARD_LONG:
    case MCMD_SCROLL_BACK_LONG:
    case MCMD_NEXT_ITEM:
    case MCMD_PREV_ITEM:
    case MCMD_NEXT_PAGE:
    case MCMD_PREV_PAGE:
    case MCMD_LONG_FORWARD:
    case MCMD_LONG_BACK:
    case PB_CMD_LEFT:
    case PB_CMD_RIGHT:
    case PB_CMD_UP:
    case PB_CMD_DOWN:
        return true;
    }
    return false;
}

CRGUITouchEventType getTouchEventType(int inkview_evt)
{
    switch (inkview_evt) {
    case EVT_POINTERDOWN:
        return CRTOUCH_DOWN;
    case EVT_POINTERLONG:
        return CRTOUCH_DOWN_LONG;
    case EVT_POINTERUP:
        return CRTOUCH_UP;
    #if defined(POCKETBOOK_PRO) && !defined(POCKETBOOK_PRO_PRO2)
    case EVT_MTSYNC:
        return CRTOUCH_MULTI_TOUCH;
    #endif
    }
    return CRTOUCH_MOVE;
}

lString32 getPbModelNumber() {
    CRLog::trace("getPbModelNumber()");
    lString32 model = Utf8ToUnicode(pbdevice::modelNumber(GetDeviceModel()).c_str());
    CRLog::trace("getPbModelNumber(): %s", UnicodeToUtf8(model).c_str());
    return model;
}

#ifdef POCKETBOOK_PRO
#ifdef POCKETBOOK_FW6
static PBCheckpointPolicy checkpointPolicy;
static void scheduleReaderCheckpoint() {
    if (!main_win || exiting || isStandByMode || !IsTaskActive() ||
            (CRPocketBookDocView::instance && CRPocketBookDocView::instance->canCancelBookLoad())) return;
    LVDocView *view = main_win->getDocView();
    if (!view || !view->IsDrawed()) return; // Saving must not start a cold layout from idle.
    lInt64 now = CRTimerUtil::getSystemTimeMillis();
    checkpointPolicy.observe(view->getDocument(), view->GetPos(), now, main_win->needsStateRetry());
    int delay = checkpointPolicy.delay(now);
    ClearTimer(readerCheckpointTimer);
    if (delay >= 0) SetWeakTimer("ReaderCheckpoint", readerCheckpointTimer, delay);
}
#endif
void SetSaveStateTimer() {
    if (exiting || !CRPocketBookDocView::instance) return;
#ifdef POCKETBOOK_FW6
    if (CRPocketBookDocView::instance->canCancelBookLoad()) return;
#endif
    LVPerfScope timing("state.checkpoint");
    if (CRPocketBookDocView::instance->checkpointState()) {
#ifdef POCKETBOOK_FW6
        checkpointPolicy.saved();
#endif
        if (pbGlobals) pbGlobals->saveState(main_win->getDocView()->getCurPage(), main_win->getDocView()->getPageCount());
    }
}
#ifdef POCKETBOOK_FW6
static void readerCheckpointTimer() {
    if (exiting || isStandByMode || !IsTaskActive()) return;
    if (!main_win || !main_win->getDocView()->IsDrawed() || GetEventHandler() != main_handler) {
        SetWeakTimer("ReaderCheckpoint", readerCheckpointTimer, 1500);
        return;
    }
    SetSaveStateTimer();
    // Failed writes are retried without waiting for the next input.
    if (main_win && main_win->needsStateRetry())
        SetWeakTimer("ReaderCheckpoint", readerCheckpointTimer, 5000);
    CRPocketBookWindowManager::instance->processPostedEvents();
}
#endif

#ifdef POCKETBOOK_PRO_FW5

#ifndef POCKETBOOK_FW6
bool restoringFrontLightRequired = false;
#endif

void toggleFrontLight() {
    SwitchFrontlightState();
}
void turnOffFrontLightIfNeeded() {
#ifdef POCKETBOOK_FW6
    standbyFrontlight.suspend(frontlightWarmth);
#else
    restoringFrontLightRequired = GetFrontlightState() >= 0;
    if( restoringFrontLightRequired )
        SwitchFrontlightState();
#endif
}
void restoreFrontLightIfNeeded() {
#ifdef POCKETBOOK_FW6
    standbyFrontlight.resume(frontlightWarmth, gotFrontLightColor ? inkview_SetFrontlightColor : nullptr);
#else
    if( restoringFrontLightRequired ) {
        SwitchFrontlightState();
        restoringFrontLightRequired = false;
    }
#endif
}
int getFrontLightValue() {
    return min(max(GetFrontlightState(), 0), 100);
}
void setFrontLightValue(int value) {

    // Turn off front light
    if( value <= 0 ) {
        if( GetFrontlightState() > 0 )
            SetFrontlightState(-1);
    }

    // Max value
    else if( value >= 100 ) {
        if( GetFrontlightState() < 100 )
            SetFrontlightState(100);
    }

    // Adjust brightness
    else {
        SetFrontlightState(value);
    }
}

int getFrontLightColorValue() {
    return min(max((*inkview_GetFrontlightColor)(), 0), 100);
}
void setFrontLightColorValue(int value) {

    // Min
    if( value <= 0 ) {
        if( (*inkview_GetFrontlightColor)() > 0 )
            (*inkview_SetFrontlightColor)(0);
    }

    // Max
    else if( value >= 100 ) {
        if( (*inkview_GetFrontlightColor)() < 100 )
            (*inkview_SetFrontlightColor)(100);
    }

    // Adjust brightness
    else {
        (*inkview_SetFrontlightColor)(value);
    }
}

#endif

#ifdef POCKETBOOK_FW6
void pbRestoreUpdateScreen() {
    // Never paint over another native dialog or another task's screen.
    if (exiting || isStandByMode || !IsTaskActive() || GetEventHandler()!=main_handler ||
        !CRPocketBookWindowManager::instance) return;
    CRPocketBookWindowManager::instance->update(true,true);
}
static bool frontlightStatusActive = false;
static void frontlightStatusTimer() {
    if (!frontlightStatusActive || !CRPocketBookDocView::instance) return;
    CRPropRef props=CRPocketBookDocView::instance->getProps();
    bool enabled=props->getIntDef(PROP_STATUS_LINE,0)!=2 &&
        (props->getBoolDef(PROP_SHOW_FRONTLIGHT,false) || props->getBoolDef(PROP_SHOW_FRONTLIGHT_BRIGHTNESS,false) || props->getBoolDef(PROP_SHOW_FRONTLIGHT_TEMPERATURE,false));
    if (enabled && pbCanShowUpdatePrompt() && CRPocketBookDocView::instance->syncFrontlightStatus()) {
        bool old=CRPocketBookScreen::instance->setForceSoftUpdate(true);
        main_win->setDirty();
        CRPocketBookWindowManager::instance->update(false);
        CRPocketBookScreen::instance->setForceSoftUpdate(old);
    }
    SetWeakTimer("Frontlight_status",frontlightStatusTimer,enabled ? 1000 : 5000);
}
static void setFrontlightStatusActive(bool active) {
    frontlightStatusActive=active;
    ClearTimer(frontlightStatusTimer);
    if(active)SetWeakTimer("Frontlight_status",frontlightStatusTimer,1000);
}
bool pbAutoUpdateEnabled() {
    return CRPocketBookDocView::instance && CRPocketBookDocView::instance->getProps()->getIntDef(PROP_OTA_AUTO_CHECK, 1) != 0;
}
bool pbCanRunBackgroundUpdate() {
    return !exiting && !isStandByMode && IsTaskActive() && !pbDictionaryDownloadBusy() &&
        (!CRPocketBookDocView::instance || !CRPocketBookDocView::instance->canCancelBookLoad());
}
bool pbCanShowUpdatePrompt() {
    return pbCanRunBackgroundUpdate() && GetEventHandler() == main_handler &&
        CRPocketBookWindowManager::instance && main_win &&
        CRPocketBookWindowManager::instance->getTopVisibleWindow() == main_win;
}

// Weak, one-shot timer: never keeps the device awake and never renders while
// hidden, asleep, in a native dialog or in a menu. No engine threads involved.
static PBPrefetchDirection prefetchDirection;
static void prefetchPageTimer() {
    if (!pbCanShowUpdatePrompt() || isTouchMenuVisible) return;
    LVPerfScope timing("page.prefetch");
    LVDocView *view = main_win->getDocView();
    int direction = prefetchDirection.direction();
    // One page per idle callback; return to input handling between neighbors.
    if (view->prepareAdjacentPage(direction))
        SetWeakTimer("PagePrefetch", prefetchPageTimer, 350);
    else
        view->prepareAdjacentPage(-direction);
}
static void schedulePagePrefetch() {
    ClearTimer(prefetchPageTimer);
    if (!getenv("CR3_DISABLE_PAGE_PREFETCH") && pbCanShowUpdatePrompt()) {
        LVDocView *view = main_win->getDocView();
        if (view->IsDrawed())
            prefetchDirection.observe(view->getDocument(), view->getCurPage());
        SetWeakTimer("PagePrefetch", prefetchPageTimer, 150);
    }
}
static void coverPreparationTimer() {
    if (pbCanShowUpdatePrompt() && !isTouchMenuVisible) prepareStandbyCover();
}
static void scheduleCoverPreparation() {
    ClearTimer(coverPreparationTimer);
    if (need_save_cover && pbCanShowUpdatePrompt())
        SetWeakTimer("CoverPreparation", coverPreparationTimer, 1200);
}
#endif

bool pbNetworkConnected() {
    return strlen(web::get(PB_NETWORK_TEST_URL).c_str()) > 100;
}

/**
 * Enable/Disable pocketbook network
 *
 * @param  action  connect/disconnect
 */
bool pbNetwork(const char *action) {

    CRLog::trace("pbNetwork(%s)", action);

    if( strcmp(action,"connect") && pbNetworkConnected() ) {
        CRLog::trace("pbNetwork(): Already connected");
        return true;
    }
    if( strcmp(action,"connect") == 0 && isAutoConnectSupported() ) {
        CRLog::trace("pbNetwork(): Connect using '%s'", PB_AUTO_CONNECT_BIN);
        pbLaunchWaitBinary(PB_AUTO_CONNECT_BIN);
    }
    else if( isNetworkSupported() ) {
        CRLog::trace("pbNetwork(): Connect using '%s'", PB_NETWORK_BIN);
        pbLaunchWaitBinary(PB_NETWORK_BIN, action);
    }
    else {
        CRLog::error("pbNetwork(): Network isn't supported! You shouldn't be able to get here.");
        Message(ICON_WARNING,  const_cast<char*>("CoolReader"), (lString8(_("Couldn't find the network binary  @")) + " " + PB_NETWORK_BIN).c_str(), 2000);
    }

    bool connected = pbNetworkConnected();
    if( connected )
        CRLog::trace("pbNetwork(): Conected");
    else
        CRLog::error("pbNetwork(): Couldn't connect");

    return connected;
}

#endif

void stopStandByTimer();
void restartStandByTimer();
void enterStandByMode() {
    if (CRPocketBookScreen::instance->isKeyboardOpen()) {
        restartStandByTimer();
        return;
    }
#ifdef POCKETBOOK_FW6
    ClearTimer(prefetchPageTimer);
    ClearTimer(coverPreparationTimer);
#ifdef BACKGROUND_CACHE_FILE_CREATION
    CRPocketBookWindowManager::instance->cancelCacheSwap();
#endif
    pbCancelBrowser();
    pbCancelDictionaryDownload();
    OTA_backgroundActive(false);
    setFrontlightStatusActive(false);
#endif

    if( isStandByMode )
        return;
    CRPocketBookSearchWindow::cancelActiveSearch();
    if (CRPocketBookDocView::instance) {
        CRPocketBookDocView::instance->cancelPausedRotation();
        CRPocketBookDocView::instance->dismissTouchFeedback();
    }
#ifdef POCKETBOOK_FW6
    if (auto *reader = CRPocketBookDocView::instance)
        reader->pauseReadingTime(true);
    ClearTimer(readerCheckpointTimer);
    SetSaveStateTimer();
#endif

    #if defined(POCKETBOOK_PRO) && !defined(POCKETBOOK_PRO_PRO2)

    // Hide menu if visible
    if( isTouchMenuVisible ) {
        CRPocketBookQuickMenuWindow::instance->SelfClose();
    }

    // Hide system panel if visible
    hideSystemPanel(false);

    #endif

    // Draw cover
    if( standByImage ) {
        // ClearScreen();
        DrawBitmap(0, 0, standByImage);
    }

    // Or dim screen
    else {
        DimArea(0, 0, ScreenWidth(), ScreenHeight(), 128);
    }

    // Draw bottom centered lock image
    if( standByLockImage ) {
        DrawBitmap(
            (ScreenWidth() - standByLockImage->width) / 2,
            ScreenHeight() - standByLockImage->height - 10,
            standByLockImage
            );
    }

    // DitherArea(0, 0, ScreenWidth(), ScreenHeight(), A2DITHER, DITHER_DIFFUSION);

    FullUpdate();
    #ifdef POCKETBOOK_PRO_FW5
    turnOffFrontLightIfNeeded();
    #endif
    isStandByMode = true;
#ifdef POCKETBOOK_FW6
    if (auto *reader = CRPocketBookDocView::instance)
        reader->pauseReadingTime(false);
#endif
    stopStandByTimer();
}
void exitStandByMode() {
    if( !isStandByMode )
        return;
    #ifdef POCKETBOOK_PRO_FW5
    restoreFrontLightIfNeeded();
    #endif

    int updateInterval = CRPocketBookScreen::instance->getFullUpdateInterval();
    CRPocketBookScreen::instance->setFullUpdateInterval(1);
    CRPocketBookWindowManager::instance->update(true);
    CRPocketBookScreen::instance->setFullUpdateInterval(updateInterval);

    isStandByMode = false;
#ifdef POCKETBOOK_FW6
    if (auto *reader = CRPocketBookDocView::instance)
        reader->resumeReadingTime();
    OTA_backgroundActive(true);
    setFrontlightStatusActive(true);
    scheduleCoverPreparation();
#ifdef BACKGROUND_CACHE_FILE_CREATION
    CRPocketBookWindowManager::instance->scheduleCacheSwap();
#endif
#endif
    restartStandByTimer();
}
void restartStandByTimer() {
    // CloseApp can synchronously destroy the document during an input event.
    if (exiting || !CRPocketBookDocView::instance) return;
    CRPropRef props = CRPocketBookDocView::instance->getProps();
    int delay = props->getIntDef(PROP_DISPLAY_STANDBY, 5);

    if( delay < 1 || !(QueryTouchpanel() != 0) )
        return;

    stopStandByTimer();
    SetHardTimer("enterStandByMode", enterStandByMode, delay * 60000);
}
void stopStandByTimer() {
    ClearTimer(enterStandByMode);
}

static void prepareStandbyCover() {
    if (!need_save_cover || !main_win || exiting) return;
    LVPerfScope timing("startup.cover");
    fontMan->SaveFontMetadataCache();
            ibitmap *cover = NULL;

            // Get with crengine
            // if( ScreenWidth() < ScreenHeight() ) {

            //     LVImageSourceRef cvrTmp = main_win->getDocView()->getCoverPageImage();
            //     if( !cvrTmp.isNull() ) {
            //         FillArea(0, 0, ScreenWidth(), ScreenHeight(), 0x00FFFFFF);
            //         if( cvrTmp->GetHeight() > cvrTmp->GetWidth() ) {
            //             int newWidth = ScreenWidth() * cvrTmp->GetHeight() / ScreenHeight();
            //             // if( ScreenWidth() - newWidth <= ScreenWidth() * 0.05 ) {
            //             //     newWidth = ScreenWidth();
            //             // }
            //             cvrTmp = LVCreateStretchFilledTransform(
            //                             cvrTmp,
            //                             newWidth,
            //                             ScreenHeight(),
            //                             IMG_TRANSFORM_STRETCH,
            //                             IMG_TRANSFORM_STRETCH
            //                             );
            //         }
            //         else {
            //             int newHeight = ScreenHeight() * cvrTmp->GetWidth() / ScreenWidth();
            //             // if( ScreenHeight() - newHeight <= ScreenHeight() * 0.05 ) {
            //             //     newHeight = ScreenHeight();
            //             // }
            //             cvrTmp = LVCreateStretchFilledTransform(
            //                             cvrTmp,
            //                             ScreenWidth(),
            //                             newHeight,
            //                             IMG_TRANSFORM_STRETCH,
            //                             IMG_TRANSFORM_STRETCH
            //                             );
            //         }
            //         cover = BitmapFromScreen(0, 0, ScreenWidth(), ScreenHeight());
            //     }
            //     cover = LVImageSourceRef_to_ibitmab( cvrTmp );
            // }

            // Try getting cover with the system function
            cover = GetBookCover(
                UnicodeToLocal(pbGlobals->getFileName()).c_str(),
                ScreenWidth(),
                ScreenHeight()
                );
            CRLog::trace("GetBookCover(): GetBookCover(%s, %d, %d);",
                UnicodeToLocal(pbGlobals->getFileName()).c_str(),
                ScreenWidth(),
                ScreenHeight()
                );
            CRLog::trace("GetBookCover(): ibitmap *cover = %p", cover);

            // Stretch cover if height/width is at most 6% less than the screen size
            /*if( cover ) {
                CRLog::trace("GetBookCover(): cover->height = %d", cover->height);
                CRLog::trace("GetBookCover(): cover->width = %d", cover->width);

                CRLog::trace("GetBookCover(): cover->width > ScreenWidth()-(ScreenWidth()*0.06) ==== %d > %d",
                    cover->width, ScreenWidth()-(ScreenWidth()*0.06));
                CRLog::trace("GetBookCover(): cover->height > ScreenHeight()-(ScreenHeight()*0.06) ==== %d > %d",
                    cover->height, ScreenHeight()-(ScreenHeight()*0.06));

                if( ( // Smaller width
                    cover->height == ScreenHeight() &&
                    cover->width < ScreenWidth() &&
                    cover->width > ScreenWidth()-(ScreenWidth()*0.06)
                    ) || ( // Or smaller height
                    cover->width == ScreenWidth() &&
                    cover->height < ScreenHeight() &&
                    cover->height > ScreenHeight()-(ScreenHeight()*0.06)
                    ) ) {
                    CRLog::trace("GetBookCover(): Stretch");
                    StretchBitmap(0, 0, ScreenWidth(), ScreenHeight(), cover, 0);
                    CRLog::trace("GetBookCover(): after: cover->height = %d", cover->height);
                    CRLog::trace("GetBookCover(): after: cover->width = %d", cover->width);
                }
            }*/

            #ifdef POCKETBOOK_PRO

            // Try getting library cached cover
            if( !cover ) {
                lString8 libCachePath = lString8(USERDATA"/cover_chache/1");
                libCachePath += lString8(UnicodeToLocal(pbGlobals->getFileName())).substr(strlen(FLASHDIR));
                libCachePath += lString8(".png");

                if( access( libCachePath.c_str(), F_OK ) != -1 ) {

                    // Load image
                    LVImageSourceRef cachedFile = LVCreateFileCopyImageSource( lString32(libCachePath.c_str()) );

                    // Stretch image
                    if( !cachedFile.isNull() ) {
                        cachedFile = LVCreateStretchFilledTransform(
                            cachedFile,
                            ScreenWidth(),
                            ScreenHeight(),
                            IMG_TRANSFORM_STRETCH,
                            IMG_TRANSFORM_STRETCH
                            );

                        // Convert to ibitmap
                        if( !cachedFile.isNull() ) {

                            cover = NewBitmap(cachedFile->GetWidth(), cachedFile->GetHeight());
                            LVGrayDrawBuf tmpBuf( cachedFile->GetWidth(), cachedFile->GetHeight(), cover->depth );

                            tmpBuf.Draw(cachedFile, 0, 0, cachedFile->GetWidth(), cachedFile->GetHeight(), true);

                            if(4 == cover->depth) {
                                Draw4Bits(tmpBuf, cover->data, 0, 0, cachedFile->GetWidth(), cachedFile->GetHeight());
                            } else {
                                memcpy(cover->data, tmpBuf.GetScanLine(0), cover->height * cover->scanline);
                            }
                        }
                    }
                }
            }

            #endif

            // If none worked - generate an ugly ass cover
            if( !cover ) {

                LVGrayDrawBuf tmpBufCover( ScreenWidth(), ScreenHeight(), GetHardwareDepth() );

                lString32 authors = main_win->getDocView()->getAuthors();
                lString32 title = main_win->getDocView()->getTitle();
                lString32 series = main_win->getDocView()->getSeries();
                if (title.empty())
                    title = _("Untitled");

                LVDrawBookCover(
                    tmpBufCover,
                    main_win->getDocView()->getCoverPageImage(),
                    true,
                    lString8(DEFAULTFONT),
                    title,
                    authors,
                    series,
                    0
                    );

                cover = NewBitmap(ScreenWidth(), ScreenHeight());
                if(4 == cover->depth) {
                    Draw4Bits(tmpBufCover, cover->data, 0, 0, ScreenWidth(), ScreenHeight());
                } else {
                    memcpy(cover->data, tmpBufCover.GetScanLine(0), cover->height * cover->scanline);
                }
            }

            // If somehow there is a cover
            if (cover) {

                // Get previous cover
                ibitmap *cover_prev = LoadBitmap( USERLOGOPATH"/bookcover");
                if (cover_prev) {

                    // Compare covers
                    if( cover->scanline * cover->height == cover_prev->scanline * cover_prev->height &&
                        memcmp(cover->data,cover_prev->data,cover->scanline * cover->height) == 0 ) {
                        need_save_cover = 0;
                    }
                }
                // free(cover_prev);

                // Save new cover if needed
                if (need_save_cover) {
                    CRLog::trace("Save bookcover for power off logo");
                    SaveBitmap( USERLOGOPATH"/bookcover", cover);
                    // WriteStartupLogo(cover); // Not used but added here... just in case it might be needed
                    standByImage = cover;
                    free(cover_prev);
                }
                else {
                    standByImage = cover_prev;
                    free(cover);
                }
            }

            // Load standby lock image
            LVImageSourceRef standByLockImageTmp = CRPocketBookWindowManager::instance->getSkin()->getImage(U"standby.png");
            if( !standByLockImageTmp.isNull() ) {
                standByLockImage = LVImageSourceRef_to_ibitmab(standByLockImageTmp);
            }

            need_save_cover = false;
}

int main_handler(int type, int par1, int par2)
{
#ifdef POCKETBOOK_FW6
    if (CRPocketBookDocView::instance && CRPocketBookDocView::instance->handleBookLoadEvent(type, par1, par2))
        return 0;
#endif
    LVPerfScope timing(LVPerfScope::enabled() ? getEventName(type) : "input.event");
#ifdef POCKETBOOK_FW6
    // Any input postpones speculative work until after the next screen paint.
    ClearTimer(prefetchPageTimer);
    ClearTimer(coverPreparationTimer);
#endif
#ifdef CR3_SHARED_PACKAGE
    static bool rejected = false;
    if (rejected) return 0;
    if (type == EVT_INIT && !pbdevice::supported(GetDeviceModel(), GetSoftwareVersion())) {
        rejected = true;
        fprintf(stderr, "[cr3] Unsupported model/firmware: model=%s firmware=%s\n",
                GetDeviceModel() ? GetDeviceModel() : "(unknown)",
                GetSoftwareVersion() ? GetSoftwareVersion() : "(unknown)");
        Message(ICON_WARNING, "CoolReader", _("Unknown model or unsupported firmware API. See the included guide."), 3000);
        CloseApp();
        return 0;
    }
#endif

    if( isStandByMode ) switch (type) {

        // Events that restore the normal mode
        case EVT_PREVPAGE:
        case EVT_NEXTPAGE:
        case EVT_ORIENTATION:
        case EVT_POINTERUP:
        case EVT_KEYRELEASE:
            exitStandByMode();
            return 0;

        // Ignored events
        case EVT_KEYPRESS:
        case EVT_KEYREPEAT:
        case EVT_POINTERDOWN:
        case EVT_POINTERMOVE:
        case EVT_POINTERLONG:
        case EVT_SHOW:
#ifdef EVT_POINTERDRAG
        case EVT_POINTERDRAG:
#endif
            return 0;

        // Anything else goes normally
        default:
            break;
    }

#ifdef POCKETBOOK_FW6
    if (type == EVT_POINTERDOWN || type == EVT_PREVPAGE || type == EVT_NEXTPAGE ||
            (type == EVT_KEYPRESS && par1 != KEY_POWER)) {
        if (auto *reader = CRPocketBookDocView::instance)
            reader->readingTimeInput();
    }
#endif
    bool process_events = false;
    int ret = 0;
    if (CRLog::LL_TRACE == CRLog::getLogLevel()) {
        CRLog::trace("main_handler(%s, %d, %d)", getEventName(type), par1, par2);
    }
    switch (type) {
    case EVT_SHOW:
#ifdef POCKETBOOK_FW6
        if (auto *reader = CRPocketBookDocView::instance)
            reader->readingTimeForeground(true);
        OTA_backgroundActive(true);
        setFrontlightStatusActive(true);
#ifdef BACKGROUND_CACHE_FILE_CREATION
        CRPocketBookWindowManager::instance->scheduleCacheSwap();
#endif
#endif

        CRPocketBookWindowManager::instance->postEvent(new CRGUIUpdateEvent(true));
        CRPocketBookWindowManager::instance->processPostedEvents();
        CRPocketBookWindowManager::instance->finishStartup();
        pbGlobals->BookReady();

        // CRLog::trace("COVER_OFF_SAVE");
        // CRLog::trace(USERLOGOPATH"/bookcover");
        if (need_save_cover) {

            // Check if it's a fresh cr3 update
            if( access( PB_FRESH_UPDATE_MARKER, F_OK ) != -1 ) {
                Message(ICON_INFORMATION,  const_cast<char*>("CoolReader"),
                    (
                        lString8( _("Updated to v") ) +
                        lString8( CR_PB_VERSION ) +
                        lString8( " / " ) +
                        lString8( CR_PB_BUILD_DATE )
                    ).c_str(), 4000);
                iv_unlink(PB_FRESH_UPDATE_MARKER);
                #ifdef POCKETBOOK_PRO_FW5
                removeCustomSystemTheme();
                #endif
            }

            // Set/Remove custom system theme
            #ifdef POCKETBOOK_PRO_FW5
            CRPropRef props = CRPocketBookDocView::instance->getProps();
            if( props->getIntDef(PROP_CUSTOM_SYSTEM_THEME, 0) == 0 )
                removeCustomSystemTheme();
            else
                setCustomSystemTheme();
            #endif

            // startStatusUpdateThread(5000);

#ifndef POCKETBOOK_FW6
            prepareStandbyCover();
#endif
        }
        restartStandByTimer();
        break;
#ifdef POCKETBOOK_PRO
#ifdef POCKETBOOK_FW6
    case EVT_FOREGROUND:
        if (auto *reader = CRPocketBookDocView::instance)
            reader->readingTimeForeground(true);
        if (!isStandByMode) {
            OTA_backgroundActive(true); setFrontlightStatusActive(true);
#ifdef BACKGROUND_CACHE_FILE_CREATION
            CRPocketBookWindowManager::instance->scheduleCacheSwap();
#endif
        }
        break;
    case EVT_HIDE:
#endif
    case EVT_BACKGROUND:
#ifdef POCKETBOOK_FW6
        if (auto *reader = CRPocketBookDocView::instance)
            reader->readingTimeForeground(false);
#endif
#if !defined(POCKETBOOK_PRO_PRO2)
        CRPocketBookQuickMenuWindow::DiscardPagePreview();
#endif
        CRPocketBookSearchWindow::cancelActiveSearch();
        if (CRPocketBookDocView::instance) {
            CRPocketBookDocView::instance->cancelPausedRotation();
            CRPocketBookDocView::instance->dismissTouchFeedback();
        }
#ifdef POCKETBOOK_FW6
        pbCancelBrowser(false);
        pbCancelDictionaryDownload(false);
        OTA_backgroundActive(false);
        setFrontlightStatusActive(false);
#ifdef BACKGROUND_CACHE_FILE_CREATION
        CRPocketBookWindowManager::instance->cancelCacheSwap();
#endif
#endif
#ifdef POCKETBOOK_FW6
        ClearTimer(readerCheckpointTimer);
        SetSaveStateTimer();
#else
        SetWeakTimer("SaveStateTimer", SetSaveStateTimer, 500);
#endif
        stopStandByTimer();
        break;
#endif
    case EVT_EXIT:
#ifdef POCKETBOOK_FW6
        if (auto *reader = CRPocketBookDocView::instance)
            reader->readingTimeForeground(false);
        pbCancelBrowser();
        pbCancelDictionaryDownload();
        ClearTimer(readerCheckpointTimer);
        OTA_backgroundActive(false);
        setFrontlightStatusActive(false);
#ifdef BACKGROUND_CACHE_FILE_CREATION
        CRPocketBookWindowManager::instance->cancelCacheSwap();
#endif
#endif
        exiting = true;
        stopStandByTimer();
#ifdef POCKETBOOK_PRO
        ClearTimer(SetSaveStateTimer);
#endif
        if (CRPocketBookWindowManager::instance->getWindowCount() != 0)
            CRPocketBookWindowManager::instance->closeAllWindows();
        ShutdownCREngine();
        break;
    case EVT_PREVPAGE:
        CRPocketBookWindowManager::instance->postCommand(DCMD_PAGEUP, 0);
        process_events = true;
        restartStandByTimer();
        break;
    case EVT_NEXTPAGE:
        CRPocketBookWindowManager::instance->postCommand(DCMD_PAGEDOWN, 0);
        process_events = true;
        restartStandByTimer();
        break;
    case EVT_ORIENTATION:
        CRPocketBookDocView::instance->onAutoRotation(par1);
        restartStandByTimer();
        break;
    case EVT_KEYPRESS:
        if (par1 == KEY_POWER) {
            return 0;
        }
        if (CRPocketBookWindowManager::instance->hasKeyMapping(par1, KEY_FLAG_LONG_PRESS) < 0) {
            CRPocketBookWindowManager::instance->onKeyPressed(par1, 0);
            process_events = true;
            keyPressed = par1;
        } else
            keyPressed = -1;
        ret = 1;
        restartStandByTimer();
        break;
    case EVT_KEYREPEAT:
    case EVT_KEYRELEASE:
        if (par1 == KEY_POWER) {
            return 0;
        }
        if (keyPressed == par1) {
            keyPressed = -1;
            break;
        }
        if (type == EVT_KEYRELEASE) {
            if (par2 == 0)
                CRPocketBookWindowManager::instance->onKeyPressed(par1, 0);
            else
                CRPocketBookWindowManager::instance->postCommand(PB_CMD_REPEAT_FINISH, 0);
        } else if (type == EVT_KEYREPEAT) {
            int cmd = CRPocketBookWindowManager::instance->hasKeyMapping(par1, KEY_FLAG_LONG_PRESS);
            if (par2 == 1 || (par2 > 1 && commandCanRepeat(cmd)))
                CRPocketBookWindowManager::instance->onKeyPressed(par1, KEY_FLAG_LONG_PRESS);
        }
        process_events = true;
        keyPressed = -1;
        ret = 1;
        restartStandByTimer();
        break;
    case EVT_SNAPSHOT:
        CRPocketBookScreen::instance->MakeSnapShot();
        restartStandByTimer();
        break;
    case EVT_POINTERDOWN:
    case EVT_POINTERUP:
    // case EVT_POINTERMOVE:
#ifdef EVT_POINTERDRAG
    case EVT_POINTERDRAG:
#endif
    case EVT_POINTERLONG:
#if defined(POCKETBOOK_PRO) && !defined(POCKETBOOK_PRO_PRO2) && !defined(POCKETBOOK_FW6)
    case EVT_MTSYNC:
#endif
        CRPocketBookWindowManager::instance->onTouch(par1, par2, getTouchEventType(type));
        process_events = true;
        restartStandByTimer();
        break;
#ifdef POCKETBOOK_FW6
    case EVT_MTSYNC:
        // These parameters describe a frame, not coordinates: bypass hit testing.
        if (CRPocketBookWindowManager::instance->getTopVisibleWindow() == main_win)
            CRPocketBookDocView::instance->onMultitouchFrame(par1, par2);
        process_events = true;
        restartStandByTimer();
        break;
#endif
    case EVT_INIT:
        SetPanelType(1);
        pbCrFontSize = round(PanelHeight()*0.32);
        pbCrFontAA = OpenFont(DEFAULTFONT, pbCrFontSize, 1);
        pbCrFont = OpenFont(DEFAULTFONT, pbCrFontSize, 0);
        SetPanelType(0);
        need_save_cover = true;
        break;
    default:
        break;
    }
    if (process_events)
        CRPocketBookWindowManager::instance->processPostedEvents();
#ifdef POCKETBOOK_FW6
    if (type != EVT_HIDE && type != EVT_BACKGROUND && type != EVT_EXIT) {
        scheduleReaderCheckpoint();
        schedulePagePrefetch();
        scheduleCoverPreparation();
    }
#endif
    return ret;
}

const char* TR(const char *label)
{
    const char* tr = GetLangText(const_cast<char*> (label));
    CRLog::trace("Translation for %s is %s", label, tr);
    return tr;
}

#if defined(POCKETBOOK_PRO) && !defined(POCKETBOOK_PRO_PRO2)
void drawTemporaryZoom() {

    // Hide system panel
    hideSystemPanel(true);

    int zoom = min(max(main_win->getDocView()->getFontSize() + int((fingersDistance.current - fingersDistance.start)/40), 16), 150);

    FillArea(ScreenWidth()/2/2-1, 0, ScreenWidth()/2+2, 51, 0x00000000);
    FillArea(ScreenWidth()/2/2, 0, ScreenWidth()/2, 50, 0x00FFFFFF);

    SetFont(pbCrFont, 0x00000000);
    DrawString(ScreenWidth()/2-30, 10, UnicodeToUtf8(lString32::itoa(zoom)).c_str());
    PartialUpdateBW(ScreenWidth()/2/2-1, 0, ScreenWidth()/2+2, 51);

    // return;

    // std::clock_t now = std::clock();
    // if( 1000.0 * (now - last_drawTemporaryZoom) / CLOCKS_PER_SEC < 160 ) {
    //     return;
    // }
    // last_drawTemporaryZoom = now;

    // // Hide system panel
    // hideSystemPanel(true);

    // // Fingers dragged distance
    // float distance = fingersDistance.current - fingersDistance.start;
    // float absDistance = distance<0 ? 0-distance : distance;

    // // Pixels zoom
    // int zoomX, zoomY, zoomXoffset, zoomYoffset;
    // if( ScreenWidth() < ScreenHeight() ) {
    //     zoomY = absDistance;
    //     zoomX = int(ScreenWidth() * absDistance / ScreenHeight());
    // }
    // else {
    //     zoomY = int(ScreenHeight() * absDistance / ScreenWidth());
    //     zoomX = absDistance;
    // }
    // zoomXoffset = int(zoomX/2);
    // zoomYoffset = int(zoomY/2);

    // FillArea(0, 0, ScreenWidth()/2, ScreenHeight()/2, 0x00FFFFFF);

    // int y = 10;

    // DrawString(10, y, UnicodeToUtf8(U"finger1.start.x = " + lString32::itoa(int(finger1.start.x))).c_str()); y += 30;
    // DrawString(10, y, UnicodeToUtf8(U"finger1.start.y = " + lString32::itoa(int(finger1.start.y))).c_str()); y += 30;
    // DrawString(10, y, UnicodeToUtf8(U"finger2.start.x = " + lString32::itoa(int(finger2.start.x))).c_str()); y += 30;
    // DrawString(10, y, UnicodeToUtf8(U"finger2.start.y = " + lString32::itoa(int(finger2.start.y))).c_str()); y += 30;
    // DrawString(10, y, UnicodeToUtf8(U"finger1.current.x = " + lString32::itoa(int(finger1.current.x))).c_str()); y += 30;
    // DrawString(10, y, UnicodeToUtf8(U"finger1.current.y = " + lString32::itoa(int(finger1.current.y))).c_str()); y += 30;
    // DrawString(10, y, UnicodeToUtf8(U"finger2.current.x = " + lString32::itoa(int(finger2.current.x))).c_str()); y += 30;
    // DrawString(10, y, UnicodeToUtf8(U"finger2.current.y = " + lString32::itoa(int(finger2.current.y))).c_str()); y += 30;
    // DrawString(10, y, UnicodeToUtf8(U"distance = " + lString32::itoa(int(distance))).c_str()); y += 30;
    // DrawString(10, y, UnicodeToUtf8(U"absDistance = " + lString32::itoa(int(absDistance))).c_str()); y += 30;
    // DrawString(10, y, UnicodeToUtf8(U"zoomX = " + lString32::itoa(int(zoomX))).c_str()); y += 30;
    // DrawString(10, y, UnicodeToUtf8(U"zoomY = " + lString32::itoa(int(zoomY))).c_str()); y += 30;
    // DrawString(10, y, UnicodeToUtf8(U"zoomXoffset = " + lString32::itoa(int(zoomXoffset))).c_str()); y += 30;
    // DrawString(10, y, UnicodeToUtf8(U"zoomYoffset = " + lString32::itoa(int(zoomYoffset))).c_str()); y += 30;

    // // Update screen
    // PartialUpdateBW(0, 0, ScreenWidth(), ScreenHeight());

    // return;

    // // Clear screen
    // FillArea(0, 0, ScreenWidth(), ScreenHeight(), 0x00FFFFFF);

    // // Zoom in
    // if( distance > 0 ) {

    //     // Create stretched image
    //     ibitmap * stretchedImage = BitmapStretchCopy(
    //         // Source image
    //         screenshot,
    //         // Image part
    //         zoomXoffset, zoomYoffset, ScreenWidth()-zoomX, ScreenHeight()-zoomY,
    //         // Stretched size
    //         ScreenWidth(), ScreenHeight()
    //         );

    //     // Draw image
    //     DrawBitmap(0, 0, stretchedImage);

    //     // Free memory
    //     free(stretchedImage);
    // }

    // // Zoom out
    // else {

    //     // Create stretched image
    //     ibitmap * stretchedImage = BitmapStretchCopy(
    //         // Source image
    //         screenshot,
    //         // Image part
    //         0, 0, ScreenWidth(), ScreenHeight(),
    //         // Stretched size
    //         ScreenWidth()-zoomX, ScreenHeight()-zoomY
    //         );

    //     // Draw image
    //     DrawBitmap(zoomXoffset, zoomYoffset, stretchedImage);

    //     // Free memory
    //     free(stretchedImage);
    // }

    // // Update screen
    // PartialUpdateBW(0, 0, ScreenWidth(), ScreenHeight());
}
#endif

void exitApp() {
    exiting = false;
    if( CRPocketBookDocView::instance ) {
        CRPocketBookDocView::instance->closing();
    }
    else {
        free(standByImage);
        CloseFont(pbCrFontAA);
        CloseFont(pbCrFont);
        CloseApp();
    }
}

#ifdef POCKETBOOK_PRO_FW5

void setCustomSystemTheme() {

    CRLog::trace("setCustomSystemTheme()");
    if( max(ScreenWidth(), ScreenHeight()) < 1000 )
        return;

    CRLog::trace("setCustomSystemTheme(): GetGlobalConfig");
    iconfig *gcfg = OpenConfig(const_cast<char *>(GLOBALCONFIGFILE), NULL);

    CRLog::trace("setCustomSystemTheme(): ReadString");
    const char *currentTheme = ReadString(gcfg, "theme", "Line");

    CRLog::trace("setCustomSystemTheme(): if");
    if( strcmp(currentTheme, "Line") == 0 ) {
        bool ok = true;
        CRLog::trace("setCustomSystemTheme(): if: access");
        if( !(access( USERTHEMESPATH"/LineCustom.pbt", F_OK ) != -1) &&
            access( USERDATA"/share/cr3/systemtheme/LineCustom.pbt", F_OK ) != -1 )
        {
            CRLog::trace("setCustomSystemTheme(): if: access: copy");
            copy_file(
                USERDATA"/share/cr3/systemtheme/LineCustom.pbt",
                USERTHEMESPATH"/LineCustom.pbt"
                );
            CRLog::trace("setCustomSystemTheme(): if: access: ok?");
            ok = access( USERTHEMESPATH"/LineCustom.pbt", F_OK ) != -1;
        }
        CRLog::trace("setCustomSystemTheme(): if: ok");
        if( ok ) {
            CRLog::trace("setCustomSystemTheme(): if: ok: WriteString");
            WriteString(gcfg, "theme", "LineCustom");
            CRLog::trace("setCustomSystemTheme(): if: ok: SaveConfig");
            SaveConfig(gcfg);
            CRLog::trace("setCustomSystemTheme(): if: ok: CloseConfig");
            CloseConfig(gcfg);
            CRLog::trace("setCustomSystemTheme(): if: ok: NotifyConfigChanged");
            NotifyConfigChanged();

            CRLog::trace("setCustomSystemTheme(): if: ok: message");
            Message(ICON_INFORMATION, const_cast<char*>("CR3"), _("Custom system theme applied. CR3 will now restart."), 3000);

            // Mark the required restart
            CRLog::trace("setCustomSystemTheme(): if: ok: mark restart");
            FILE *marker;
            char buffer[2] = "x";
            marker = fopen(OTA_RESTART_MARK, "wb");
            fwrite(buffer, 1, 1, marker);
            fclose(marker);

            // Show hour glass
            CRLog::trace("setCustomSystemTheme(): if: ok: hourglass");
            #ifdef POCKETBOOK_PRO_FW5
            ShowPureHourglassForce();
            #elif !defined(POCKETBOOK_PRO_PRO2)
            ShowHourglassForce();
            #endif
            CRLog::trace("setCustomSystemTheme(): if: ok: PartialUpdate");
            PartialUpdate(0, 0, ScreenWidth(), ScreenHeight());

            // Exit
            CRLog::trace("setCustomSystemTheme(): if: ok: exitApp");
            exitApp();
        }
    }
    else {
        CRLog::trace("setCustomSystemTheme(): else: CloseConfigNoSave");
        CloseConfigNoSave(gcfg);
    }
    CRLog::trace("setCustomSystemTheme(): done");
}

void removeCustomSystemTheme() {

    CRLog::trace("removeCustomSystemTheme()");
    if( max(ScreenWidth(), ScreenHeight()) < 1000 )
        return;

    CRLog::trace("removeCustomSystemTheme(): GetGlobalConfig");
    iconfig *gcfg = OpenConfig(const_cast<char *>(GLOBALCONFIGFILE), NULL);

    CRLog::trace("removeCustomSystemTheme(): ReadString");
    const char *currentTheme = ReadString(gcfg, "theme", "Line");

    CRLog::trace("removeCustomSystemTheme(): if");
    if( strcmp(currentTheme, "LineCustom") == 0 ) {

        CRLog::trace("removeCustomSystemTheme(): if: access");
        if( access( USERTHEMESPATH"/LineCustom.pbt", F_OK ) != -1 ) {
            CRLog::trace("removeCustomSystemTheme(): if: access: unlink");
            iv_unlink(USERTHEMESPATH"/LineCustom.pbt");
        }

        CRLog::trace("removeCustomSystemTheme(): if: ok: WriteString");
        WriteString(gcfg, "theme", "Line");
        CRLog::trace("removeCustomSystemTheme(): if: ok: SaveConfig");
        SaveConfig(gcfg);
        CRLog::trace("removeCustomSystemTheme(): if: ok: CloseConfig");
        CloseConfig(gcfg);
        CRLog::trace("removeCustomSystemTheme(): if: ok: NotifyConfigChanged");
        NotifyConfigChanged();

        CRLog::trace("removeCustomSystemTheme(): if: ok: message");
        Message(ICON_INFORMATION, const_cast<char*>("CR3"), _("Restored default system theme. CR3 will now restart."), 3000);

        // Mark the required restart
        CRLog::trace("removeCustomSystemTheme(): if: ok: mark restart");
        FILE *marker;
        char buffer[2] = "x";
        marker = fopen(OTA_RESTART_MARK, "wb");
        fwrite(buffer, 1, 1, marker);
        fclose(marker);

        // Show hour glass
        CRLog::trace("removeCustomSystemTheme(): if: ok: hourglass");
        #ifdef POCKETBOOK_PRO_FW5
        ShowPureHourglassForce();
        #elif !defined(POCKETBOOK_PRO_PRO2)
        ShowHourglassForce();
        #endif
        CRLog::trace("removeCustomSystemTheme(): if: ok: PartialUpdate");
        PartialUpdate(0, 0, ScreenWidth(), ScreenHeight());

        // Exit
        CRLog::trace("removeCustomSystemTheme(): if: ok: exitApp");
        exitApp();
    }
    else {
        CRLog::trace("removeCustomSystemTheme(): else: CloseConfigNoSave");
        CloseConfigNoSave(gcfg);
    }
    CRLog::trace("removeCustomSystemTheme(): done");
}

#endif

bool showPagesTilChapterEnd() {
    return CRPocketBookDocView::instance->getProps()->getBoolDef(PROP_SHOW_CHAPTER_PAGES_REMAIN, false);
}
bool showChapterMarks() {
    return CRPocketBookDocView::instance->getProps()->getBoolDef(PROP_STATUS_CHAPTER_MARKS, true);
}
bool fontAntiAliasingActivated() {
    return CRPocketBookDocView::instance->getProps()->getIntDef(PROP_FONT_ANTIALIASING, 2) != 0;
}

#ifdef POCKETBOOK_PRO
bool canUseNewTouchToc() {
    return
        QueryTouchpanel() != 0 &&
        max(ScreenWidth(), ScreenHeight()) > 800 &&
        (
            pbSkinFileName == lString32("pb626fw5.cr3skin") ||
            pbSkinFileName == lString32("pb631fw5.cr3skin")
            );
}
#endif

#if defined(POCKETBOOK_PRO) && !defined(POCKETBOOK_PRO_PRO2)
void getInkviewFeatures() {
    void *handle;

    if ((handle = dlopen("libinkview.so", RTLD_LAZY))) {

        // Get pointers
        *(void **) (&inkview_GetTouchInfo) = dlsym(handle, "GetTouchInfo");

        #ifdef POCKETBOOK_PRO_FW5
        *(void **) (&inkview_GetFrontlightColor) = dlsym(handle, "GetFrontlightColor");
        *(void **) (&inkview_SetFrontlightColor) = dlsym(handle, "SetFrontlightColor");
        gotFrontLightColor = inkview_GetFrontlightColor && inkview_SetFrontlightColor;
        #endif

        // Close lib
        dlclose(handle);
    } else {
        inkview_GetTouchInfo       = NULL;

        #ifdef POCKETBOOK_PRO_FW5
        inkview_GetFrontlightColor = NULL;
        inkview_SetFrontlightColor = NULL;
        #endif
    }
}

#endif

#ifdef POCKETBOOK_FW6
static void startupFaultHandler(int sig, siginfo_t *info, void *context) {
    const ucontext_t *uc = static_cast<const ucontext_t *>(context);
    char message[192];
    int length = snprintf(message, sizeof(message),
        "[cr3-fw6-r5] signal=%d address=%p pc=0x%08lx lr=0x%08lx\n",
        sig, info->si_addr, uc->uc_mcontext.arm_pc, uc->uc_mcontext.arm_lr);
    if (length > 0 && length < static_cast<int>(sizeof(message)))
        write(STDERR_FILENO, message, length);
    _exit(128 + sig);
}
static void installStartupFaultHandler() {
    struct sigaction action = {};
    sigemptyset(&action.sa_mask);
    action.sa_sigaction = startupFaultHandler;
    action.sa_flags = SA_SIGINFO | SA_RESETHAND;
    sigaction(SIGSEGV, &action, NULL);
    sigaction(SIGBUS, &action, NULL);
    sigaction(SIGABRT, &action, NULL);
}
#endif
int main(int argc, char **argv)
{
#ifdef POCKETBOOK_FW6
    startupPerfStart = LVPerfScope::timestamp();
    fprintf(stderr, "[cr3-fw6-r5] main entered, argc=%d\n", argc);
    fprintf(stderr, "[cr3] CREngine %s (%s)\n", CR_ENGINE_VERSION, CR_ENGINE_BUILD_DATE);
#endif
    forcePartialBwUpdates = false;
    forcePartialUpdates = false;
    forceFullUpdates = false;
    useDeveloperFeatures = access( PB_DEV_MARKER, F_OK ) != -1;
    last_drawTemporaryZoom = std::clock();
    pbfirmware::Version firmwareVersion;
    if (pbfirmware::parse(GetSoftwareVersion(), firmwareVersion)) {
        fw_major = firmwareVersion.major;
        fw_minor = firmwareVersion.minor;
    }

    #if defined(POCKETBOOK_PRO) && !defined(POCKETBOOK_PRO_PRO2)
    getInkviewFeatures();
    #endif

#ifdef POCKETBOOK_FW6
    fprintf(stderr, "[cr3-fw6-r5] opening InkView screen\n");
#endif
    OpenScreen();
#ifdef POCKETBOOK_FW6
    installStartupFaultHandler();
    fprintf(stderr, "[cr3-fw6-r5] screen ready\n");
    fprintf(stderr, "[cr3] device=%s firmware=%s\n",
            GetDeviceModel() ? GetDeviceModel() : "(unknown)",
            GetSoftwareVersion() ? GetSoftwareVersion() : "(unknown)");
    fprintf(stderr, "[cr3] selected firmware API=%u\n", pbfirmware::apiLevel(GetSoftwareVersion()));
#endif
    if (argc < 2 || strlen(argv[1]) == 0 ) {
        CRPocketBookGlobals startupGlobals(argv[0]);
        Message(ICON_WARNING,  const_cast<char*>("CoolReader"), const_cast<char*>(_("No book to open!")), 2000);
        printf("No book to open!\n");
        return 1;
    }
#ifdef POCKETBOOK_FW6
    fprintf(stderr, "[cr3-fw6-r5] initializing document: %s\n", argv[1]);
#endif
    if (!InitDoc(argv[0], argv[1])) {
        Message(ICON_WARNING,  const_cast<char*>("CoolReader"), const_cast<char*>("@Cant_open_file"), 2000);
        return 2;
    }
#ifdef POCKETBOOK_FW6
    fprintf(stderr, "[cr3-fw6-r5] document ready, header_font=%p\n", (void *)header_font);
    if (header_font)
        header_font->color = WHITE;
    if (CRLog::getLogLevel() != CRLog::LL_WARN)
        CRLog::setLogLevel(CRLog::LL_WARN);
    fprintf(stderr, "[cr3-fw6-r5] entering InkView event loop\n");
#else
    header_font->color = WHITE;
#endif
    InkViewMain(main_handler);
    return 0;
}
