//
// C++ Implementation: selection navigation dialog
//
// Description:
//      Shows keyboard, and allows to input text string
//
// Author: Vadim Lopatin <vadim.lopatin@coolreader.org>, (C) 2009
//
// Copyright: See COPYING file that comes with this distribution
//
// selnavig.cpp

#include "selnavig.h"
#include "cri18n.h"
#if CR_POCKETBOOK == 1
#include "cr3pocketbook.h"
#include "reader_ui.h"

namespace {
lvRect searchButtonRect(const lvRect &bar, int index, int count)
{
    return lvRect(bar.left + bar.width() * index / count, bar.top,
                  bar.left + bar.width() * (index + 1) / count, bar.bottom);
}
}

void CRSelNavigationDialog::reconfigure(int)
{
    lvRect bar = _wm->getScreen()->getRect();
    int height = readerUiDpi() / 4;
    bar.top = bar.bottom;
    if (_searching || _wm->getScreen()->isTouchSupported())
        bar.top -= height;
    _pressedCommand = 0;
    setRect(bar);
}

void CRSelNavigationDialog::draw()
{
    LVDrawBuf &buf = *_wm->getScreen()->getCanvas();
    LVDrawStateSaver state(buf);
    buf.FillRect(_rect, 0xFFFFFF);
    buf.SetTextColor(0x000000);
    const int fontSize = _rect.height() * 2 / 5;
    LVFontRef font = fontMan->GetFont(fontSize, 600, false,
                                     css_ff_sans_serif, lString8("DejaVu Sans"));
    const bool results = hasResultsAction();
    const int count = results ? 4 : 3;
    const lString32 labels[] = { lString32(U"◀"), Utf8ToUnicode(_("Results")),
                                 Utf8ToUnicode(_("Done")), lString32(U"▶") };
    for (int i = 0; i < count; ++i) {
        if (_searching && i == 1)
            continue;
        lvRect button = searchButtonRect(_rect, i, count);
        if (_searching && i == 0)
            button.right = searchButtonRect(_rect, 1, count).right;
        button.shrinkBy(lvRect(4, 4, 4, 4));
        if (!_searching || i > 0)
            buf.DrawFrame(button, 0x000000, 2);
        if (!font.isNull()) {
            const lString32 label = _searching
                ? Utf8ToUnicode(i == 0 ? _("Searching...") : i == count - 1 ? _("Cancel") : _("Results"))
                : labels[!results && i > 0 ? i + 1 : i];
            LVFontRef labelFont = font;
            int width = labelFont->getTextWidth(label.c_str(), label.length());
            const int available = button.width() - 8;
            if (width > available && available > 0) {
                LVFontRef fitted = fontMan->GetFont(fontSize * available / width, 600, false,
                                                     css_ff_sans_serif, lString8("DejaVu Sans"));
                if (!fitted.isNull()) {
                    labelFont = fitted;
                    width = labelFont->getTextWidth(label.c_str(), label.length());
                }
            }
            labelFont->DrawTextString(&buf, button.left + (button.width() - width) / 2,
                                 button.top + (button.height() - labelFont->getHeight()) / 2,
                                 label.c_str(), label.length(), U'?');
        }
    }
}

bool CRSelNavigationDialog::onTouch(int x, int y, CRGUITouchEventType type)
{
    CRGUITouchEvent *event = new CRGUITouchEvent(x, y, type);
    event->setTargetWindow(this);
    _wm->postEvent(event);
    return true;
}

bool CRSelNavigationDialog::onTouchEvent(int x, int y, CRGUITouchEventType type)
{
    int command = 0;
    const bool results = hasResultsAction();
    const int count = results ? 4 : 3;
    const int commands[] = { MCMD_SCROLL_BACK, PB_CMD_SEARCH_RESULTS, MCMD_OK, MCMD_SCROLL_FORWARD };
    for (int i = 0; i < count; ++i) {
        if (searchButtonRect(_rect, i, count).isPointInside(lvPoint(x, y))) {
            command = _searching ? (i == count - 1 ? MCMD_CANCEL : i == 2 ? PB_CMD_SEARCH_RESULTS : 0)
                                 : commands[!results && i > 0 ? i + 1 : i];
            break;
        }
    }
    if (type == CRTOUCH_DOWN)
        _pressedCommand = command;
    if (type != CRTOUCH_UP)
        return false;
    int pressedCommand = _pressedCommand;
    _pressedCommand = 0;
    return command && command == pressedCommand && onCommand(command, 0);
}
#endif

void CRSelNavigationDialog::moveBy( int delta )
{
#if CR_POCKETBOOK==1
    if (delta == 1 || delta == -1) {
        int pageIndex = _mainwin->findPagesText(_pattern, 1, delta, _searchPage);
        if (pageIndex == -1)
            pageIndex = _mainwin->findPagesText(_pattern, -1, delta, _searchPage);
        if (pageIndex >= 0)
            _searchPage = pageIndex;
    }
#else
    if ( delta==1 ) {
        // forward
        if ( !_mainwin->findText(_pattern, 1, 1) )
            _mainwin->findText(_pattern, -1, 1);
    } else if ( delta==-1 ) {
        // backward
        if ( !_mainwin->findText(_pattern, 1, -1) )
            _mainwin->findText(_pattern, -1, -1);
    }
    ldomMarkedRangeList * ranges = _mainwin->getDocView()->getMarkedRanges();
    if ( ranges ) {
        if ( ranges->length()>0 ) {
            int pos = ranges->get(0)->start.y;
            _mainwin->getDocView()->SetPos(pos);
        }
    }
#endif
    setDirty();
    _mainwin->setDirty();
}

CRSelNavigationDialog::CRSelNavigationDialog(CRGUIWindowManager *wm, CRViewDialog *mainwin,
                                             lString32 pattern, int searchPage)
    : BackgroundFitWindow(wm, mainwin), _mainwin(mainwin), _pattern(pattern), _searchPage(searchPage)
{
#if CR_POCKETBOOK == 1
    setFullscreen(false);
    reconfigure(0);
#else
    _rect = _wm->getScreen()->getRect();
    _rect.top = _rect.bottom; // null height
#endif
    setAccelerators( _wm->getAccTables().get("dialog") );
    moveBy(0);
}


/// returns true if command is processed
bool CRSelNavigationDialog::onCommand( int command, int params )
{
    switch ( command ) {
    case MCMD_OK:
    case MCMD_CANCEL:
        {
            _mainwin->getDocView()->clearSelection();
            _wm->closeWindow( this );
        }
        return true;
#if CR_POCKETBOOK == 1
    case DCMD_PAGEDOWN:
#endif
    case MCMD_SCROLL_FORWARD:
        {
            moveBy( 1 );
        }
        break;
#if CR_POCKETBOOK == 1
    case DCMD_PAGEUP:
#endif
    case MCMD_SCROLL_BACK:
        {
            moveBy( -1 );
        }
        break;
    }
    return true;
}

