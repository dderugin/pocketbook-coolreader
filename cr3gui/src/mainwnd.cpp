//
// C++ Implementation: settings
//
// Description:
//
//
// Author: Vadim Lopatin <vadim.lopatin@coolreader.org>, (C) 2008
//
// Copyright: See COPYING file that comes with this distribution
//
//

/// define to show only battery
//#define NO_BATTERY_GAUGE 1

#include <stdio.h>
#include <ctype.h>
#include <string.h>
#include <stdio.h>

#ifndef _WIN32
#include <sys/types.h>
#include <sys/stat.h>
#endif

#include "mainwnd.h"


#include <cri18n.h>
#include <cr3version.h>
#include "lvrend.h"

#ifdef WITH_DICT
#include "dictdlg.h"
#endif
#include "numedit.h"
#include "linksdlg.h"
#include "tocdlg.h"
#include "bmkdlg.h"
#include "recentdlg.h"
#include "viewdlg.h"
#include "scrkbd.h"
#include "selnavig.h"

#include "citedlg.h"

#ifdef CR_POCKETBOOK
#include "cr3pocketbook.h"
#include <inkview.h>
#endif


#ifdef POCKETBOOK_FW6
#include "reader_menu.h"
#include "readingpresets.h"
#endif

#define SECONDS_BEFORE_PROGRESS_BAR 2


// uncomment to trace document mem usage during load or format progress
//#define TRACE_DOC_MEM_STATS 1

DECL_DEF_CR_FONT_SIZES;

#define PROGRESS_ICON_FILE lString32("cr3_wait_icon.png")

