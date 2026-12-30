//
// C++ Interface: settings
//
// Description:
//
//
// Author: Vadim Lopatin <vadim.lopatin@coolreader.org>, (C) 2008
//
// Copyright: See COPYING file that comes with this distribution
//
//
#ifndef MAINWND_H_INCLUDED
#define MAINWND_H_INCLUDED

#include <crengine.h>
#include <crgui.h>
#include <crtrace.h>
#include <inkview.h>
#include "fsmenu.h"
#include "settings.h"
#include "readingstate.h"
#ifdef POCKETBOOK_PRO
    #include "pb_toc.h"
#endif
#include "t9encoding.h"

#ifndef WITH_DICT
#define WITH_DICT
#endif


#include "viewdlg.h"

#if defined(_WIN32) || !defined(CR_USE_XCB)

//define key codes here
#define XK_Return   0xFF0D
#define XK_Up       0xFF52
#define XK_Down     0xFF54
#define XK_Escape   0xFF1B
#define XK_KP_Add   0xffab 
#define XK_KP_Subtract 0xffad
#define XK_Left     0xFF51
#define XK_Right    0xFF53
#define XK_Prior    0xFF55
#define XK_Next     0xFF56	
#define XK_KP_Enter 0xFF8D
#define XK_Menu	    0xFF67
#define XF86XK_RotateWindows    0x1008FF74
#define XF86XK_Search           0x1008FF1B
#define XF86XK_AudioPlay        0x1008FF14

#else

//use standard X11 key defs
#define XK_MISCELLANY
#include <X11/keysymdef.h>
#include <X11/XF86keysym.h>

#endif

#define MAIN_MENU_COMMANDS_START 200
// don't forget to update keydefs.ini after editing of CRMainMenuCmd
enum CRMainMenuCmd
{
    MCMD_BEGIN = MAIN_MENU_COMMANDS_START,
    MCMD_QUIT,
    MCMD_MAIN_MENU,
    MCMD_GO_PAGE,
    MCMD_GO_PAGE_APPLY,
    MCMD_SETTINGS,
    MCMD_SETTINGS_APPLY,
    MCMD_SETTINGS_FONTSIZE,
    MCMD_SETTINGS_ORIENTATION,
    MCMD_GO_LINK,
    MCMD_GO_LINK_APPLY,
    MCMD_LONG_FORWARD,
    MCMD_LONG_BACK,
    MCMD_DICT,
    MCMD_BOOKMARK_LIST,
    MCMD_RECENT_BOOK_LIST,
    MCMD_OPEN_RECENT_BOOK,
    MCMD_ABOUT,
    MCMD_CITE,
    MCMD_SEARCH,
    MCMD_SEARCH_FINDFIRST,
    MCMD_DICT_VKEYBOARD,
    MCMD_DICT_FIND,
    MCMD_KBD_NEXTLAYOUT,
    MCMD_KBD_PREVLAYOUT,
    MCMD_HELP,
    MCMD_HELP_KEYS,
    MCMD_SWITCH_TO_RECENT_BOOK,
    MCMD_NEXT_MODE,
    MCMD_PREV_MODE,
    MCMD_BOOKMARK_LIST_GO_MODE,
    MCMD_GO_PERCENT,
    MCMD_GO_PERCENT_APPLY,
    MCMD_CITES_LIST,
    MCMD_SWAP
#ifdef POCKETBOOK_PRO
    ,MCMD_TOC_TOUCH
#endif
};

#ifdef POCKETBOOK_FW6
namespace readingpresets { struct Context; struct Edit; }
#endif

void addPropLine(lString8 &buf, const char *description, const lString32 &value);

