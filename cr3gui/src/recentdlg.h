//
// C++ Interface: bookmarks dialog
//
// Description: 
//
//
// Author: Vadim Lopatin <vadim.lopatin@coolreader.org>, (C) 2008
//
// Copyright: See COPYING file that comes with this distribution
//
// bmkdlg.h

#ifndef RECENTDLG_H_INCLUDED
#define RECENTDLG_H_INCLUDED

#include "fsmenu.h"

class CRRecentBooksMenu : public CRFullScreenMenu
{
private:
    lString32 _helpText;
    int _helpHeight;
    LVPtrVector<CRFileHistRecord> * _files;
    lString32 _query;
    int _browsePage = 0;
    void buildItems();
    bool removeItem( int index );
public:
    CRRecentBooksMenu(CRGUIWindowManager * wm, LVDocView * docview, int numItems, lvRect & rc);

    virtual ~CRRecentBooksMenu() { }

#ifdef CR_POCKETBOOK
    void showContextMenu();
    void drawTitleBar() override;
    void setSearchQuery(lString32 query);
#endif
    virtual bool onCommand( int command, int params );
};



#endif