V3DocViewWin::V3DocViewWin( CRGUIWindowManager * wm, lString32 dataDir, bool noDefaultDocument )
    : CRViewDialog(wm, lString32::empty_str, lString8::empty_str, lvRect(), false, false, noDefaultDocument),
      _dataDir(dataDir), _settingsSaveFailed(false), _historySaveFailed(false), _loadFileStart(0)
{
    CRLog::trace("V3DocViewWin()");
    LVArray<int> sizes( cr_font_sizes, sizeof(cr_font_sizes)/sizeof(int) );
	_fullscreen = true;
    _docview->setShowCover( true );
    _docview->setFontSizes( sizes, true );
    _docview->setCallback( this );
    _props = LVCreatePropsContainer();
    _newProps = _props;
    // TODO: move skin outside
    //lString32 skinfile = _dataDir;
    //LVAppendPathDelimiter( skinfile );
    //skinfile << U"skin";
    //lString8 s8 = UnicodeToLocal( skinfile );
    //CRLog::debug("Skin file is %s", s8.c_str() );
    //loadSkin( skinfile );

#define BATTERY_HEADER \
        "36 19 5 1", \
        "0 c #000000", \
        "X c #000000", \
        "o c #AAAAAA", \
        ". c #FFFFFF", \
        "  c None",


    LVRefVec<LVImageSource> icons;
    static const char * battery8[] = {
        BATTERY_HEADER
        "   .................................",
        "   .0000000000000000000000000000000.",
        "   .0.............................0.",
        "   .0.XXXXXX.XXXXXX.XXXXXX.XXXXXX.0.",
        "....0.XXXXXX.XXXXXX.XXXXXX.XXXXXX.0.",
        ".0000.XXXXXX.XXXXXX.XXXXXX.XXXXXX.0.",
        ".0..0.XXXXXX.XXXXXX.XXXXXX.XXXXXX.0.",
        ".0..0.XXXXXX.XXXXXX.XXXXXX.XXXXXX.0.",
        ".0..0.XXXXXX.XXXXXX.XXXXXX.XXXXXX.0.",
        ".0..0.XXXXXX.XXXXXX.XXXXXX.XXXXXX.0.",
        ".0..0.XXXXXX.XXXXXX.XXXXXX.XXXXXX.0.",
        ".0..0.XXXXXX.XXXXXX.XXXXXX.XXXXXX.0.",
        ".0..0.XXXXXX.XXXXXX.XXXXXX.XXXXXX.0.",
        ".0000.XXXXXX.XXXXXX.XXXXXX.XXXXXX.0.",
        "....0.XXXXXX.XXXXXX.XXXXXX.XXXXXX.0.",
        "   .0.XXXXXX.XXXXXX.XXXXXX.XXXXXX.0.",
        "   .0.............................0.",
        "   .0000000000000000000000000000000.",
        "   .................................",
    };
    static const char * battery7[] = {
        BATTERY_HEADER
        "   .................................",
        "   .0000000000000000000000000000000.",
        "   .0.............................0.",
        "   .0.oooooo.XXXXXX.XXXXXX.XXXXXX.0.",
        "....0.oooooo.XXXXXX.XXXXXX.XXXXXX.0.",
        ".0000.oooooo.XXXXXX.XXXXXX.XXXXXX.0.",
        ".0..0.oooooo.XXXXXX.XXXXXX.XXXXXX.0.",
        ".0..0.oooooo.XXXXXX.XXXXXX.XXXXXX.0.",
        ".0..0.oooooo.XXXXXX.XXXXXX.XXXXXX.0.",
        ".0..0.oooooo.XXXXXX.XXXXXX.XXXXXX.0.",
        ".0..0.oooooo.XXXXXX.XXXXXX.XXXXXX.0.",
        ".0..0.oooooo.XXXXXX.XXXXXX.XXXXXX.0.",
        ".0..0.oooooo.XXXXXX.XXXXXX.XXXXXX.0.",
        ".0000.oooooo.XXXXXX.XXXXXX.XXXXXX.0.",
        "....0.oooooo.XXXXXX.XXXXXX.XXXXXX.0.",
        "   .0.oooooo.XXXXXX.XXXXXX.XXXXXX.0.",
        "   .0.............................0.",
        "   .0000000000000000000000000000000.",
        "   .................................",
    };
    static const char * battery6[] = {
        BATTERY_HEADER
        "   .................................",
        "   .0000000000000000000000000000000.",
        "   .0.............................0.",
        "   .0........XXXXXX.XXXXXX.XXXXXX.0.",
        "....0........XXXXXX.XXXXXX.XXXXXX.0.",
        ".0000........XXXXXX.XXXXXX.XXXXXX.0.",
        ".0..0........XXXXXX.XXXXXX.XXXXXX.0.",
        ".0..0........XXXXXX.XXXXXX.XXXXXX.0.",
        ".0..0........XXXXXX.XXXXXX.XXXXXX.0.",
        ".0..0........XXXXXX.XXXXXX.XXXXXX.0.",
        ".0..0........XXXXXX.XXXXXX.XXXXXX.0.",
        ".0..0........XXXXXX.XXXXXX.XXXXXX.0.",
        ".0..0........XXXXXX.XXXXXX.XXXXXX.0.",
        ".0000........XXXXXX.XXXXXX.XXXXXX.0.",
        "....0........XXXXXX.XXXXXX.XXXXXX.0.",
        "   .0........XXXXXX.XXXXXX.XXXXXX.0.",
        "   .0.............................0.",
        "   .0000000000000000000000000000000.",
        "   .................................",
    };
    static const char * battery5[] = {
        BATTERY_HEADER
        "   .................................",
        "   .0000000000000000000000000000000.",
        "   .0.............................0.",
        "   .0........oooooo.XXXXXX.XXXXXX.0.",
        "....0........oooooo.XXXXXX.XXXXXX.0.",
        ".0000........oooooo.XXXXXX.XXXXXX.0.",
        ".0..0........oooooo.XXXXXX.XXXXXX.0.",
        ".0..0........oooooo.XXXXXX.XXXXXX.0.",
        ".0..0........oooooo.XXXXXX.XXXXXX.0.",
        ".0..0........oooooo.XXXXXX.XXXXXX.0.",
        ".0..0........oooooo.XXXXXX.XXXXXX.0.",
        ".0..0........oooooo.XXXXXX.XXXXXX.0.",
        ".0..0........oooooo.XXXXXX.XXXXXX.0.",
        ".0000........oooooo.XXXXXX.XXXXXX.0.",
        "....0........oooooo.XXXXXX.XXXXXX.0.",
        "   .0........oooooo.XXXXXX.XXXXXX.0.",
        "   .0.............................0.",
        "   .0000000000000000000000000000000.",
        "   .................................",
    };
    static const char * battery4[] = {
        BATTERY_HEADER
        "   .................................",
        "   .0000000000000000000000000000000.",
        "   .0.............................0.",
        "   .0...............XXXXXX.XXXXXX.0.",
        "....0...............XXXXXX.XXXXXX.0.",
        ".0000...............XXXXXX.XXXXXX.0.",
        ".0..0...............XXXXXX.XXXXXX.0.",
        ".0..0...............XXXXXX.XXXXXX.0.",
        ".0..0...............XXXXXX.XXXXXX.0.",
        ".0..0...............XXXXXX.XXXXXX.0.",
        ".0..0...............XXXXXX.XXXXXX.0.",
        ".0..0...............XXXXXX.XXXXXX.0.",
        ".0..0...............XXXXXX.XXXXXX.0.",
        ".0000...............XXXXXX.XXXXXX.0.",
        "....0...............XXXXXX.XXXXXX.0.",
        "   .0...............XXXXXX.XXXXXX.0.",
        "   .0.............................0.",
        "   .0000000000000000000000000000000.",
        "   .................................",
    };
    static const char * battery3[] = {
        BATTERY_HEADER
        "   .................................",
        "   .0000000000000000000000000000000.",
        "   .0.............................0.",
        "   .0...............oooooo.XXXXXX.0.",
        "....0...............oooooo.XXXXXX.0.",
        ".0000...............oooooo.XXXXXX.0.",
        ".0..0...............oooooo.XXXXXX.0.",
        ".0..0...............oooooo.XXXXXX.0.",
        ".0..0...............oooooo.XXXXXX.0.",
        ".0..0...............oooooo.XXXXXX.0.",
        ".0..0...............oooooo.XXXXXX.0.",
        ".0..0...............oooooo.XXXXXX.0.",
        ".0..0...............oooooo.XXXXXX.0.",
        ".0000...............oooooo.XXXXXX.0.",
        "....0...............oooooo.XXXXXX.0.",
        "   .0...............oooooo.XXXXXX.0.",
        "   .0.............................0.",
        "   .0000000000000000000000000000000.",
        "   .................................",
    };
    static const char * battery2[] = {
        BATTERY_HEADER
        "   .................................",
        "   .0000000000000000000000000000000.",
        "   .0.............................0.",
        "   .0......................XXXXXX.0.",
        "....0......................XXXXXX.0.",
        ".0000......................XXXXXX.0.",
        ".0..0......................XXXXXX.0.",
        ".0..0......................XXXXXX.0.",
        ".0..0......................XXXXXX.0.",
        ".0..0......................XXXXXX.0.",
        ".0..0......................XXXXXX.0.",
        ".0..0......................XXXXXX.0.",
        ".0..0......................XXXXXX.0.",
        ".0000......................XXXXXX.0.",
        "....0......................XXXXXX.0.",
        "   .0......................XXXXXX.0.",
        "   .0.............................0.",
        "   .0000000000000000000000000000000.",
        "   .................................",
    };
    static const char * battery1[] = {
        BATTERY_HEADER
        "   .................................",
        "   .0000000000000000000000000000000.",
        "   .0.............................0.",
        "   .0......................oooooo.0.",
        "....0......................oooooo.0.",
        ".0000......................oooooo.0.",
        ".0..0......................oooooo.0.",
        ".0..0......................oooooo.0.",
        ".0..0......................oooooo.0.",
        ".0..0......................oooooo.0.",
        ".0..0......................oooooo.0.",
        ".0..0......................oooooo.0.",
        ".0..0......................oooooo.0.",
        ".0000......................oooooo.0.",
        "....0......................oooooo.0.",
        "   .0......................oooooo.0.",
        "   .0.............................0.",
        "   .0000000000000000000000000000000.",
        "   .................................",
    };
    static const char * battery0[] = {
        BATTERY_HEADER
        "   .................................",
        "   .0000000000000000000000000000000.",
        "   .0.............................0.",
        "   .0.............................0.",
        "....0.............................0.",
        ".0000.............................0.",
        ".0..0.............................0.",
        ".0..0.............................0.",
        ".0..0.............................0.",
        ".0..0.............................0.",
        ".0..0.............................0.",
        ".0..0.............................0.",
        ".0..0.............................0.",
        ".0000.............................0.",
        "....0.............................0.",
        "   .0.............................0.",
        "   .0.............................0.",
        "   .0000000000000000000000000000000.",
        "   .................................",
    };
    static const char * battery_charge[] = {
        BATTERY_HEADER
        "   .................................",
        "   .0000000000000000000000000000000.",
        "   .0.............................0.",
        "   .0.............................0.",
        "....0.............................0.",
        ".0000.............................0.",
        ".0..0................XX...........0.",
        ".0..0...............XXXXX.........0.",
        ".0..0..XXXX........XXXXXXXX.......0.",
        ".0..0....XXXXXX...XXXX...XXXXX....0.",
        ".0..0.......XXXXXXXXX.......XXXX..0.",
        ".0..0.........XXXXXX..............0.",
        ".0..0............XX...............0.",
        ".0000.............................0.",
        "....0.............................0.",
        "   .0.............................0.",
        "   .0.............................0.",
        "   .0000000000000000000000000000000.",
        "   .................................",
    };
    static const char * battery_frame[] = {
        BATTERY_HEADER
        "   .................................",
        "   .0000000000000000000000000000000.",
        "   .0.............................0.",
        "   .0.............................0.",
        "....0.............................0.",
        ".0000.............................0.",
        ".0..0.............................0.",
        ".0..0.............................0.",
        ".0..0.............................0.",
        ".0..0.............................0.",
        ".0..0.............................0.",
        ".0..0.............................0.",
        ".0..0.............................0.",
        ".0000.............................0.",
        "....0.............................0.",
        "   .0.............................0.",
        "   .0.............................0.",
        "   .0000000000000000000000000000000.",
        "   .................................",
    };
    icons.add( LVCreateXPMImageSource( battery_charge ) );
//#ifdef NO_BATTERY_GAUGE
//    icons.add( LVCreateXPMImageSource( battery_frame ) );
//#else
    icons.add( LVCreateXPMImageSource( battery0 ) );
    icons.add( LVCreateXPMImageSource( battery1 ) );
    icons.add( LVCreateXPMImageSource( battery2 ) );
    icons.add( LVCreateXPMImageSource( battery3 ) );
    icons.add( LVCreateXPMImageSource( battery4 ) );
    icons.add( LVCreateXPMImageSource( battery5 ) );
    icons.add( LVCreateXPMImageSource( battery6 ) );
    icons.add( LVCreateXPMImageSource( battery7 ) );
    icons.add( LVCreateXPMImageSource( battery8 ) );
//#endif
    icons.add( LVCreateXPMImageSource( battery_frame ) );
    _docview->setBatteryIcons( icons );
    _wm->setBatteryIcons(icons);
    setAccelerators( _wm->getAccTables().get("main") );
}

/// on starting file loading
void V3DocViewWin::OnLoadFileStart( lString32 filename )
{
    _loadFileStart = time((time_t)0);
}

bool V3DocViewWin::shouldShowLoadProgress() const
{
    return time(nullptr) - _loadFileStart >= SECONDS_BEFORE_PROGRESS_BAR;
}

