//
// C++ Interface: pb_toc
//

#ifndef CR3_PB_TOC_H_INCLUDED
#define CR3_PB_TOC_H_INCLUDED

#include <inkview.h>
#include <vector>
#include "mainwnd.h"
#include "settings.h"

#define PB_TOC_SAFE_CMD_RANGE 90000

class V3DocViewWin;

extern lString32 pbSkinFileName;
extern V3DocViewWin * main_win;

class CRTocMenu : public CRFullScreenMenu
{
    protected:
        CRPropRef props;
        CRGUIAcceleratorTableRef _menuAccelerators;

    public:
        CRTocMenu( CRGUIWindowManager * wm, CRPropRef props, int id,
            CRGUIAcceleratorTableRef menuAccelerators, lvRect & rc,
            tocentry *tocItems, int length, int currentPage, const std::vector<lString32> &parents,
            V3DocViewWin &reader );

        virtual bool onCommand( int command, int params );

        virtual ~CRTocMenu()
        {
            forcePartialBwUpdates = false;
            CRLog::trace("Calling fontMan->gc() on Toc menu destroy");
            fontMan->gc();
            CRLog::trace("Done fontMan->gc() on Toc menu destroy");
        }

    protected:
        void drawTitleBar() override;
        bool onItemSelect(int index, int param = 0) override;

    private:
        struct Chapter {
            lString32 title, matchTitle, parents;
            int level, page;
            bool duplicate = false;
        };
        struct Landmark {
            lString32 title;
            ldomXPointer target;
        };
        V3DocViewWin &_reader;
        ldomDocument *_document;
        std::vector<Chapter> _chapters;
        std::vector<Landmark> _landmarks;
        bool _showingLandmarks = false;
        int _chapterTop = 0;
        lString32 _query;
        int _currentChapter = -1;
        int _browseTop = 0;
        void buildItems();
        void collectLandmarks(const LVTocItem &root);
        void showLandmarks(bool show);
        void rebuildItems(int top);
        void findChapter();
        void setQuery(const lString32 &query);

};

#endif //CR3_PB_TOC_H_INCLUDED