class V3DocViewWin : public CRViewDialog, public LVDocViewCallback
{
protected:
    CRPropRef _props;
    CRPropRef _newProps;
    lString32 _dataDir;
    lString32 _settingsFileName;
    lString32 _historyFileName;
    lString8  _css;
    lString32 _dictConfig;
    lString32 _bookmarkDir;
	lString32 _helpFile;
    lString32 _cssDir;
    bool _settingsSaveFailed;
    bool _historySaveFailed;
    CRReadingStateWriter _stateWriter;
    void reportSaveResult(bool saved, bool history);
    virtual bool onHistorySaveStateChanged(bool) { return false; }
    time_t _loadFileStart;
    lString32 _fileName;
    bool _switchingBook = false;
    bool _bookLoadCanceled = false;
    virtual bool canCancelBookLoad() const { return false; }
    bool shouldShowLoadProgress() const;
    virtual void onBookSwitched() {}
    virtual void onBookOpened() {}
#ifdef POCKETBOOK_FW6
    lString32 _readingPresetFile;
    CRPropRef _baseAppearance, _appliedAppearance;
    lString8 _appearanceScope;
    std::shared_ptr<readingpresets::Edit> _presetEdit;
    readingpresets::Context readingPresetContext();
    void resolveReadingAppearance(CRPropRef destination);
    bool commitReadingPresetEdit();
#endif
public:
    bool bookLoadCanceled() const { return _bookLoadCanceled; }
#ifdef POCKETBOOK_FW6
    void setReadingPresetFile(const lString32 &path) { _readingPresetFile = path; }
#endif
    lString32 getBookmarkDir() { return _bookmarkDir; }
    lString32 getBookLanguage();
    void setBookmarkDir( lString32 dir ) { _bookmarkDir = dir; }
    virtual void flush(); // override
    virtual bool loadDocument( lString32 filename );
    bool loadDefaultCover( lString32 filename );
    bool loadCSS( lString32 filename );
    bool loadSettings( lString32 filename );
    bool saveSettings( lString32 filename );
    bool checkpointState(bool exportBookmarks = false);
    bool needsStateRetry() const { return _settingsSaveFailed || _historySaveFailed; }
    bool loadHistory( lString32 filename );
    bool saveHistory( lString32 filename, bool exportBookmarks = true );
    bool loadHistory( LVStreamRef stream );
    bool saveHistory( LVStreamRef stream );
    bool loadDictConfig( lString32 filename );
	bool setHelpFile( lString32 filename );
	lString32 getHelpFile( );
	/// on starting file loading
	virtual void OnLoadFileStart( lString32 filename );
	/// format detection finished
	virtual void OnLoadFileFormatDetected( doc_format_t fileFormat );
	/// file loading is finished successfully - drawCoveTo() may be called there
	virtual void OnLoadFileEnd();
	/// file progress indicator, called with values 0..100
	virtual void OnLoadFileProgress( int percent );
    /// first page is loaded from file an can be formatted for preview
    virtual void OnLoadFileFirstPagesReady();
	/// document formatting started
	virtual void OnFormatStart();
	/// document formatting finished
	virtual void OnFormatEnd();
	/// format progress, called with values 0..100
	virtual void OnFormatProgress( int percent );
	/// file load finiished with error
	virtual void OnLoadFileError( lString32 message );
    /// Override to handle external links
    virtual void OnExternalLink( lString32 url, ldomNode * node );
    virtual void showProgress( lString32 filename, int progressPercent );
    /// returns current properties
    CRPropRef getProps() { return _props; }

    /// sets new properties
    void setProps( CRPropRef props )
    {
        _props = props;
        _docview->propsUpdateDefaults( _props );
    }

    V3DocViewWin( CRGUIWindowManager * wm, lString32 dataDir, bool noDefaultDocument = false );

    void applySettings();

    void showSettingsMenu();

#ifdef POCKETBOOK_PRO
    void showTocTouchMenu(tocentry *toc, int length, int currentPage,
                          const std::vector<lString32> &parents);
#endif

#if CR_INTERNAL_PAGE_ORIENTATION==1 || defined(CR_POCKETBOOK)
    void showOrientationMenu();
#endif

    void showFontSizeMenu();

    void showMainMenu();

    void showBookmarksMenu( bool goMode=false );

    void showCitesMenu();

    void showRecentBooksMenu();

    void openRecentBook( int index );

    void showAboutDialog();

    void showHelpDialog();


    virtual bool onCommand( int command, int params );

    virtual void closing();
};


#endif