/// format detection finished
void V3DocViewWin::OnLoadFileFormatDetected( doc_format_t fileFormat )
{
    CRLog::trace("OnLoadFileFormatDetected(%d)", (int)fileFormat);
    lString32 filename;

    lString32 dir = LVExtractPath(_fileName);

    int fb2Pos = _fileName.pos(lString32(U".fb2"));
    if (fb2Pos < 0)
        filename = dir + LVExtractFilenameWithoutExtension(_fileName);
    else
        filename = _fileName.substr(0, fb2Pos);
    filename += U".css";
    if (!loadCSS(filename)) {
        switch ( fileFormat ) {
        case doc_format_txt:
            filename = "txt.css";
            break;
        case doc_format_rtf:
            filename = "rtf.css";
            break;
        case doc_format_epub:
            filename = "epub.css";
            break;
        case doc_format_html:
            filename = "htm.css";
            break;
        case doc_format_chm:
            filename = "chm.css";
            break;
        case doc_format_doc:
            filename = "doc.css";
            break;
        default:
            filename = U"fb2.css"
            ;
        }

        CRLog::debug( "CSS file to load: %s", UnicodeToUtf8(filename).c_str() );
        if (LVFileExists(dir + filename)) {
            loadCSS( dir + filename );
        } else if (_cssDir.length() <= 0) {
            CRLog::debug("_cssDir is empty");
        } else if ( LVFileExists( _cssDir + filename ) ) {
            loadCSS( _cssDir + filename );
        } else if ( LVFileExists( _cssDir + "fb2.css" ) ) {
            loadCSS( _cssDir + "fb2.css" );
        }
    }
}

/// file loading is finished successfully - drawCoveTo() may be called there
void V3DocViewWin::OnLoadFileEnd()
{
}

/// file progress indicator, called with values 0..100
void V3DocViewWin::OnLoadFileProgress( int percent )
{
    CRLog::trace("OnLoadFileProgress(%d)", percent);
    time_t t = time((time_t)0);
    if ( t - _loadFileStart >= SECONDS_BEFORE_PROGRESS_BAR ) {
        showProgress(PROGRESS_ICON_FILE, 10+percent/2);
#ifdef TRACE_DOC_MEM_STATS
        _docview->getDocument()->dumpStatistics();
#endif
    }
}

/// document formatting started
void V3DocViewWin::OnFormatStart()
{
    time_t t = time((time_t)0);
    if ( t - _loadFileStart >= SECONDS_BEFORE_PROGRESS_BAR )
        showProgress(PROGRESS_ICON_FILE, 60);
}

/// document formatting finished
void V3DocViewWin::OnFormatEnd()
{
    time_t t = time((time_t)0);
    if ( t - _loadFileStart >= SECONDS_BEFORE_PROGRESS_BAR )
        showProgress(PROGRESS_ICON_FILE, 100);
    // Background cache file saving is disabled when _docview->updateCache(infinite) is called here.
    // To implement background cache file saving, schedule on Idle state following task:
    // in each idle cycle call _docview->updateCache(timeOut) while it returns CR_TIMEOUT
#ifndef BACKGROUND_CACHE_FILE_CREATION
    _docview->updateCache();
#endif
}

/// format progress, called with values 0..100
void V3DocViewWin::OnFormatProgress( int percent )
{
    CRLog::trace("OnFormatProgress(%d)", percent);
    time_t t = time((time_t)0);
    if ( t - _loadFileStart >= SECONDS_BEFORE_PROGRESS_BAR ) {
        showProgress(PROGRESS_ICON_FILE, 60+percent*4/10);
#ifdef TRACE_DOC_MEM_STATS
        _docview->getDocument()->dumpStatistics();
#endif
    }
}

/// file load finiished with error
void V3DocViewWin::OnLoadFileError( lString32 message )
{
}

/// Override to handle external links
void V3DocViewWin::OnExternalLink( lString32 url, ldomNode * node )
{
}

bool V3DocViewWin::loadDefaultCover( lString32 filename )
{
    LVImageSourceRef cover = LVCreateFileCopyImageSource( filename.c_str() );
    if ( !cover.isNull() ) {
        _docview->setDefaultCover( cover );
        return true;
    } else {
        IMAGE_SOURCE_FROM_BYTES(defCover, cr3_def_cover_gif);
        _docview->setDefaultCover( defCover );
        return false;
    }
}

bool V3DocViewWin::loadCSS( lString32 filename )
{
    lString8 css;
    if ( LVLoadStylesheetFile( filename, css ) ) {
        if ( !css.empty() ) {
            CRLog::info( "Using style sheet from %s", UnicodeToUtf8(filename).c_str() );
            _cssDir = LVExtractPath(filename);
            LVAppendPathDelimiter(_cssDir);
            _docview->setStyleSheet( css );
            _css = css;
            //CRLog::debug("Stylesheet found:\n%s", css.c_str() );
            return true;
        }
    } else {
        //CRLog::debug("Stylesheet file not found %s", UnicodeToUtf8(filename).c_str() );
    }
    return false;
}

bool V3DocViewWin::loadDictConfig( lString32 filename )
{
    LVStreamRef stream = LVOpenFileStream( filename.c_str(), LVOM_READ );
    if ( !stream.isNull() ) {
        _dictConfig = filename;
        return true;
    }
    return false;
}

bool V3DocViewWin::loadHistory( LVStreamRef stream )
{
    if ( stream.isNull() ) {
        return false;
    }
    if ( !_docview->getHistory()->loadFromStream( stream ) )
        return false;
    return true;
}

bool V3DocViewWin::saveHistory( LVStreamRef stream )
{
    if ( stream.isNull() ) {
        CRLog::error("Cannot open history file for write" );
        return false;
    }
    return _docview->getHistory()->saveToStream( stream.get() );
}

bool V3DocViewWin::loadHistory( lString32 filename )
{
	CRLog::trace("V3DocViewWin::loadHistory( %s )", UnicodeToUtf8(filename).c_str());
    _historyFileName = filename;
    return _stateWriter.loadHistory(*_docview, filename);
}

void V3DocViewWin::closing()
{
    if ( !_docview->getDocument() )
        return;
    //_docview->getDocument()->swapToCacheIfNecessary();
    //_docview->getDocument()->updateMap();


	CRLog::trace("V3DocViewWin::closing(), before docview->savePosition()");
	_dict = NULL;
    checkpointState(_props->getBoolDef(PROP_AUTOSAVE_BOOKMARKS, true));
}

