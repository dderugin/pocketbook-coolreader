//
// C++ Interface: selection navigation dialog
//
// Description:
//
//
// Author: Vadim Lopatin <vadim.lopatin@coolreader.org>, (C) 2008
//
// Copyright: See COPYING file that comes with this distribution
//
// selnavig.h

#ifndef SELNAVIG_H_INCLUDED
#define SELNAVIG_H_INCLUDED

#include "bgfit.h"

class CRSelNavigationDialog : public BackgroundFitWindow
{
protected:
    CRViewDialog * _mainwin;
    lString32 _pattern;
    int _searchPage;
    virtual void moveBy( int delta );
#if CR_POCKETBOOK == 1
    bool _searching = false;
    int _pressedCommand = 0;
    virtual bool hasResultsAction() const { return false; }
    virtual void draw();
#endif
public:
    CRSelNavigationDialog(CRGUIWindowManager *wm, CRViewDialog *mainwin, lString32 pattern, int searchPage = -1);

    /// returns true if command is processed
    virtual bool onCommand( int command, int params );
#if CR_POCKETBOOK == 1
    virtual void reconfigure(int flags);
    virtual bool isDirty() { return true; } // The book can repaint beneath the controls.
    virtual bool onTouch(int x, int y, CRGUITouchEventType type);
    virtual bool onTouchEvent(int x, int y, CRGUITouchEventType type);
#endif
};

#endif