bool V3DocViewWin::loadDocument( lString32 filename )
{
    _bookLoadCanceled = false;
    const lString32 previousFile = _fileName;
    const lString32 previousCssDir = _cssDir;
    const lString8 previousCss = _css;
    const time_t previousLoadStart = _loadFileStart;
    const int previousFontWeight = LVRendGetBaseFontWeight();
    std::unique_ptr<LVDocView> previousView;
#ifdef POCKETBOOK_FW6
    const auto previousAppearance = canCancelBookLoad() ? readingpresets::appearance(_props) : CRPropRef();
    const auto previousBaseAppearance = _baseAppearance;
    const auto previousAppliedAppearance = _appliedAppearance;
    const auto previousAppearanceScope = _appearanceScope;
    if (!_appearanceScope.empty())
        checkpointState();
#endif
    // Load into a separate view while the original document, anchor and page
    // images are still available. Loading can fail after parsing has started.
    if (_docview->isDocumentOpened()) {
        _docview->savePosition();
        auto candidate = _docview->createBookSwitchView();
        previousView.reset(_docview);
        _docview = candidate.release();
        _docview->setCallback(this);
        _switchingBook = true;
    }
#ifdef POCKETBOOK_FW6
    if (!_appearanceScope.empty()) {
        _docview->propsApply(_baseAppearance);
        readingpresets::removeMissingAppearance(_baseAppearance, _docview->propsGetCurrent());
    }
#endif
    _fileName = filename;
    const bool loaded = previousView ? _docview->loadBookForSwitch(filename.c_str())
                                     : _docview->LoadDocument(filename.c_str());
    const auto rollback = [&] {
        _switchingBook = false;
        if (!_bookLoadCanceled)
            CRLog::error("V3DocViewWin::loadDocument( %s ) - failed!", UnicodeToUtf8(filename).c_str());
        _fileName = previousFile;
        _cssDir = previousCssDir;
        _css = previousCss;
        _loadFileStart = previousLoadStart;
        const bool switching = static_cast<bool>(previousView);
        if (switching) {
            std::unique_ptr<LVDocView> failed(_docview);
            failed->setCallback(nullptr);
            _docview = previousView.release();
            LVRendSetBaseFontWeight(previousFontWeight);
            requestFullRedraw();
        } else if (_bookLoadCanceled) {
            _docview->Clear();
        }
#ifdef POCKETBOOK_FW6
        if (!previousAppearance.isNull()) {
            readingpresets::replaceAppearance(previousAppearance, _props);
            _baseAppearance = previousBaseAppearance;
            _appliedAppearance = previousAppliedAppearance;
            _appearanceScope = previousAppearanceScope;
        }
        if (!switching && !_bookLoadCanceled && !_appearanceScope.empty()) {
            _docview->propsApply(_appliedAppearance);
            readingpresets::removeMissingAppearance(_appliedAppearance, _docview->propsGetCurrent());
        }
#endif
        return false;
    };
    if (!loaded || _bookLoadCanceled)
        return rollback();
#ifdef POCKETBOOK_FW6
    if (!_appearanceScope.empty())
        readingpresets::replaceAppearance(_baseAppearance, _props);
    if (!_readingPresetFile.empty()) {
        CRReadingStateWriter::syncFontSettings(*_docview, _props);
        _baseAppearance = readingpresets::appearance(_props);
        resolveReadingAppearance(_props);
        if (!_appearanceScope.empty()) {
            _docview->propsApply(_appliedAppearance);
            readingpresets::removeMissingAppearance(_appliedAppearance, _docview->propsGetCurrent());
            CRReadingStateWriter::syncFontSettings(*_docview, _props);
            _appliedAppearance = readingpresets::appearance(_props);
        }
    }
#endif
    if (canCancelBookLoad()) {
        // Keep the original view until the replacement has been laid out.
        _docview->Render();
        if (_bookLoadCanceled)
            return rollback();
    }
    _switchingBook = false;
    _docview->restorePosition();
    if (previousView) {
        onBookSwitched();
        previousView->setCallback(nullptr);
        requestFullRedraw();
    }
    onBookOpened();
    return true;
}

bool V3DocViewWin::saveHistory( lString32 filename, bool exportBookmarks )
{
    crtrace log;
    if ( filename.empty() )
        filename = _historyFileName;
    if ( filename.empty() ) {
        CRLog::error("Cannot write history file - no file name specified");
        reportSaveResult(false, true);
        return false;
    }
    if (exportBookmarks) {
        CRLog::debug("Exporting bookmarks to %s", UnicodeToUtf8(_bookmarkDir).c_str());
        _docview->exportBookmarks(_bookmarkDir); //use default filename
    }
    _historyFileName = filename;
    log << "V3DocViewWin::saveHistory(" << filename << ")";
    bool saved = _stateWriter.saveHistory(*_docview, filename);
    if (!saved) CRLog::error("Cannot save reading history to %s", LCSTR(filename));
    reportSaveResult(saved, true);
    return saved;
}

void V3DocViewWin::flush()
{
    // override to update battery
    int charge = 0;
    bool charging = false;
    if ( _wm->getBatteryStatus( charge, charging ) ) {
        _docview->setBatteryState(
            charging ? CR_BATTERY_STATE_CHARGING : CR_BATTERY_STATE_DISCHARGING,
            charging ? CR_BATTERY_CHARGER_USB : CR_BATTERY_CHARGER_NO, charge);
    }
    CRDocViewWindow::flush();
}

bool V3DocViewWin::loadSettings( lString32 filename )
{
	CRLog::debug("loading settings from %s", LCSTR(filename));
    _settingsFileName = filename;
    bool loaded = _stateWriter.loadSettings(filename, _props);
    if (!loaded) {
		CRLog::debug("settings file not found: %s", LCSTR(filename));
        _docview->propsUpdateDefaults( _props );
        _docview->propsApply( _props );
        initTapDefaultActions(_props);
        _wm->getScreen()->setFullUpdateInterval(_props->getIntDef(PROP_DISPLAY_FULL_UPDATE_INTERVAL, 1));
        _wm->getScreen()->setTurboUpdateEnabled(_props->getIntDef(PROP_DISPLAY_TURBO_UPDATE_MODE, 0));
        //setAccelerators( _wm->getAccTables().get(lString32("main"), _props) );
        return false;
    }
    if (loaded) {
        _props->setIntDef(PROP_FILE_PROPS_FONT_SIZE, 26);
        _docview->propsUpdateDefaults( _props );
        initTapDefaultActions(_props);
        _docview->propsApply( _props );
        _wm->getScreen()->setFullUpdateInterval(_props->getIntDef(PROP_DISPLAY_FULL_UPDATE_INTERVAL, 1));
        _wm->getScreen()->setTurboUpdateEnabled(_props->getIntDef(PROP_DISPLAY_TURBO_UPDATE_MODE, 0));
        setAccelerators( _wm->getAccTables().get(lString32("main"), _props) );
        return true;
    }
    _docview->propsUpdateDefaults( _props );
    initTapDefaultActions(_props);
    _docview->propsApply( _props );
    _wm->getScreen()->setFullUpdateInterval(_props->getIntDef(PROP_DISPLAY_FULL_UPDATE_INTERVAL, 1));
    _wm->getScreen()->setTurboUpdateEnabled(_props->getIntDef(PROP_DISPLAY_TURBO_UPDATE_MODE, 0));
    //setAccelerators( _wm->getAccTables().get(lString32("main"), _props) );
    return false;
}

void V3DocViewWin::reportSaveResult(bool saved, bool history)
{
    bool &failed = history ? _historySaveFailed : _settingsSaveFailed;
    if (failed == !saved)
        return;
    failed = !saved;
    if (history && onHistorySaveStateChanged(saved))
        return;
#if CR_POCKETBOOK == 1
    if (!saved) {
        Message(ICON_WARNING, const_cast<char *>("CoolReader"),
            history ? _("Could not save reading position and bookmarks. Changes may be lost.")
                    : _("Could not save settings. Changes may be lost when CoolReader closes."),
            4000);
    }
#endif
}

bool V3DocViewWin::saveSettings( lString32 filename )
{
    crtrace log;
    if ( filename.empty() )
        filename = _settingsFileName;
    if ( filename.empty() ) {
        reportSaveResult(false, false);
        return false;
    }
    _settingsFileName = filename;
    log << "V3DocViewWin::saveSettings(" << filename << ")";
    bool saved;
#ifdef POCKETBOOK_FW6
    if (!_appearanceScope.empty()) {
        CRReadingStateWriter::syncFontSettings(*_docview, _props);
        CRPropRef appearance = readingpresets::appearance(_props);
        if ((_appliedAppearance ^ appearance)->getCount() || (appearance ^ _appliedAppearance)->getCount()) {
            CRPropRef changes = LVCreatePropsContainer();
            readingpresets::copyAppearance(appearance, changes->getSubProps(_appearanceScope.c_str()));
            if (!readingpresets::save(_readingPresetFile, changes, _appearanceScope)) {
                reportSaveResult(false, false);
                return false;
            }
            _appliedAppearance = appearance;
        }
        // Checkpoints still write the legacy settings file. Keep scoped
        // appearance values out of it so they cannot leak to other books.
        CRPropRef base = LVClonePropsContainer(_props);
        readingpresets::replaceAppearance(_baseAppearance, base);
        saved = _stateWriter.saveSettings(base, filename);
    } else
#endif
    saved = _stateWriter.saveSettings(*_docview, _props, filename);
    if (!saved)
        CRLog::error("Cannot save settings to %s", LCSTR(filename));
    reportSaveResult(saved, false);
    return saved;
}

#ifdef POCKETBOOK_FW6
readingpresets::Context V3DocViewWin::readingPresetContext()
{
    using namespace readingpresets;
    Context context;
    if (!_fileName.empty()) {
        const auto doc = _docview->getDocProps();
        const auto archive = doc->getStringDef(DOC_PROP_ARC_NAME);
        const auto identity = archive.empty() ? _fileName : doc->getStringDef(DOC_PROP_ARC_PATH) +
            archive + U"@/" + doc->getStringDef(DOC_PROP_FILE_NAME);
        context.book = lString8("book.") + keyForText(identity) + ".";
        const auto format = _docview->getDocFormat();
        if (format > doc_format_none && format <= doc_format_max) {
            context.format = lString8("format.") + lString8::itoa(format) + ".";
            context.formatName = lString32(format == doc_format_pdb ? U"PDB" : getDocFormatName(format));
        }
        if (_settingsFileName == bookSettingsPath(_fileName))
            context.legacy = Context::LegacyScope::Book;
        else if (!_settingsFileName.endsWith(U"_cr3.ini") &&
                 !_settingsFileName.empty() && LVExtractFilename(_settingsFileName) != U"cr3.ini")
            context.legacy = Context::LegacyScope::Format;
    }
    return context;
}

void V3DocViewWin::resolveReadingAppearance(CRPropRef destination)
{
    using namespace readingpresets;
    CRPropRef store = load(_readingPresetFile);
    _appearanceScope = store.isNull() ? lString8() : effectiveScope(store, readingPresetContext());
    replaceAppearance(_appearanceScope.empty() ? _baseAppearance : store->getSubProps(_appearanceScope.c_str()),
                      destination);
    _appliedAppearance = appearance(destination);
}

bool V3DocViewWin::commitReadingPresetEdit()
{
    auto edit = std::move(_presetEdit);
    if (!edit || (edit->destination.empty() && !edit->changes->getCount())) return true;
    if (!edit->commit(_newProps)) {
        Message(ICON_WARNING, _("Reading presets"), _("Could not save reading presets."), 4000);
        return false;
    }
    if (!edit->destination.empty()) {
        if (_appearanceScope.empty()) _baseAppearance = readingpresets::appearance(_props);
        resolveReadingAppearance(_newProps);
    }
    return true;
}
#endif

bool V3DocViewWin::checkpointState(bool exportBookmarks)
{
    if (!_docview->isDocumentOpened()) return false;
    bool history = saveHistory(lString32::empty_str, exportBookmarks);
    bool settings = saveSettings(lString32::empty_str);
    return history && settings;
}

void V3DocViewWin::applySettings()
{
    //showWaitIcon();
    if (_props->getStringDef(PROP_SKIN_FILE) != _newProps->getStringDef(PROP_SKIN_FILE) &&
        !_wm->setSkin(_newProps->getStringDef(PROP_SKIN_FILE)))
        _newProps->setString(PROP_SKIN_FILE, _props->getStringDef(PROP_SKIN_FILE));
    CRPropRef delta = _props ^ _newProps;
    CRLog::trace( "applySettings() - %d options changed", delta->getCount() );
#ifdef CR_POCKETBOOK
    if (delta->hasProperty(PROP_POCKETBOOK_ORIENTATION)) {
        CRLog::trace("PB orientation have changed");
        _wm->postCommand(mm_Orientation, 1525);
    }
#endif
    _docview->propsApply( delta );
#ifdef POCKETBOOK_FW6
    if (!_readingPresetFile.empty())
        readingpresets::removeMissingAppearance(_newProps, _docview->propsGetCurrent());
#endif
    _props = _newProps; // | _props;
    // A settings-only change must repaint the reader after the menu closes.
    setDirty();
    _wm->getScreen()->setFullUpdateInterval(_props->getIntDef(PROP_DISPLAY_FULL_UPDATE_INTERVAL, 1));
    setAccelerators( _wm->getAccTables().get(lString32("main"), _props) );
}

void V3DocViewWin::showSettingsMenu()
{
    LVFontRef menuFont( fontMan->GetFont( MENU_FONT_SIZE, 600, true, css_ff_sans_serif, lString8("Arial")) );
    //_props->set( _docview->propsGetCurrent() );
    _props = _docview->propsGetCurrent() | _props;
    _newProps = LVClonePropsContainer( _props );
    lString32 scope(_(_settingsFileName.endsWith(U"_cr3.ini") ? "This book" :
                   (_settingsFileName.endsWith(U"/cr3.ini") ? "Reader defaults" : "Format defaults")));
#ifdef POCKETBOOK_FW6
    _presetEdit.reset();
    if (!_readingPresetFile.empty()) {
        const auto context = readingPresetContext();
        _presetEdit = std::make_shared<readingpresets::Edit>(_readingPresetFile, context);
        if (!_appearanceScope.empty())
            scope = lString32(_appearanceScope == context.book ? _("This book") :
                _appearanceScope == context.format ? _("Format defaults") : _("Reader defaults"));
    }
#endif
    lvRect rc = _wm->getScreen()->getRect();
    CRMenu * mainMenu = new CRSettingsMenu( _wm, _newProps, MCMD_SETTINGS_APPLY, menuFont,
                                           getMenuAccelerators(), rc, scope
#ifdef POCKETBOOK_FW6
                                           , _presetEdit
#endif
                                           );
    _wm->activateWindow( mainMenu );
}

#ifdef POCKETBOOK_PRO
void V3DocViewWin::showTocTouchMenu(tocentry *tocItems, int length, int currentPage,
                                   const std::vector<lString32> &parents)
{
    _props = _docview->propsGetCurrent() | _props;
    _newProps = LVClonePropsContainer( _props );
    lvRect rc = _wm->getScreen()->getRect();
    CRMenu * mainMenu = new CRTocMenu( _wm, _newProps, MCMD_TOC_TOUCH,
                                      getMenuAccelerators(), rc, tocItems,
                                      length, currentPage, parents, *this );
    // CRTOCDialog * mainMenu = new CRTOCDialog( _wm,
            // lString32( _("Table of contents") ),
            // MCMD_GO_PAGE_APPLY,  _docview->getPageCount(), _docview );
    _wm->activateWindow( mainMenu );
}
#endif

void V3DocViewWin::showFontSizeMenu()
{
    _props = _docview->propsGetCurrent() | _props;
    _newProps = LVClonePropsContainer( _props );

    CRMenu * menu = CRSettingsMenu::createFontSizeMenu(_wm, NULL, cr_font_sizes, sizeof(cr_font_sizes)/sizeof(int),
                                                       "cr3_option_font_size", _newProps, PROP_FONT_SIZE);
    _wm->activateWindow( menu );
}

#if CR_INTERNAL_PAGE_ORIENTATION==1
void V3DocViewWin::showOrientationMenu()
{
    _props = _docview->propsGetCurrent() | _props;
    _newProps = LVClonePropsContainer( _props );

    CRMenu * menu = CRSettingsMenu::createOrientationMenu( _wm, NULL, _newProps );
    _wm->activateWindow( menu );
}
#endif

void V3DocViewWin::showRecentBooksMenu()
{
    lvRect rc = _wm->getScreen()->getRect();
    CRRecentBooksMenu * menu_win = new CRRecentBooksMenu(_wm, _docview, 8, rc);
    menu_win->reconfigure(0);
    _wm->activateWindow( menu_win );
}


bool V3DocViewWin::setHelpFile( lString32 filename )
{
	if ( LVFileExists( filename ) ) {
		_helpFile = filename;
		return true;
	}
	return false;
}

lString32 V3DocViewWin::getHelpFile( )
{
	return _helpFile;
}

void V3DocViewWin::openRecentBook( int index )
{
    const auto &files = _docview->getHistory()->getRecords();
    if (index < 1 || index >= files.length())
        return;
    if (files[index]->getFileName().empty())
        return;
    const lString32 filename = files[index]->getFilePathName();
    if (loadDocument(filename) || bookLoadCanceled())
        return;
#if CR_POCKETBOOK == 1
    Message(ICON_WARNING, "CoolReader", _("Could not open this book."), 4000);
#endif
}

void V3DocViewWin::showHelpDialog()
{
	LVStreamRef stream = LVOpenFileStream( _helpFile.c_str(), LVOM_READ );
	lString8 help;
    if ( stream.isNull() ) {
        // show warning
        lString8 body;
        body << "<title><p>" << _("No manual currently available for this language, sorry!") << "</p></title>";
        help = CRViewDialog::makeFb2Xml( body );
    } else {
        int len = stream->GetSize();
        if ( len>100 && len <1000000 ) {
            help.append( len, ' ' );
            stream->Read( help.modify(), len, NULL );
        }
    }
	//lString8 help = UnicodeToUtf8( LVReadTextFile( _helpFile ) );
	if ( !help.empty() ) {
		CRViewDialog * dlg = new CRViewDialog( _wm, lString32(_("Help")), help, lvRect(), true, true );
                if (!_wm->getScreen()->isTouchSupported())
                    dlg->getDocView()->setFontSize(_props->getIntDef(PROP_FONT_SIZE, 22));
		_wm->activateWindow( dlg );
	}
}

void V3DocViewWin::showBookmarksMenu( bool goMode )
{
    lvRect rc = _wm->getScreen()->getRect();
    CRBookmarkMenu * menu_win = new CRBookmarkMenu(_wm, _docview, 8, rc, goMode);
    menu_win->reconfigure(0);
    _wm->activateWindow( menu_win );
}

void V3DocViewWin::showCitesMenu()
{
    lvRect rc = _wm->getScreen()->getRect();
    CRCitesMenu * menu_win = new CRCitesMenu(_wm, _docview, 8, rc, _bookmarkDir);
    menu_win->reconfigure(0);
    _wm->activateWindow( menu_win );
}

void V3DocViewWin::showMainMenu()
{
#ifdef POCKETBOOK_FW6
    CRMenu *menu=createReaderMenu(_wm,getMenuAccelerators(),
        _wm->getAccTables().get(lString32("mainMenuItems")), !_helpFile.empty(),
        _docview->previousEdition() != nullptr, _historySaveFailed, pbFrontlightPresetsAvailable());
    _wm->activateWindow(menu);
#else
    lvRect fullRc = _wm->getScreen()->getRect();
    CRFullScreenMenu * menu_win = new CRFullScreenMenu(
            _wm, 0, lString32(_("Main Menu")), 8, fullRc );
/*
VIEWER_MENU_GOTOFIRSTPAGE=Go to first page
VIEWER_MENU_GOTOENDPAGE=Go to last page
VIEWER_MENU_GOTOPAGE=Go to page...
VIEWER_MENU_GOTOINDEX=Go to index
VIEWER_MENU_5ABOUT=About...
VIEWER_MENU_4ABOUT=About...
*/
    menu_win->setSkinName(lString32("#main"));
	CRGUIAcceleratorTableRef menuItems = _wm->getAccTables().get(lString32("mainMenuItems"));
	if ( !menuItems.isNull() && menuItems->length()>1 ) {
		// get menu from file
        for (int i=0; i < menuItems->length(); i++) {
			const CRGUIAccelerator * acc = menuItems->get( i );
			int cmd = acc->commandId;
			int param = acc->commandParam;
			const char * name = getCommandName( cmd, param );
			int key = 0;
			int keyFlags = 0;
			lString8 label( name );
			if ( !_acceleratorTable.isNull() && _acceleratorTable->findCommandKey( cmd, param, key, keyFlags ) ) {
				const char * keyname = getKeyName( key, keyFlags );
				if ( keyname && keyname[0] )
					label << "\t" << keyname;
			}
			menu_win->addItem( new CRMenuItem( menu_win, cmd,
				label.c_str(),
				LVImageSourceRef(),
				LVFontRef() ) );
		}
	} else {
		// default menu
		menu_win->addItem( new CRMenuItem( menu_win, MCMD_ABOUT,
					_("About"),
					LVImageSourceRef(),
					LVFontRef() ) );
	#if 0
		menu_win->addItem( new CRMenuItem( menu_win, DCMD_BEGIN,
					_wm->translateString("VIEWER_MENU_GOTOFIRSTPAGE", "Go to first page"),
					LVImageSourceRef(),
					LVFontRef() ) );
	#endif
		menu_win->addItem( new CRMenuItem( menu_win, MCMD_GO_PAGE,
					_("Go to page"),
					LVImageSourceRef(),
					LVFontRef() ) );
	#if 0
		menu_win->addItem( new CRMenuItem( menu_win, DCMD_END,
					_wm->translateString("VIEWER_MENU_GOTOENDPAGE", "Go to last page"),
					LVImageSourceRef(),
					LVFontRef() ) );
	#endif

		menu_win->addItem( new CRMenuItem( menu_win, MCMD_RECENT_BOOK_LIST,
					_("Open recent book"),
					LVImageSourceRef(),
					LVFontRef() ) );

	#ifdef WITH_DICT
		menu_win->addItem( new CRMenuItem( menu_win, MCMD_DICT,
					_("Dictionary"),
					LVImageSourceRef(),
					LVFontRef() ) );
	#endif
		menu_win->addItem( new CRMenuItem( menu_win, MCMD_CITE,
					_("Cite"),
					LVImageSourceRef(),
					LVFontRef() ) );
		menu_win->addItem( new CRMenuItem( menu_win, MCMD_BOOKMARK_LIST,
					_("Bookmarks"),
					LVImageSourceRef(),
					LVFontRef() ) );
		menu_win->addItem( new CRMenuItem( menu_win, MCMD_SEARCH,
					_("Search"),
					LVImageSourceRef(),
					LVFontRef() ) );
		menu_win->addItem( new CRMenuItem( menu_win, MCMD_SETTINGS,
					_("Settings"),
					LVImageSourceRef(),
					LVFontRef() ) );
		if ( !_helpFile.empty() )
			menu_win->addItem( new CRMenuItem( menu_win, MCMD_HELP,
					_("Help"),
					LVImageSourceRef(),
					LVFontRef() ) );
		menu_win->addItem( new CRMenuItem( menu_win, MCMD_HELP_KEYS,
					_("Keyboard layout"),
					LVImageSourceRef(),
					LVFontRef() ) );
	}

    menu_win->setAccelerators( getMenuAccelerators() );

    lString32 s(_("$1 - choose command\n$2, $3 - close"));
#ifdef CR_POCKETBOOK
	s.replaceParam(1, menu_win->getCommandKeyName( MCMD_SELECT ));
#else
    s.replaceParam(1, menu_win->getItemNumberKeysName());
#endif
    s.replaceParam(2, menu_win->getCommandKeyName(MCMD_OK));
    s.replaceParam(3, menu_win->getCommandKeyName(MCMD_CANCEL) );
    menu_win->setStatusText( s );
    menu_win->setFullscreen( true );

    menu_win->reconfigure(0);
    _wm->activateWindow( menu_win );
#endif
}

static lString8 infoXmlText(lString8 text) {
    lString8 result;
    for (int i = 0; i < text.length(); ++i) {
        if (text[i] == '&') result << "&amp;";
        else if (text[i] == '<') result << "&lt;";
        else if (text[i] == '>') result << "&gt;";
        else result << text[i];
    }
    return result;
}

void addPropLine( lString8 & buf, const char * description, const lString32 & value )
{
    if ( !value.empty() ) {
        buf << "<p class=\"info-label\">" << infoXmlText(lString8(description))
            << "</p><p class=\"info-value\">" << infoXmlText(UnicodeToUtf8(value)) << "</p>\n";
    }
}

lString32 getDocText( ldomDocument * doc, const char * path, const char * delim )
{
    lString32 res;
    for ( int i=0; i<100; i++ ) {
        lString8 p = lString8(path) + "[" + lString8::itoa(i+1) + "]";
        //CRLog::trace("checking doc path %s", p.c_str() );
        lString32 p16 = Utf8ToUnicode(p);
        ldomXPointer ptr = doc->createXPointer( p16 );
        if ( ptr.isNull() )
            break;
        lString32 s = ptr.getText( U' ' );
        if ( s.empty() )
            continue;
        if ( !res.empty() && delim!=NULL )
            res << Utf8ToUnicode( lString8( delim ) );
        res << s;
    }
    return res;
}

lString32 getDocAuthors( ldomDocument * doc, const char * path, const char * delim )
{
    lString32 res;
    for ( int i=0; i<100; i++ ) {
        lString8 p = lString8(path) + "[" + lString8::itoa(i+1) + "]";
        //CRLog::trace("checking doc path %s", p.c_str() );
        lString32 firstName = getDocText( doc, (p + "/first-name").c_str(), " " );
        lString32 lastName = getDocText( doc, (p + "/last-name").c_str(), " " );
        lString32 middleName = getDocText( doc, (p + "/middle-name").c_str(), " " );
        lString32 nickName = getDocText( doc, (p + "/nickname").c_str(), " " );
        lString32 homePage = getDocText( doc, (p + "/homepage").c_str(), " " );
        lString32 email = getDocText( doc, (p + "/email").c_str(), " " );
        lString32 s = firstName;
        if ( !middleName.empty() )
            s << " " << middleName;
        if ( !lastName.empty() ) {
            if ( !s.empty() )
                s << " ";
            s << lastName;
        }
        if ( !nickName.empty() ) {
            if ( !s.empty() )
                s << " ";
            s << nickName;
        }
        if ( !homePage.empty() ) {
            if ( !s.empty() )
                s << " ";
            s << homePage;
        }
        if ( !email.empty() ) {
            if ( !s.empty() )
                s << " ";
            s << email;
        }
        if ( s.empty() )
            continue;
        if ( !res.empty() && delim!=NULL )
            res << Utf8ToUnicode( lString8( delim ) );
        res << s;
    }
    return res;
}

static void addInfoSection( lString8 & buf, lString8 data, const char * caption )
{
    if ( !data.empty() )
        buf << "<subtitle><p>" << infoXmlText(lString8(caption)) << "</p></subtitle>" << data;
}

lString32 V3DocViewWin::getBookLanguage() {
    return _docview->getDocProps()->getStringDef(DOC_PROP_LANGUAGE);
}

void V3DocViewWin::showAboutDialog()
{
	_docview->savePosition();
	CRFileHistRecord * hist = _docview->getCurrentFileHistRecord();
    lString32 title(_("Book info"));

    lString8 txt;
    //=========================================================

    CRPropRef props = _docview->getDocProps();

    lString8 statusInfo;
	addPropLine( statusInfo, _("Current page"), lString32::itoa(_docview->getCurPage()+1) );
	addPropLine( statusInfo, _("Total pages"), lString32::itoa(_docview->getPageCount()) );
    if (_docview->getBatteryState() >= -1)
        addPropLine( statusInfo, _("Battery state"), _docview->getBatteryState()==-1 ? lString32(_("charging...")) : lString32::itoa(_docview->getBatteryState()) + "%" );
	addPropLine( statusInfo, _("Current Time"), _docview->getTimeString() );
	// TODO:
	if ( hist ) {
		CRBookmark * lastpos = hist->getLastPos();
		if ( lastpos ) {
			addPropLine( statusInfo, _("Current chapter"), lastpos->getTitleText() );
		}
	}

    lString8 fileInfo;
    addPropLine( fileInfo, _("Archive name"), props->getStringDef(DOC_PROP_ARC_NAME) );
    addPropLine( fileInfo, _("Archive path"), props->getStringDef(DOC_PROP_ARC_PATH) );
    addPropLine( fileInfo, _("Archive size"), props->getStringDef(DOC_PROP_ARC_SIZE) );
    addPropLine( fileInfo, _("File name"), props->getStringDef(DOC_PROP_FILE_NAME) );
    addPropLine( fileInfo, _("File path"), props->getStringDef(DOC_PROP_FILE_PATH) );
    addPropLine( fileInfo, _("File size"), props->getStringDef(DOC_PROP_FILE_SIZE) );
    addPropLine( fileInfo, _("File format"), props->getStringDef(DOC_PROP_FILE_FORMAT) );

    lString8 bookInfo;
    addPropLine( bookInfo, C_("Book", "Title"), props->getStringDef(DOC_PROP_TITLE) );
    addPropLine( bookInfo, _("Author(s)"), props->getStringDef(DOC_PROP_AUTHORS) );
    addPropLine( bookInfo, _("Series name"), props->getStringDef(DOC_PROP_SERIES_NAME) );
    addPropLine( bookInfo, _("Series number"), props->getStringDef(DOC_PROP_SERIES_NUMBER) );
    addPropLine( bookInfo, _("Date"), getDocText( getDocView()->getDocument(), "/FictionBook/description/title-info/date", ", " ) );
    addPropLine( bookInfo, _("Genres"), getDocText( getDocView()->getDocument(), "/FictionBook/description/title-info/genre", ", " ) );
    addPropLine( bookInfo, _("Language"), props->getStringDef(DOC_PROP_LANGUAGE) );
    addPropLine( bookInfo, _("Translator"), getDocText( getDocView()->getDocument(), "/FictionBook/description/title-info/translator", ", " ) );
    addPropLine( bookInfo, _("Source language"), getDocText( getDocView()->getDocument(), "/FictionBook/description/title-info/src-lang", ", " ) );
    addInfoSection( txt, bookInfo, _("Book info") );
    addInfoSection( txt, statusInfo, _("Status") );
    addInfoSection( txt, fileInfo, _("File info") );

    lString8 docInfo;
    addPropLine( docInfo, _("Document author"), getDocAuthors( getDocView()->getDocument(), "/FictionBook/description/document-info/author", " " ) );
    addPropLine( docInfo, _("Document date"), getDocText( getDocView()->getDocument(), "/FictionBook/description/document-info/date", " " ) );
    addPropLine( docInfo, _("Document source URL"), getDocText( getDocView()->getDocument(), "/FictionBook/description/document-info/src-url", " " ) );
    addPropLine( docInfo, _("OCR by"), getDocText( getDocView()->getDocument(), "/FictionBook/description/document-info/src-ocr", " " ) );
    addPropLine( docInfo, _("Document version"), getDocText( getDocView()->getDocument(), "/FictionBook/description/document-info/version", " " ) );
    addPropLine( docInfo, _("Change history"), getDocText( getDocView()->getDocument(), "/FictionBook/description/document-info/history", " " ) );
    addPropLine( docInfo, _("ID"), getDocText( getDocView()->getDocument(), "/FictionBook/description/document-info/id", " " ) );
    addPropLine( docInfo, _("Program used"), getDocText( getDocView()->getDocument(), "/FictionBook/description/document-info/program-used", " " ) );
    addInfoSection( txt, docInfo, _("Document info") );

    lString8 pubInfo;
    addPropLine( pubInfo, _("Publication name"), getDocText( getDocView()->getDocument(), "/FictionBook/description/publish-info/book-name", " " ) );
    addPropLine( pubInfo, _("Publisher"), getDocText( getDocView()->getDocument(), "/FictionBook/description/publish-info/publisher", " " ) );
    addPropLine( pubInfo, _("Publisher city"), getDocText( getDocView()->getDocument(), "/FictionBook/description/publish-info/city", " " ) );
    addPropLine( pubInfo, _("Publication year"), getDocText( getDocView()->getDocument(), "/FictionBook/description/publish-info/year", " " ) );
    addPropLine( pubInfo, _("ISBN"), getDocText( getDocView()->getDocument(), "/FictionBook/description/publish-info/isbn", " " ) );
    addInfoSection( txt, pubInfo, _("Publication info") );

    addPropLine( txt, _("Custom info"), getDocText( getDocView()->getDocument(), "/FictionBook/description/custom-info", " " ) );

#if defined(CR_PB_VERSION) && defined(CR_PB_BUILD_DATE)
    lString8 progInfo;
    addPropLine( progInfo, _("CoolReader for PocketBook"), Utf8ToUnicode(lString8(CR_PB_VERSION)));
    addPropLine( progInfo, _("Build date"), Utf8ToUnicode(lString8(CR_PB_BUILD_DATE)));
    addPropLine( progInfo, _("Build type"), Utf8ToUnicode(lString8(CR_PB_SDK)));
    addInfoSection( txt, progInfo, _("About program") );

    lString8 debugInfo;
    addPropLine( debugInfo, _("Hardware type"), Utf8ToUnicode(lString8(GetHardwareType())));
    addPropLine( debugInfo, _("Firmware version"), Utf8ToUnicode(lString8(GetSoftwareVersion())));
    addPropLine( debugInfo, _("Keyboard type"), lString32::itoa(getPB_keyboardType()));
    addPropLine( debugInfo, _("Screen type"), lString32::itoa((getPB_screenType())));
    addPropLine( debugInfo, _("Config file"), _settingsFileName);
    addPropLine( debugInfo, _("Keymap file"), _wm->getKeymapFilePath());
    addPropLine( debugInfo, _("Skin file"), _wm->getSkinFilePath());
    addInfoSection( txt, debugInfo, _("Debug information") );
#endif


    //CRLog::trace(txt.c_str());
    //=========================================================
    txt = CRViewDialog::makeFb2Xml(txt);
    CRViewDialog * dlg = new CRViewDialog( _wm, title, txt, lvRect(), true, true );
    dlg->getDocView()->setVisiblePageCount(1);
    if (!_wm->getScreen()->isTouchSupported())
        dlg->getDocView()->setFontSize(_props->getIntDef(PROP_FILE_PROPS_FONT_SIZE, 22));
    _wm->activateWindow( dlg );
}

/// returns true if command is processed
bool V3DocViewWin::onCommand( int command, int params )
{
    CRLog::info("V3DocViewWin::onCommand(%d [%s], %d)", command, getCommandName(command, params), params );
    switch ( command ) {
    case MCMD_QUIT:
        getWindowManager()->closeAllWindows();
        return true;
    case MCMD_MAIN_MENU:
        showMainMenu();
        return true;
    case MCMD_SETTINGS_FONTSIZE:
        showFontSizeMenu();
        return true;
#if CR_INTERNAL_PAGE_ORIENTATION==1
    case MCMD_SETTINGS_ORIENTATION:
        showOrientationMenu();
        return true;
#endif
    case MCMD_SETTINGS:
        showSettingsMenu();
        return true;
    case MCMD_RECENT_BOOK_LIST:
        showRecentBooksMenu();
        return true;
    case MCMD_OPEN_RECENT_BOOK:
    case MCMD_SWITCH_TO_RECENT_BOOK:
        if (_docview->isDocumentOpened()) {
            _docview->swapToCache();
            _docview->updateCache();
            _docview->getDocument()->updateMap();
        }
        if (command == MCMD_OPEN_RECENT_BOOK) {
            openRecentBook(params);
        } else {
            const auto &files = _docview->getHistory()->getRecords();
            int index = 1;
            while (index < files.length() && files[index]->getFileName().empty())
                ++index;
            openRecentBook(index);
        }
        return true;
    case MCMD_ABOUT:
        showAboutDialog();
        return true;
    case MCMD_CITE:
        activate_cite( _wm, this);
        return true;
    case MCMD_GO_PAGE_APPLY:
        _docview->doCommand( DCMD_GO_PAGE, params-1 );
        return true;
    case MCMD_GO_PERCENT_APPLY:
        _docview->doCommand( DCMD_GO_POS, params * _docview->GetFullHeight() / 100 );
        return true;
    case MCMD_SETTINGS_APPLY:
#ifdef POCKETBOOK_FW6
        if (!commitReadingPresetEdit()) return true;
#endif
        // fall through
#if CR_INTERNAL_PAGE_ORIENTATION==1
    case mm_Orientation:
#endif
    case mm_FontSize:
        applySettings();
        saveSettings(lString32::empty_str);
        _wm->getSkin()->gc();
        return true;
    case mm_Skin:
        if (_wm->setSkin(_newProps->getStringDef(PROP_SKIN_FILE))) {
            applySettings();
            saveSettings(lString32::empty_str);
        } else {
            // restore previous value
            _newProps->setString(PROP_SKIN_FILE, _props->getStringDef(PROP_SKIN_FILE));
        }
        return true;
    case DCMD_SAVE_HISTORY:
        saveHistory(lString32::empty_str);
        saveSettings(lString32::empty_str);
        return true;
    case DCMD_SAVE_TO_CACHE:
        _docview->swapToCache();
        _docview->updateCache();
        _docview->getDocument()->updateMap();
        return true;
    case MCMD_CITES_LIST:
        showCitesMenu();
        return true;
    case MCMD_BOOKMARK_LIST:
        showBookmarksMenu(false);
        return true;
    case MCMD_BOOKMARK_LIST_GO_MODE:
        showBookmarksMenu(true);
        return true;
    case DCMD_SET_BASE_FONT_WEIGHT:
    case DCMD_TOGGLE_BOLD:
        _docview->doCommand((LVDocCmd)command, params);
        saveSettings(lString32::empty_str);
        setDirty();
        return true;
    case DCMD_ZOOM_IN:
    case DCMD_ZOOM_OUT:
        showWaitIcon();
		CRViewDialog::onCommand( command, params );
        _props->setInt( PROP_FONT_SIZE, _docview->getFontSize() );
        saveSettings(lString32::empty_str);
        return true;
    case MCMD_HELP:
        showHelpDialog();
        return true;
    case DCMD_BOOKMARK_SAVE_N:
        _docview->doCommand( DCMD_BOOKMARK_SAVE_N, params );
        if ( _props->getBoolDef( PROP_AUTOSAVE_BOOKMARKS, true ) )
            saveHistory(lString32::empty_str);
        return true;
    default:
        #ifdef POCKETBOOK_PRO

        // Treat TOC page change
        if( command > PB_TOC_SAFE_CMD_RANGE ) {
            CRLog::trace("V3DocViewWin::onCommand(): %d > %d", command, PB_TOC_SAFE_CMD_RANGE);
            int page = command - PB_TOC_SAFE_CMD_RANGE;
            CRLog::trace("V3DocViewWin::onCommand(): page = %d", page);
            if (page <= 0)
                page = 1;
            if (page > main_win->getDocView()->getPageCount())
                page = main_win->getDocView()->getPageCount();
            CRLog::trace("V3DocViewWin::onCommand(): page = %d", page);
            if (main_win->onCommand( MCMD_GO_PAGE_APPLY, page )) {
                // CRPocketBookWindowManager::instance->update(true);
                _wm->update(true);
                CRLog::trace("V3DocViewWin::onCommand(): screen update");
                return true;
            }
            return true;
        }
        
        #endif
        ;
    }
    return CRViewDialog::onCommand( command, params );
}

#define DISABLE_FIRST_PAGE_RENDER 1
/// first page is loaded from file an can be formatted for preview
void V3DocViewWin::OnLoadFileFirstPagesReady()
{
    if ( _switchingBook || DISABLE_FIRST_PAGE_RENDER || !_props->getBoolDef( PROP_PROGRESS_SHOW_FIRST_PAGE, 1 ) ) {
        CRLog::info( "OnLoadFileFirstPagesReady() - don't paint first page because " PROP_PROGRESS_SHOW_FIRST_PAGE " setting is 0" );
        return;
    }
    CRLog::info( "OnLoadFileFirstPagesReady() - painting first page" );
    _docview->setPageHeaderOverride(lString32(_("Loading: please wait...")));
    //update();
    _wm->update(true);
    CRLog::info( "OnLoadFileFirstPagesReady() - painting done" );
    _docview->setPageHeaderOverride(lString32::empty_str);
    _docview->requestRender();
    // TODO: remove debug sleep
    //sleep(5);
}

void V3DocViewWin::showProgress(lString32 filename, int progressPercent)
{
    _wm->showProgress(filename, progressPercent);
}
