#include "reader_ui.h"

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

#include "settings.h"
#include <algorithm>
#include <crgui.h>
#include "viewdlg.h"
#include "mainwnd.h"
//#include "fsmenu.h"
#ifdef CR_POCKETBOOK
#include "cr3pocketbook.h"
#endif
#include <inkview.h>
#ifdef POCKETBOOK_PRO
#include <inkplatform.h>
#include "ota_update.h"
#ifdef POCKETBOOK_FW6
#include "ota_menu.h"
#include "dictionary_download.h"
#include "readingpresets.h"
#endif
#endif
#ifdef POCKETBOOK_FW6
#include "pb_file_associations.h"
#include "pb_ui_language.h"
#include "pbquickmenu.h"
#endif

#include <cri18n.h>

// Mark action text for extraction and translate it when opening the picker.
#define N_(text) text

#define CR3_ACTION_NONE "NONE"
#define CR3_ACTION_EXIT "EXIT"
#define CR3_ACTION_PAGE_DOWN "PAGE_DOWN"
#define CR3_ACTION_PAGE_DOWN_10 "PAGE_DOWN_10"
#define CR3_ACTION_PAGE_UP "PAGE_UP"
#define CR3_ACTION_PAGE_UP_10 "PAGE_UP_10"
#define CR3_ACTION_ZOOM_IN "ZOOM_IN"
#define CR3_ACTION_ZOOM_OUT "ZOOM_OUT"
#define CR3_ACTION_BOOKMARKS "BOOKMARKS"
#define CR3_ACTION_RECENT_BOOKS "RECENT_BOOKS"
#define CR3_ACTION_MAIN_MENU "MAIN_MENU"
#define CR3_ACTION_ABOUT "ABOUT"
#define CR3_ACTION_SEARCH "SEARCH"
#define CR3_ACTION_DICT "DICT"
#define CR3_ACTION_SETTINGS "SETTINGS"
#define CR3_ACTION_GO_PAGE "GO_PAGE"
#define CR3_ACTION_GO_LINK "GO_LINK"
#define CR3_ACTION_PREVIOUS_CHAPTER "PREVIOUS_CHAPTER"
#define CR3_ACTION_NEXT_CHAPTER "NEXT_CHAPTER"
#define CR3_ACTION_HISTORY_BACK "HISTORY_BACK"
#define CR3_ACTION_GO_FIRST "GO_FIRST"
#define CR3_ACTION_GO_LAST "GO_LAST"
#define CR3_ACTION_CITES "CITES"
#define CR3_ACTION_QUICK_MENU "QUICK_MENU"
#define CR3_ACTION_PB_MAIN_MENU "PB_MAIN_MENU"
#define CR3_ACTION_PB_CONTENTS "PB_CONTENTS"
#define CR3_ACTION_FONT_SIZE "FONT_SIZE"
#define CR3_ACTION_PB_FRONT_LIGHT "PB_FRONT_LIGHT"
#define CR3_ACTION_PB_FULL_UPDATE "PB_FULL_UPDATE"
#define CR3_ACTION_PB_INVERT_DISPLAY "PB_INVERT_DISPLAY"
#define CR3_ACTION_PB_STATUS_LINE "PB_STATUS_LINE"
#define CR3_ACTION_PB_SET_BOOKMARK "PB_SET_BOOKMARK"
#define CR3_ACTION_PB_UNSET_BOOKMARK "PB_UNSET_BOOKMARK"
#define CR3_ACTION_PB_TOGGLE_BOOKMARK "PB_TOGGLE_BOOKMARK"
#define CR3_ACTION_PB_TOGGLE_TOUCH_INPUT "PB_TOGGLE_TOUCH_INPUT"
#define CR3_ACTION_PB_ENTER_STANDBY "PB_ENTER_STANDBY"
#ifdef POCKETBOOK_PRO
#define CR3_ACTION_PB_TASK_MANAGER "PB_TASK_MANAGER"
#ifndef POCKETBOOK_PRO_PRO2
#define CR3_ACTION_PB_SYSTEM_PANEL "PB_SYSTEM_PANEL"
#endif
#define CR3_ACTION_PB_LOCK_DEVICE "PB_LOCK_DEVICE"
#define CR3_ACTION_PB_OTA_UPDATE "PB_OTA_UPDATE"
#define CR3_ACTION_PB_OTA_UPDATE_DEV "PB_OTA_UPDATE_DEV"
#define CR3_ACTION_PB_CLEAR_CACHE "PB_CLEAR_CACHE"
#ifdef POCKETBOOK_PRO_FW5
#define CR3_ACTION_PB_OPEN_SYSTEM_PANEL "PB_OPEN_SYSTEM_PANEL"
#define CR3_ACTION_PB_FRONT_LIGHT_TOGGLE "PB_FRONT_LIGHT_TOGGLE"
#endif
#endif

extern lString32 pbSkinFileName;
extern bool useDeveloperFeatures;

enum class TapActionGroup { Navigation, Bookmarks, Lookup, Display, Controls, Device, Count };

static const char *const tapActionGroupNames[] = {
    N_("Navigation"), N_("Books & bookmarks"), N_("Search & lookup"),
    N_("Display"), N_("Menus & controls"), N_("Device")
};
static_assert(sizeof(tapActionGroupNames) / sizeof(*tapActionGroupNames) ==
              static_cast<unsigned>(TapActionGroup::Count), "Tap action groups must have labels");

typedef struct {
    const char * action_id;
    const int commandId;
    const int commandParam;
    TapActionGroup group;
    const char *description;
} action_def_t;

static const action_def_t availableActions[] = {
    { CR3_ACTION_NONE, 0, 0, TapActionGroup::Controls, N_("Leave this zone inactive.") },
    { CR3_ACTION_EXIT, MCMD_QUIT, 0, TapActionGroup::Device, N_("Close CoolReader.") },
    { CR3_ACTION_PAGE_DOWN, DCMD_PAGEDOWN, 1, TapActionGroup::Navigation, N_("Advance one page.") },
    { CR3_ACTION_PAGE_DOWN_10, DCMD_PAGEDOWN, 10, TapActionGroup::Navigation, N_("Advance ten pages.") },
    { CR3_ACTION_PAGE_UP, DCMD_PAGEUP, 1, TapActionGroup::Navigation, N_("Go back one page.") },
    { CR3_ACTION_PAGE_UP_10, DCMD_PAGEUP, 10, TapActionGroup::Navigation, N_("Go back ten pages.") },
    { CR3_ACTION_ZOOM_IN, DCMD_ZOOM_IN, 0, TapActionGroup::Display, N_("Make the book text larger.") },
    { CR3_ACTION_ZOOM_OUT, DCMD_ZOOM_OUT, 0, TapActionGroup::Display, N_("Make the book text smaller.") },
    { CR3_ACTION_BOOKMARKS, MCMD_BOOKMARK_LIST, 0, TapActionGroup::Bookmarks, N_("Open saved reading positions.") },
    { CR3_ACTION_RECENT_BOOKS, MCMD_RECENT_BOOK_LIST, 0, TapActionGroup::Bookmarks, N_("Reopen a recently read book.") },
    { CR3_ACTION_MAIN_MENU, MCMD_MAIN_MENU, 0, TapActionGroup::Controls, N_("Open the CoolReader menu.") },
    { CR3_ACTION_ABOUT, MCMD_ABOUT, 0, TapActionGroup::Controls, N_("Show the CoolReader version.") },
    { CR3_ACTION_SEARCH, MCMD_SEARCH, 0, TapActionGroup::Lookup, N_("Find text in this book.") },
    { CR3_ACTION_DICT, MCMD_DICT, 0, TapActionGroup::Lookup, N_("Look up a word in your dictionaries.") },
    { CR3_ACTION_SETTINGS, MCMD_SETTINGS, 0, TapActionGroup::Controls, N_("Open reading preferences.") },
    { CR3_ACTION_GO_PAGE, MCMD_GO_PAGE, 0, TapActionGroup::Navigation, N_("Enter a page number.") },
    { CR3_ACTION_GO_LINK, MCMD_GO_LINK, 0, TapActionGroup::Navigation, N_("Follow a link in the book.") },
    { CR3_ACTION_PREVIOUS_CHAPTER, DCMD_MOVE_BY_CHAPTER, -1, TapActionGroup::Navigation, N_("Jump to the preceding chapter.") },
    { CR3_ACTION_NEXT_CHAPTER, DCMD_MOVE_BY_CHAPTER, 1, TapActionGroup::Navigation, N_("Jump to the following chapter.") },
    { CR3_ACTION_HISTORY_BACK, DCMD_LINK_BACK, 0, TapActionGroup::Navigation, N_("Return to where you were before a jump.") },
    { CR3_ACTION_GO_FIRST, DCMD_BEGIN, 0, TapActionGroup::Navigation, N_("Jump to the start of the book.") },
    { CR3_ACTION_GO_LAST, DCMD_END, 0, TapActionGroup::Navigation, N_("Jump to the end of the book.") },
    { CR3_ACTION_CITES, MCMD_CITE, 0, TapActionGroup::Bookmarks, N_("Select a passage to save.") },
    { CR3_ACTION_FONT_SIZE, MCMD_SETTINGS_FONTSIZE, 0, TapActionGroup::Display, N_("Choose the text size.") },
#ifdef CR_POCKETBOOK
    { CR3_ACTION_QUICK_MENU, PB_QUICK_MENU, 0, TapActionGroup::Controls, N_("Show shortcuts for common reading tasks.") },
    { CR3_ACTION_PB_MAIN_MENU, PB_CMD_MAIN_MENU, 0, TapActionGroup::Controls, N_("Open the PocketBook home screen.") },
    { CR3_ACTION_PB_CONTENTS, PB_CMD_CONTENTS, 0, TapActionGroup::Navigation, N_("Browse the chapters in this book.") },
    { CR3_ACTION_PB_FRONT_LIGHT, PB_CMD_FRONT_LIGHT, 0, TapActionGroup::Display, N_("Adjust the screen lighting.") },
    { CR3_ACTION_PB_FULL_UPDATE, PB_CMD_FULL_UPDATE, 0, TapActionGroup::Display, N_("Redraw the screen to clear ghosting.") },
    { CR3_ACTION_PB_INVERT_DISPLAY, PB_CMD_INVERT_DISPLAY, 0, TapActionGroup::Display, N_("Swap light and dark colors.") },
    { CR3_ACTION_PB_STATUS_LINE, PB_CMD_STATUS_LINE, 0, TapActionGroup::Display, N_("Show or hide reading status.") },
    { CR3_ACTION_PB_SET_BOOKMARK, PB_CMD_SET_BOOKMARK, 0, TapActionGroup::Bookmarks, N_("Save the current page.") },
    { CR3_ACTION_PB_UNSET_BOOKMARK, PB_CMD_UNSET_BOOKMARK, 0, TapActionGroup::Bookmarks, N_("Remove the bookmark on this page.") },
    { CR3_ACTION_PB_TOGGLE_BOOKMARK, PB_CMD_TOGGLE_BOOKMARK, 0, TapActionGroup::Bookmarks, N_("Add or remove this page’s bookmark.") },
    { CR3_ACTION_PB_TOGGLE_TOUCH_INPUT, PB_CMD_TOGGLE_TOUCH_INPUT, 0, TapActionGroup::Controls, N_("Repeat the gesture to restore touch.") },
    { CR3_ACTION_PB_ENTER_STANDBY, PB_CMD_ENTER_STANDBY, 0, TapActionGroup::Device, N_("Pause reading and enter standby.") },
    #ifdef POCKETBOOK_PRO
    { CR3_ACTION_PB_TASK_MANAGER, PB_CMD_TASK_MANAGER, 0, TapActionGroup::Device, N_("Switch between running apps.") },
    #ifndef POCKETBOOK_PRO_PRO2
    { CR3_ACTION_PB_SYSTEM_PANEL, PB_CMD_SYSTEM_PANEL, 0, TapActionGroup::Device, N_("Show or hide the system panel.") },
    #endif
    { CR3_ACTION_PB_LOCK_DEVICE, PB_CMD_LOCK_DEVICE, 0, TapActionGroup::Device, N_("Lock the PocketBook.") },
    { CR3_ACTION_PB_OTA_UPDATE, PB_CMD_OTA_UPDATE, 0, TapActionGroup::Device, N_("Check for a newer CoolReader version.") },
    #ifdef POCKETBOOK_PRO_FW5
    { CR3_ACTION_PB_OPEN_SYSTEM_PANEL, PB_CMD_OPEN_SYSTEM_PANEL, 0, TapActionGroup::Device, N_("Open the PocketBook system panel.") },
    { CR3_ACTION_PB_FRONT_LIGHT_TOGGLE, PB_CMD_FRONT_LIGHT_TOGGLE, 0, TapActionGroup::Display, N_("Turn the screen lighting on or off.") },
    #endif
    #endif
#endif
    { NULL, 0, 0, TapActionGroup::Count, nullptr }
};

static const char* default_actions_short[] = {
    CR3_ACTION_GO_LINK, CR3_ACTION_DICT, CR3_ACTION_NONE,
    CR3_ACTION_PAGE_UP, CR3_ACTION_QUICK_MENU, CR3_ACTION_PAGE_DOWN,
    CR3_ACTION_CITES, CR3_ACTION_BOOKMARKS, CR3_ACTION_NONE
};

static const char* default_actions_long[] = {
    CR3_ACTION_NONE, CR3_ACTION_NONE, CR3_ACTION_NONE,
    CR3_ACTION_PAGE_UP_10, CR3_ACTION_MAIN_MENU, CR3_ACTION_PAGE_DOWN_10,
    CR3_ACTION_NONE, CR3_ACTION_NONE, CR3_ACTION_NONE
};

class CRControlsMenu;
class CRControlsMenuItem : public CRMenuItem
{
private:
    int _key;
    int _flags;
    int _command;
    int _params;
    CRControlsMenu * _controlsMenu;
    lString32 _settingKey;
    int _defCommand;
    int _defParams;
public:
    bool getCommand( int & cmd, int & params )
    {
        lString32 v = _menu->getProps()->getStringDef(LCSTR(_settingKey), "");
        cmd = _defCommand;
        params = _defParams;
        return splitIntegerList( v, lString32(","), cmd, params );
   }
    /// submenu for options dialog support
    virtual lString32 getSubmenuValue()
    {
        int cmd;
        int params;
        bool isSet = getCommand( cmd, params );
        if(isSet) {
            lString32 res = Utf8ToUnicode(lString8(getCommandName( cmd, params )));
            // TODO: use default flag
            return res;
        }
        return lString32::empty_str;
    }
    /// called on item selection
    virtual int onSelect();
    CRControlsMenuItem( CRControlsMenu * menu, int id, int key, int flags, const CRGUIAccelerator * defAcc );
    virtual void Draw( LVDrawBuf & buf, lvRect & rc, CRRectSkinRef skin, CRRectSkinRef valueSkin, bool selected );
};

class CRControlsMenu : public CRFullScreenMenu
{
    lString32 _accelTableId;
    CRGUIAcceleratorTableRef _baseAccs;
    CRGUIAcceleratorTableRef _overrideCommands;
    lString32 _settingKey;
public:
    CRPropRef getProps() { return _props; }
    lString32 getSettingKey( int key, int flags )
    {
        lString32 res = _settingKey;
        if ( key!=0 )
            res << "." << fmt::decimal(key) << "." << fmt::decimal(flags);
        return res;
    }
    lString32 getSettingLabel( int key, int flags )
    {
        return lString32(getKeyName(key, flags));
    }
    CRMenu * createCommandsMenu(int key, int flags)
    {
        lString32 label = getSettingLabel( key, flags ) + " - " + lString32(_("choose command"));
        lString32 keyid = getSettingKey( key, flags );
        CRMenu * menu = new CRMenu(_wm, this, _id, label, LVImageSourceRef(), LVFontRef(), LVFontRef(), _props, LCSTR(keyid), 8);
        for ( int i=0; i<_overrideCommands->length(); i++ ) {
            const CRGUIAccelerator * acc = _overrideCommands->get(i);
            lString32 cmdLabel = lString32( getCommandName(acc->commandId, acc->commandParam) );
            lString32 cmdValue = lString32::itoa(acc->commandId) << "," << lString32::itoa(acc->commandParam);
            CRMenuItem * item = new CRMenuItem( menu, i, cmdLabel, LVImageSourceRef(), LVFontRef(), cmdValue.c_str());
            menu->addItem(item);
        }
        menu->setAccelerators( getAccelerators() );
        menu->setSkinName(lString32("#settings"));
        menu->setValueFont(_valueFont);
        menu->setFullscreen(true);
        menu->reconfigure( 0 );
        return menu;
    }
    CRControlsMenu(CRMenu * baseMenu, int id, CRPropRef props, lString32 accelTableId, int numItems, lvRect & rc)
    : CRFullScreenMenu( baseMenu->getWindowManager(), id, lString32(_("Controls")), numItems, rc )
    {
        _menu = baseMenu;
        _props = props;
        _baseAccs = _wm->getAccTables().get( accelTableId );
        if (_baseAccs.isNull()) {
            CRLog::error("CRControlsMenu: No accelerators %s", LCSTR(_accelTableId) );
        }
        _accelTableId = accelTableId;
        CRGUIAcceleratorTableRef _overrideKeys = _wm->getAccTables().get( accelTableId + "-override-keys" );
        if ( _overrideKeys.isNull() ) {
            CRLog::error("CRControlsMenu: No table of allowed keys for override accelerators %s", LCSTR(_accelTableId) );
            return;
        }
        _overrideCommands = _wm->getAccTables().get( accelTableId + "-override-commands" );
        if ( _overrideCommands.isNull() ) {
            CRLog::error("CRControlsMenu: No table of allowed commands to override accelerators %s", LCSTR(_accelTableId) );
            return;
        }
        _settingKey = lString32("keymap.") + _accelTableId;
        for ( int i=0; i<_overrideKeys->length(); i++ ) {
            const CRGUIAccelerator * acc = _overrideKeys->get(i);
            CRControlsMenuItem * item = new CRControlsMenuItem(this, i, acc->keyCode, acc->keyFlags,
                         _baseAccs->findKeyAccelerator( acc->keyCode, acc->keyFlags ) );
            addItem(item);
        }
    }

    virtual bool onCommand( int command, int params )
    {
        switch ( command ) {
        case mm_Controls:
            return true;
        default:
            return CRMenu::onCommand( command, params );
        }
    }
};

/// called on item selection
int CRControlsMenuItem::onSelect()
{
    CRMenu * menu = _controlsMenu->createCommandsMenu(_key, _flags);
    _menu->getWindowManager()->activateWindow(menu);
    return 1;
}

class CRTapActionItem : public CRMenuItem
{
    const lString8 &_property;
    CRPropRef _props;
    lString32 _description;
public:
    CRTapActionItem(CRMenu *menu, int id, const char *label, const action_def_t &action,
                    const lString8 &property, CRPropRef props)
        : CRMenuItem(menu, id, label, LVImageSourceRef(), LVFontRef(), lString32(action.action_id).c_str()),
          _property(property), _props(props), _description(_(action.description)) {}

    lString32 getSubmenuValue() override { return _description; }
    CheckState getCheckState() const override
    {
        return _props->getStringDef(_property.c_str(), CR3_ACTION_NONE) == _propValue
            ? CheckState::Checked : CheckState::Unchecked;
    }
    void Draw(LVDrawBuf &buf, lvRect &rc, CRRectSkinRef skin, CRRectSkinRef valueSkin, bool selected) override
    {
        if (_menu->isSettingsEditor()) {
            CRMenuItem::Draw(buf, rc, skin, valueSkin, selected);
            return;
        }
        skin->draw(buf, rc);
        lvRect label(rc), detail(rc);
        label.bottom = rc.top + rc.height() * 3 / 5;
        detail.top = label.bottom;
        skin->drawText(buf, label, _label);
        const auto font = skin->getFont();
        LVFontRef small = fontMan->GetFont(std::max(8, font->getSize() * 3 / 4), 400, false,
                                          css_ff_sans_serif, UnicodeToUtf8(skin->getFontFace()));
        skin->drawText(buf, detail, _description, small);
        _itemDirty = false;
    }
};

class CRTapActionGroup : public CRFullScreenMenu
{
    const lString8 &_property;
protected:
    bool onItemSelect(int index, int params) override
    {
        if (index >= 0 && index < _items.length()) {
            _props->setString(_property.c_str(), _items[index]->getPropValue());
            _menu->closeMenu(0);
        }
        return true;
    }
public:
    CRTapActionGroup(CRMenu *picker, const char *label, const lString8 &property, CRPropRef props, lvRect &rc)
        : CRFullScreenMenu(picker->getWindowManager(), 0, lString32(label), 8, rc), _property(property)
    {
        _menu = picker;
        _props = props;
    }
};

class CRActionsMenu : public CRFullScreenMenu
{
    lString8 _tapProperty;
protected:
    bool onItemSelect(int index, int params) override
    {
        if (index >= 0 && index < _items.length())
            _wm->activateWindow(static_cast<CRMenu *>(_items[index]));
        return true;
    }
public:
    CRActionsMenu(CRMenu *parent, CRPropRef props, lvRect &rc)
        : CRFullScreenMenu(parent->getWindowManager(), 0, lString32(), 8, rc)
    {
        _menu = parent;
        _props = props;
    }

    void setPropertyName(const char *property, int zone)
    {
        _tapProperty = lString8(property).appendDecimal(zone);
        for (int i = 0; i < _items.length(); ++i)
            for (int j = 0; j < static_cast<CRMenu *>(_items[i])->getItems().length(); ++j)
                static_cast<CRMenu *>(_items[i])->getItems()[j]->setItemDirty();
    }

    void addAction(int index, const char *label, lvRect &rc)
    {
        const auto &action = availableActions[index];
        const int groupId = static_cast<int>(action.group) + 1;
        auto *group = static_cast<CRTapActionGroup *>(findItem(groupId));
        if (!group) {
            group = new CRTapActionGroup(this, _(tapActionGroupNames[groupId - 1]), _tapProperty, _props, rc);
            group->setId(groupId);
            group->setAccelerators(_menu->getAccelerators());
            group->setSkinName(U"#settings");
            addItem(group);
        }
        group->addItem(new CRTapActionItem(group, index, label, action, _tapProperty, _props));
    }
};

class CRTapZoneSettings : public CRFullScreenMenu
{
private:
    const char *_propertyName;
    int x0,x1,x2,x3;
protected:
    CRPropRef _props;
    CRActionsMenu *_actionsMenu;
    virtual void drawClient();
    const char * getActionName(int index);
    int getActionIndex(const char *actionId);
    lString32 getActionNameForTapZone(int tapZone);
    void drawTapZonesRow(LVDrawBuf & buf, CRRectSkinRef clientSkin, int row,
                         int rowStart, int rowEnd);
public:
    CRTapZoneSettings(CRMenu * parentMenu, int id, const lString32 & label, CRPropRef props,
                      const char *propName, lvRect & rc) :
        CRFullScreenMenu( parentMenu->getWindowManager(), id,  label, 1, rc ),
        _propertyName(propName), _props(props)
    {
        _menu = parentMenu;
        CRMenu::_props = props;
        setSkinName(lString32("#settings"));
        setAccelerators(parentMenu->getAccelerators());
        _actionsMenu = new CRActionsMenu(this, _props, rc);
        addItem(_actionsMenu);
        for (unsigned group = 0; group < static_cast<unsigned>(TapActionGroup::Count); ++group) {
            for (int i = 0; availableActions[i].action_id; ++i) {
                if (static_cast<unsigned>(availableActions[i].group) != group)
                    continue;
#ifdef CR_POCKETBOOK
                if (availableActions[i].commandId == PB_CMD_FRONT_LIGHT && !isFrontLightSupported())
                    continue;
#ifdef POCKETBOOK_PRO
                if (availableActions[i].commandId == PB_CMD_TASK_MANAGER && !isTaskManagerSupported())
                    continue;
#endif
#endif
                _actionsMenu->addAction(i, getActionName(i), rc);
            }
        }
        _actionsMenu->setAccelerators( parentMenu->getAccelerators() );
        _actionsMenu->setSkinName(lString32("#settings"));
        _actionsMenu->reconfigure( 0 );
    }

    virtual bool onCommand( int command, int params)
    {
        switch (command) {
        case MCMD_CANCEL:
            closeMenu( 0 );
            return true;
        case MCMD_PREV_PAGE:
        case MCMD_OK:
            doCloseMenu(getId(), false, params);
            return true;
        case MCMD_NEXT_ITEM:
        case MCMD_PREV_ITEM:
        case MCMD_NEXT_PAGE:
            return true;
        }
        return CRMenu::onCommand( command, params );
    }

    virtual bool onClientTouch(lvPoint &pt, CRGUITouchEventType evType)
    {
        bool ret = false;
        int selectedZone = getTapZone(pt.x, pt.y, _props);
        if (CRTOUCH_UP == evType || CRTOUCH_DOWN_LONG == evType) {
            _actionsMenu->setPropertyName(_propertyName, selectedZone);
            _actionsMenu->setLabel( getLabel() );
            _wm->activateWindow(_actionsMenu);
            ret = true;
        }
        return ret;
    }
};

class CRTapZoneSettingsMenuItem : public CRMenu
{
private:
    const char *_propName;
public:
    CRTapZoneSettingsMenuItem(CRMenu * parentMenu, CRPropRef props, const char * label, const char * propName)
        : CRMenu(parentMenu->getWindowManager(), parentMenu, mm_touchScreenZones, label, LVImageSourceRef(), LVFontRef(), LVFontRef()),
          _propName(propName)
    {
        _props = props;
    }
    int onSelect()
    {
        if (_items.empty())
            addItem(new CRTapZoneSettings(_menu, mm_touchScreenZones, getLabel(), _props, _propName, _rect));
        _wm->activateWindow(static_cast<CRMenu *>(_items[0]));
        return 1;
    }
};

const char * CRTapZoneSettings::getActionName(int index)
{
    const char * name;
    if ( index == 0 )
        name = _("(No action)");
    else
        name = getCommandName( availableActions[index].commandId,
                              availableActions[index].commandParam );
    return name;
}

int CRTapZoneSettings::getActionIndex(const char *actionId)
{
    lString32 id(actionId);
    int ret = 0;
    for ( int i=0; availableActions[i].action_id; i++ ) {
        if ( id == availableActions[i].action_id ) {
            ret = i;
            break;
        }
    }
    return ret;
}

lString32 CRTapZoneSettings::getActionNameForTapZone(int tapZone)
{
    lString32 value = _props->getStringDef(lString8(_propertyName).appendDecimal(tapZone).c_str(),
                                           CR3_ACTION_NONE);
    return lString32(getActionName(getActionIndex(LCSTR(value))));

}

void CRTapZoneSettings::drawTapZonesRow(LVDrawBuf & buf, CRRectSkinRef clientSkin,
                                        int row, int rowStart, int rowEnd)
{
    int startZone = row * 3 + 1;
    if ( x1 > x0 ) {
        lvRect tapRc(x0,rowStart,x1,rowEnd);
        clientSkin->drawText(buf, tapRc,
                             getActionNameForTapZone(startZone));
    }
    if ( x2 > x1 ) {
        lvRect tapRc(x1,rowStart,x2,rowEnd);
        clientSkin->drawText(buf, tapRc,
                             getActionNameForTapZone(startZone + 1));
    }
    if ( x2 < x3 ) {
        lvRect tapRc(x2,rowStart,x3,rowEnd);
        clientSkin->drawText(buf, tapRc,
                             getActionNameForTapZone(startZone + 2));
    }
}

void CRTapZoneSettings::drawClient()
{
    lvRect rc;
    if ( !_pageUpdate || !getClientRect( rc ) )
        return;

    LVDrawBuf & buf = *_wm->getScreen()->getCanvas();
    CRMenuSkinRef skin = getSkin();
    CRRectSkinRef clientSkin = skin->getClientSkin();

    lUInt32 cl = 0x000000;
    if ( !clientSkin.isNull() ) {
        clientSkin->draw( buf, rc );
        cl = clientSkin->getTextColor();
        if (isSettingsEditor()) {
            CRRectSkinRef textSkin(new CRRectSkin());
            textSkin->setFontFace(clientSkin->getFontFace());
            textSkin->setFontSize(settingsFont(true)->getHeight());
            textSkin->setTextColor(cl);
            textSkin->setTextAlign(SKIN_HALIGN_CENTER | SKIN_VALIGN_CENTER);
            clientSkin = textSkin;
        }
        x0 = rc.left;
        x1 = x0 + rc.width() * _props->getIntDef(PROP_TAP_ZONE_WIDTH_1, 33) / 100;
        x2 = x1 + rc.width() * _props->getIntDef(PROP_TAP_ZONE_WIDTH_2, 33) / 100;
        x3 = rc.right;
        int y = rc.top;
        int y1 = y + rc.height() * _props->getIntDef(PROP_TAP_ZONE_HEIGHT_1, 33) / 100;
        int y2 = y1 + rc.height() * _props->getIntDef(PROP_TAP_ZONE_HEIGHT_2, 33) / 100;
        if ( x1 > x0 && x1 < rc.right )
            buf.FillRect(x1, rc.top, x1+1, rc.bottom, cl);
        if ( x2 > x1 && x2 < rc.right )
            buf.FillRect(x2, rc.top, x2+1, rc.bottom, cl);
        if ( y1 > y ) {
            if ( y1 < rc.bottom )
                buf.FillRect(rc.left, y1, rc.right, y1+1, cl);
            drawTapZonesRow(buf, clientSkin, 0, y, y1);
        }
        if ( y2 > y1 ) {
            if ( y2 < rc.bottom)
                buf.FillRect(rc.left, y2, rc.right, y2+1, cl);
            drawTapZonesRow(buf, clientSkin, 1, y1, y2);
        }
        if (y2 < rc.bottom) {
            drawTapZonesRow(buf, clientSkin, 2, y2, rc.bottom);
        }
    } else {
        buf.FillRect(rc, 0xFFFFFF);
    }
    if (!_controlsCreated)
        addControl(new CRClientControl(this, rc));
}

void initTapDefaultActions(CRPropRef props)
{

    for( unsigned i=0; i < sizeof(default_actions_short)/sizeof(default_actions_short[0]); i++ ) {
        lString8 property(PROP_TAP_ZONE_ACTION);
        property.appendDecimal(i + 1);
        props->setStringDef(property.c_str(), default_actions_short[i]);
    }
    for( unsigned i=0; i < sizeof(default_actions_long)/sizeof(default_actions_long[0]); i++ ) {
        lString8 property(PROP_TAP_ZONE_ACTION_LONG);
        property.appendDecimal(i + 1);
        props->setStringDef(property.c_str(), default_actions_long[i]);
    }
}

void getCommandForTapZone(int tapZone, CRPropRef props, bool longTap, int &command, int &param)
{
    lString8 property;
    if ( longTap ) {
        property = PROP_TAP_ZONE_ACTION_LONG;
    } else {
        property = PROP_TAP_ZONE_ACTION;
    }
    property.appendDecimal(tapZone);
    lString32 value = props->getStringDef(property.c_str(), CR3_ACTION_NONE);
    command = param = 0;
    for ( int i=0; availableActions[i].action_id; i++ ) {
        if ( value == availableActions[i].action_id ) {
            command = availableActions[i].commandId;
            param = availableActions[i].commandParam;
            break;
        }
    }
}

CRControlsMenuItem::CRControlsMenuItem( CRControlsMenu * menu, int id, int key, int flags, const CRGUIAccelerator * defAcc )
: CRMenuItem(menu, id, getKeyName(key, flags), LVImageSourceRef(), LVFontRef() ), _key( key ), _flags(flags)
{
    _defCommand = _defParams = 0;
    if ( defAcc ) {
        _defCommand = defAcc->commandId;
        _defParams = defAcc->commandParam;
    }
    _controlsMenu = menu;
    _settingKey = menu->getSettingKey( key, flags );
}

void CRControlsMenuItem::Draw( LVDrawBuf & buf, lvRect & rc, CRRectSkinRef skin, CRRectSkinRef valueSkin, bool selected )
{
    if (_menu && _menu->isSettingsEditor()) {
        CRMenuItem::Draw(buf, rc, skin, valueSkin, selected);
        return;
    }
    // lvRect itemBorders = skin->getBorderWidths();
    skin->draw( buf, rc );
    buf.SetTextColor( skin->getTextColor() );
    buf.SetBackgroundColor( skin->getBackgroundColor() );
    lvRect textRect = rc;
    // lvRect borders = skin->getBorderWidths();
    //textRect.shrinkBy(borders);
    skin->drawText(buf, textRect, _label);
    lString32 s = getSubmenuValue();
    if ( s.empty() )
        s = lString32(_("[Command is not assigned]"));
    //_menu->getValueFont()->DrawTextString( &buf, rc.right - w - 8, rc.top + hh/2 - _menu->getValueFont()->getHeight()/2, s.c_str(), s.length(), U'?', NULL, false, 0 );
    valueSkin->drawText(buf, textRect, s);
}

bool CRSettingsMenu::onCommand( int command, int params )
{
#ifdef POCKETBOOK_FW6
    if (command == DCMD_BUTTON_PRESSED && params == BTN_SETTINGS_SEARCH && _searchMenu) {
        _searchMenu->onSelect();
        return true;
    }
#endif
    switch ( command ) {
    case mm_Controls:
        {
        }
        return true;
    default:
        return CRMenu::onCommand( command, params );
    }
}

#if CR_INTERNAL_PAGE_ORIENTATION==1 || defined(CR_POCKETBOOK)
CRMenu * CRSettingsMenu::createOrientationMenu( CRGUIWindowManager * wm, CRMenu * mainMenu, CRPropRef props )
{
    item_def_t page_orientations[] = {
        {_("0` (Portrait)"), "0"},
        {_("90 `"), "1"},
        {_("180 `"), "2"},
        {_("270 `"), "3"},
        {NULL, NULL},
    };

    LVFontRef valueFont( fontMan->GetFont( VALUE_FONT_SIZE, 400, true, css_ff_sans_serif, lString8("Arial")) );
#ifdef CR_POCKETBOOK
    const char * propName = PROP_POCKETBOOK_ORIENTATION;
#else
    const char * propName = PROP_ROTATE_ANGLE;
#endif
    CRMenu * orientationMenu = new CRMenu(wm, mainMenu, mm_Orientation,
            lString32(_("Page orientation")), "cr3_option_orientation", LVFontRef(),
                                          valueFont, props,  propName);
    if(NULL == mainMenu) {
        orientationMenu->setItemIcon( wm->getSkin()->getImage( U"cr3_option_orientation" ));
    }
    addMenuItems( orientationMenu, wm->getAccTables().get("menu"), page_orientations );
    orientationMenu->reconfigure( 0 );

    return orientationMenu;
}
#endif

DECL_DEF_CR_FONT_SIZES;
static int cr_status_font_sizes[MAX_STATUS_FONT_SIZE - MIN_STATUS_FONT_SIZE + 1];

class FontSizeMenu : public CRMenu
{
public:
    FontSizeMenu(  CRGUIWindowManager * wm, CRMenu * parentMenu, LVFontRef valueFont, const char *imageId,
                 CRPropRef props, const char * propName  )
    : CRMenu( wm, parentMenu, mm_FontSize,
              _("Font size"), imageId, LVFontRef(), valueFont, props, propName, 10 )
    {
        _fullscreen = true;
    }

    /// submenu for options dialog support
    virtual lString32 getSubmenuValue()
    { 
        return getProps()->getStringDef( UnicodeToUtf8(getPropName()).c_str(), "32" )
            + (isSettingsEditor() ? U" px" : U"");
    }
};

class OnDemandFontMenuItem : public CRMenuItem
{
    int _size;
    int _weight;
    bool _italic;
    css_font_family_t _family;
    lString8 _typeface;
    lString8 _deftypeface;
    public:
    OnDemandFontMenuItem( CRMenu * menu, int id, lString32 label, LVImageSourceRef image, const lChar32 * propValue,
                          int size, int weight, bool italic, css_font_family_t family, lString8 typeface, lString8 deftypeface )
    : CRMenuItem(menu, id, LCSTR(label), image, LVFontRef(), propValue)
    , _size(size), _weight(weight), _italic(italic), _family(family), _typeface(typeface), _deftypeface(deftypeface)
    {
    }
    /// item label font
    virtual LVFontRef getFont()
    {
        if ( _defFont.isNull() ) {
            CRLog::trace("Creating font %s[%d] on demand", _typeface.c_str(), _size);
            _defFont = fontMan->GetFont( _size, _weight, _italic, _family, _typeface);
            LVFont::glyph_info_t glyph;
            if ( !_defFont->getGlyphInfo('A', &glyph) ) {
                _defFont = fontMan->GetFont( _size, _weight, _italic, _family, _deftypeface);
            }
        }
        return _defFont;
    }
};

CRMenu * CRSettingsMenu::createFontSizeMenu( CRGUIWindowManager * wm, CRMenu * mainMenu, int *fontSizes,
                                            unsigned sizesCount, const char *imageId, CRPropRef props,
                                            const char * propName )
{
    lString32Collection list;
    fontMan->getFaceList( list );
    lString8 fontFace = UnicodeToUtf8(props->getStringDef( PROP_FONT_FACE, UnicodeToUtf8(list[0]).c_str() ));
    CRMenuSkinRef skin = wm->getSkin()->getMenuSkin(U"#settings");
    LVFontRef valueFont = skin->getValueSkin()->getFont();
    CRMenu * fontSizeMenu;
    fontSizeMenu = new FontSizeMenu(wm, mainMenu, valueFont, imageId, props, propName );
    for ( unsigned i=0; i<sizesCount; i++ ) {
        char defvalue[400];
        sprintf( defvalue, "%d %s", fontSizes[i], _("The quick brown fox jumps over lazy dog") );
        fontSizeMenu->addItem( new OnDemandFontMenuItem( fontSizeMenu, 0,
                        lString32(defvalue),
                        LVImageSourceRef(), lString32::itoa(fontSizes[i]).c_str(),
                        fontSizes[i], 400, false, css_ff_sans_serif, fontFace, UnicodeToUtf8(skin->getItemSkin()->getFontFace())) );
    }
    fontSizeMenu->setSettingsStepper();
    fontSizeMenu->setAccelerators( wm->getAccTables().get("menu") );
    //fontSizeMenu->setAccelerators( _menuAccelerators );
    fontSizeMenu->setSkinName(lString32("#settings"));
    //fontSizeMenu->setSkinName(lString32("#main"));
    fontSizeMenu->reconfigure( 0 );
    if(NULL != mainMenu) {
        mainMenu->addItem(fontSizeMenu);
    } else {
        fontSizeMenu->setItemIcon(wm->getSkin()->getImage( lString32(imageId) ));
    }
    return fontSizeMenu;
}

void CRSettingsMenu::addMenuItems( CRMenu * menu, CRGUIAcceleratorTableRef menuAccelerators,
                                  item_def_t values[] )
{
    for ( int i=0; values[i].translate_default; i++)
        menu->addItem( new CRMenuItem( menu, i,
            lString32(values[i].translate_default),
            LVImageSourceRef(),
            LVFontRef(), Utf8ToUnicode(lString8(values[i].value)).c_str() ) );
    menu->setAccelerators( menuAccelerators );
    menu->setSkinName(lString32("#settings"));
    menu->reconfigure( 0 );
}

//This is to avoid toggleSubmenuValue() when number of items <= 3 in CRMenu,
//because it doesn't work well when style value is empty (inherited)
class CRStyleMenu : public CRMenu
{
public:
    CRStyleMenu( CRGUIWindowManager * wm, CRMenu * parentMenu, int id, const char * label, const char * imageId, LVFontRef valueFont,
                CRPropRef props, const char * propName=NULL)
        : CRMenu(wm, parentMenu, id, label, imageId, LVFontRef(), valueFont, props, propName)
    {
    }

    int onSelect()
    {
        if (isSubmenu()) {
            // show menu
            _wm->activateWindow( (CRMenu *)this );
            return 1;
        }
        return 0;
    }

#if 0
    void toggleSubmenuValue()
    {
        if ( !isSubmenu() || _propName.empty() || _props.isNull() )
            return;
        lString32 value = getProps()->getStringDef(
                                   UnicodeToUtf8(getPropName()).c_str(), "");
        for ( int i=0; i<_items.length(); i++ ) {
            if ( value==(_items[i]->getPropValue()) ) {
                int n = (i + 1) % _items.length();
                getProps()->setString(UnicodeToUtf8(getPropName()).c_str(), _items[n]->getPropValue() );
                return;
            }
        }
    }
#endif

    bool onItemSelect(int itemId, int param = 0 )
    {
        if (itemId < 0 || itemId >= _items.length()) {
                CRLog::error( "CRMenu::onItemSelect() - invalid selection: %d", itemId);
                return true;
        }

        CRMenuItem * item = _items[itemId];

        if (item->onSelect() > 0)
            return true;

        if (item->isSubmenu()) {
            // show menu
            _wm->activateWindow( (CRMenu *)item );
        } else {
            if ( !getPropName().empty() ) {
                // set property
                _props->setString( UnicodeToUtf8(getPropName()).c_str(), item->getPropValue() );
                doCloseMenu(getId());
            } else
                // command menu item
                doCloseMenu(item->getId(), true, param);
        }
        return true;
    }
};

class CRSkinSelectMenu : public CRMenu
{
public:
    CRSkinSelectMenu( CRGUIWindowManager * wm, CRMenu * parentMenu, int id, const char * label, LVFontRef valueFont, CRPropRef props)
        : CRMenu(wm, parentMenu, id, label, LVImageSourceRef(), LVFontRef(), valueFont, props, PROP_SKIN_FILE)
    {
    }

    int onSelect()
    {
        if (isSubmenu()) {
            // show menu
            _wm->activateWindow( (CRMenu *)this );
            return 1;
        }
        return 0;
    }

    bool onItemSelect(int itemId, int param = 0 )
    {
        if (itemId < 0 || itemId >= _items.length()) {
                CRLog::error( "CRMenu::onItemSelect() - invalid selection: %d", itemId);
                return true;
        }

        CRMenuItem * item = _items[itemId];

        if (item->onSelect() > 0)
            return true;

        if (item->isSubmenu()) {
            // show menu
            _wm->activateWindow( (CRMenu *)item );
        } else {
            // set property
            if (isSettingsEditor() || _wm->setSkin(item->getPropValue()))
                _props->setString( UnicodeToUtf8(getPropName()).c_str(), item->getPropValue() );
            doCloseMenu(getId());
        }
        return true;
    }
};

CRMenu * CRSettingsMenu::createFontFaceMenuItem( CRMenu * mainMenu, LVFontRef valueFont, int id,
                                                const char * label, const char * imageId, const char * propName)
{
    CRMenu * fontFaceMenu = new CRMenu(_wm, mainMenu, id, label, imageId, LVFontRef(), valueFont,
                                       props, propName );
    fontFaceMenu->setSkinName(lString32("#settings"));
    CRLog::trace("getting font face list");
    lString32Collection list;
    fontMan->getFaceList( list );
    CRLog::trace("faces found: %d", list.length());
    lString8 defFont = UnicodeToUtf8(getSkin()->getItemSkin()->getFontFace());
    for ( int i=0; i<(int)list.length(); i++ ) {
        fontFaceMenu->addItem( new OnDemandFontMenuItem( fontFaceMenu, i,
                                                        list[i], LVImageSourceRef(), list[i].c_str(),
                                                        mainMenu->isSettingsEditor() ? mainMenu->settingsFont()->getSize() : MENU_FONT_FACE_SIZE, 400,
                                                        false, css_ff_sans_serif, UnicodeToUtf8(list[i]), defFont) );
    }
    fontFaceMenu->setFullscreen( true );
    fontFaceMenu->setAccelerators( _menuAccelerators );
    fontFaceMenu->reconfigure( 0 );
    mainMenu->addItem(fontFaceMenu);
    return fontFaceMenu;
}

CRMenu * CRSettingsMenu::createStyleMenuItem(CRMenu * menu, LVFontRef valueFont, const char * label,
                                             const char * imageId, lString8 property, item_def_t values[])
{
    CRMenu * menuItem;
    menuItem = new CRStyleMenu(_wm, menu, _menuItemId++,
                               label, imageId, valueFont, props,  property.c_str());
    addMenuItems(menuItem, _menuAccelerators, values);
    menu->addItem( menuItem );
    return menuItem;
}

void CRSettingsMenu::createStyleMenuItems(CRMenu * menu, LVFontRef valueFont, const char *prefix )
{
    item_def_t css_align_options[] = {
        {"-", ""}, // inherited
        {_("Justify"), "text-align: justify"},
        {C_("CSS", "Left"), "text-align: left"},
        {_("Center"), "text-align: center"},
        {C_("CSS", "Right"), "text-align: right"},
        {NULL, NULL}
    };

    item_def_t ident_options[] = {
        {"-", ""}, // inherited
        {_("No indent"), "text-indent: 0em"},
        {_("Small indent"), "text-indent: 1.2em"},
        {_("Big indent"), "text-indent: 2em"},
        {_("Small outdent"), "text-indent: -1.2em"},
        {_("Big outdent"), "text-indent: -2em"},
        {NULL, NULL}
    };

    item_def_t font_face_options[] = {
        {"-", ""}, // inherited
        {_("[Default sans-serif font]"), "font-family: sans-serif"},
        {_("[Default serif font]"), "font-family: serif"},
        {_("[Default monospace font]"), "font-family: \"Courier New\", \"Courier\", monospace"},
        {NULL, NULL}
    };

    item_def_t font_size_options[] = {
        {"-", ""}, // inherited
        {_("Bigger (105%)"), "font-size: 105%"},
        {_("Bigger (110%)"), "font-size: 110%"},
        {_("Bigger (115%)"), "font-size: 115%"},
        {_("Bigger (120%)"), "font-size: 120%"},
        {_("Bigger (150%)"), "font-size: 150%"},
        {_("Smaller (95%)"), "font-size: 95%"},
        {_("Smaller (90%)"), "font-size: 90%"},
        {_("Smaller (85%)"), "font-size: 85%"},
        {_("Smaller (80%)"), "font-size: 80%"},
        {_("Smaller (70%)"), "font-size: 70%"},
        {_("Smaller (60%)"), "font-size: 60%"},
        {NULL, NULL}
    };

    item_def_t font_weight_options[] = {
        {"-", ""}, // inherited
        {_("Normal"), "font-weight: normal"},
        {_("Bold"), "font-weight: bold"},
        {_("Bolder"), "font-weight: bolder"},
        {_("Lighter"), "font-weight: lighter"},
        {NULL, NULL}
    };

    item_def_t font_style_options[] = {
        {"-", ""}, // inherited
        {_("Normal"), "font-style: normal"},
        {_("Italic"), "font-style: italic"},
        {NULL, NULL}
    };

    item_def_t line_height_options[] = {
        {"-", ""}, // inherited
        {"75%", "line-height: 75%"},
        {"80%", "line-height: 80%"},
        {"85%", "line-height: 85%"},
        {"90%", "line-height: 90%"},
        {"95%", "line-height: 95%"},
        {"100%", "line-height: 100%"},
        {"105%", "line-height: 105%"},
        {"110%", "line-height: 110%"},
        {"115%", "line-height: 115%"},
        {"120%", "line-height: 120%"},
        {"130%", "line-height: 130%"},
        {"140%", "line-height: 140%"},
        {"150%", "line-height: 150%"},
        {NULL, NULL}
    };

    item_def_t font_letter_spacing[] = {
        {"-", ""}, // inherited
        {"0px", "letter-spacing: 0px"},
        {"1px", "letter-spacing: 1px"},
        {"2px", "letter-spacing: 2px"},
        {"3px", "letter-spacing: 3px"},
        {"4px", "letter-spacing: 4px"},
        {"5px", "letter-spacing: 5px"},
        {NULL, NULL}
    };

    item_def_t text_decoration_options[] = {
        {"-", ""}, // inherited
        {_("None"), "text-decoration: none"},
        {_("Underline"), "text-decoration: underline"},
        {_("Line through"), "text-decoration: line-through"},
        {_("Overline"), "text-decoration: overline"},
        {NULL, NULL}
    };

    item_def_t vertical_align_options[] = {
        {"-", ""}, // inherited
        {_("Baseline"), "vertical-align: baseline"},
        {_("Subscript"), "vertical-align: sub"},
        {_("Superscript"), "vertical-align: super"},
        {NULL, NULL}
    };

    item_def_t font_color_options[] = {
        {"-", ""}, // inherited
        {_("Black"), "color: black"},
        {_("Gray"), "color: gray"},
        {_("White"), "color: white"},
        {NULL, NULL}
    };

    item_def_t background_color_options[] = {
        {"-", ""}, // inherited
        {_("Black"), "background-color: black"},
        {_("Gray"), "background-color: gray"},
        {_("White"), "background-color: white"},
        {NULL, NULL}
    };

    item_def_t margin_top_options[] = {
        {"-", ""}, // inherited
        {"0", "margin-top: 0em"},
        {_("0.2 of line height"), "margin-top: 0.2em"},
        {_("0.3 of line height"), "margin-top: 0.3em"},
        {_("0.5 of line height"), "margin-top: 0.5em"},
        {_("1 line height"), "margin-top: 1em"},
        {_("2 of line height"), "margin-top: 2em"},
        {NULL, NULL}
    };

    item_def_t margin_bottom_options[] = {
        {"-", ""}, // inherited
        {"0", "margin-bottom: 0em"},
        {_("0.2 of line height"), "margin-bottom: 0.2em"},
        {_("0.3 of line height"), "margin-bottom: 0.3em"},
        {_("0.5 of line height"), "margin-bottom: 0.5em"},
        {_("1 line height"), "margin-bottom: 1em"},
        {_("2 of line height"), "margin-bottom: 2em"},
        {NULL, NULL}
    };

    item_def_t margin_left_options[] = {
        {"-", ""}, // inherited
        {"0", "margin-left: 0em"},
        {_("0.5 of line height"), "margin-left: 0.5em"},
        {_("1 line height"), "margin-left: 1em"},
        {_("1.5 of line height"), "margin-left: 1.5em"},
        {_("2 of line height"), "margin-left: 2em"},
        {_("4 of line height"), "margin-left: 4em"},
        {/* xgettext:no-c-format */ _("5% of line width"), "margin-left: 5%"},
        {/* xgettext:no-c-format */ _("10% of line width"), "margin-left: 10%"},
        {/* xgettext:no-c-format */ _("15% of line width"), "margin-left: 15%"},
        {/* xgettext:no-c-format */ _("20% of line width"), "margin-left: 20%"},
        {/* xgettext:no-c-format */ _("30% of line width"), "margin-left: 30%"},
        {NULL, NULL}
    };

    item_def_t margin_right_options[] = {
        {"-", ""}, // inherited
        {"0", "margin-right: 0em"},
        {_("0.5 of line height"), "margin-right: 0.5em"},
        {_("1 line height"), "margin-right: 1em"},
        {_("1.5 of line height"), "margin-right: 1.5em"},
        {_("2 of line height"), "margin-right: 2em"},
        {_("4 of line height"), "margin-right: 4em"},
        {/* xgettext:no-c-format */ _("5% of line width"), "margin-right: 5%"},
        {/* xgettext:no-c-format */ _("10% of line width"), "margin-right: 10%"},
        {/* xgettext:no-c-format */ _("15% of line width"), "margin-right: 15%"},
        {/* xgettext:no-c-format */ _("20% of line width"), "margin-right: 20%"},
        {/* xgettext:no-c-format */ _("30% of line width"), "margin-right: 30%"},
        {NULL, NULL}
    };
    createStyleMenuItem(menu, valueFont, _("Text alignment"), "cr3_style_text_align",
                    lString8(prefix) + ".align", css_align_options);
    createStyleMenuItem(menu, valueFont, _("First line indent"), "cr3_style_text_indent",
                    lString8(prefix) + ".text-indent", ident_options);

    CRMenu * menuItem = createStyleMenuItem(menu, valueFont, _("Font face"), "cr3_style_font_face",
                                        lString8(prefix) + ".font-face", font_face_options);
    lString32Collection list;
    fontMan->getFaceList( list );
    lString8 defFont = UnicodeToUtf8(getSkin()->getItemSkin()->getFontFace());

    for ( int i=0; i<(int)list.length(); i++ ) {
        lString32 fontFamily = lString32("font-family: ") + list[i];
        menuItem->addItem( new OnDemandFontMenuItem( menuItem, i,
                                                    list[i], LVImageSourceRef(), fontFamily.c_str(),
                                                    MENU_FONT_FACE_SIZE, 400,
                                                    false, css_ff_sans_serif, UnicodeToUtf8(list[i]), defFont) );
    }

    createStyleMenuItem(menu, valueFont, _("Font size"), "cr3_style_font_size",
                    lString8(prefix) + ".font-size", font_size_options);
    createStyleMenuItem(menu, valueFont, _("Font weight"), "cr3_style_font_weight",
                    lString8(prefix) + ".font-weight", font_weight_options);
    createStyleMenuItem(menu, valueFont, _("Font style"), "cr3_style_font_style",
                    lString8(prefix) + ".font-style", font_style_options);
    createStyleMenuItem(menu, valueFont, _("Interline space"), "cr3_style_line_height",
                    lString8(prefix) + ".line-height", line_height_options);
    createStyleMenuItem(menu, valueFont, _("Letter spacing"), "cr3_style_letter_spacing",
                    lString8(prefix) + ".letter-spacing", font_letter_spacing);
    createStyleMenuItem(menu, valueFont, _("Text decoration"), "cr3_style_text_decor",
                    lString8(prefix) + ".text-decoration", text_decoration_options);
    createStyleMenuItem(menu, valueFont, _("Text vertical alignment"), "cr3_style_text_valign",
                    lString8(prefix) + ".vertical-align", vertical_align_options);
    createStyleMenuItem(menu, valueFont, _("Text color"), "cr3_style_text_color",
                    lString8(prefix) + ".color", font_color_options);
    createStyleMenuItem(menu, valueFont, _("Background color"), "cr3_style_back_color",
                    lString8(prefix) + ".background-color", background_color_options);
    createStyleMenuItem(menu, valueFont, _("Margin before"), "cr3_style_margin_before",
                    lString8(prefix) + ".margin-top", margin_top_options);
    createStyleMenuItem(menu, valueFont, _("Margin after"), "cr3_style_margin_after",
                    lString8(prefix) + ".margin-bottom", margin_bottom_options);
    createStyleMenuItem(menu, valueFont, _("Margin left"), "cr3_style_margin_left",
                    lString8(prefix) + ".margin-left",  margin_left_options);
    createStyleMenuItem(menu, valueFont, _("Margin right"), "cr3_style_margin_right",
                    lString8(prefix) + ".margin-right", margin_right_options);
}

CRMenu * CRSettingsMenu::createSettingsMenuItem(CRMenu * menu, int id, const char * label, const char *imageId,
                                                LVFontRef valueFont, const char * propName, item_def_t values[])
{
    CRMenu * menuItem;
    menuItem = new CRMenu(_wm, menu, id, label,
                          imageId, LVFontRef(), valueFont, props, propName);
    addMenuItems(menuItem, _menuAccelerators, values);
    if (!strcmp(propName, PROP_INTERLINE_SPACE) || !strcmp(propName, PROP_PAGE_MARGIN_TOP) ||
        !strcmp(propName, PROP_PAGE_MARGIN_BOTTOM) || !strcmp(propName, PROP_PAGE_MARGIN_LEFT) ||
        !strcmp(propName, PROP_PAGE_MARGIN_RIGHT)) menuItem->setSettingsStepper();
    menu->addItem( menuItem );
    return menuItem;
}

// Group captions describe what is inside without constructing any book layout.
class CRSettingsGroupMenu : public CRMenu {
    lString32 _description;
public:
    CRSettingsGroupMenu(CRGUIWindowManager *wm, CRMenu *parent, int id,
                        const char *label, const char *description, LVFontRef valueFont)
        : CRMenu(wm,parent,id,label,"",LVFontRef(),valueFont,CRPropRef()),
          _description(description) {}
    virtual lString32 getSubmenuValue() { return _description; }
    virtual int onSelect() { getWindowManager()->activateWindow(this); return 1; }
};

#ifdef POCKETBOOK_FW6
class CRQuickMenuSlot : public CRMenu {
    const PBQuickMenuSlot &_slot;

public:
    CRQuickMenuSlot(CRMenu *parent, int id, const PBQuickMenuSlot &slot, LVFontRef valueFont, CRPropRef props)
        : CRMenu(parent->getWindowManager(), parent, id, _(slot.label), "", LVFontRef(), valueFont,
                 props, slot.property), _slot(slot)
    {
        setAccelerators(parent->getAccelerators());
        setSkinName(U"#settings");
        props->setStringDef(slot.property, "device");
        // An unknown ID behaves like Device default when the reader opens the slot.
        if (!pbQuickMenuAction(props, slot))
            props->setString(slot.property, "device");
        for (const auto &action : pbQuickMenuActions())
            addItem(new CRMenuItem(this, _items.length() + 1, lString32(_(action.label)),
                                   LVImageSourceRef(), LVFontRef(), lString32(action.id).c_str()));
    }

    void Draw(LVDrawBuf &buf, lvRect &rect, CRRectSkinRef skin, CRRectSkinRef valueSkin, bool selected) override
    {
        const int size = std::min(rect.height() / 2, 54);
        const int inset = size / 3;
        const int top = rect.top + (rect.height() - size) / 2;
        lvRect label(rect);
        label.left += size + inset;
        CRMenu::Draw(buf, label, skin, valueSkin, selected);
        const auto *action = pbQuickMenuAction(_props, _slot);
        pbQuickMenuDrawGlyph(buf, _wm->getSkin(), action ? action->icon : _slot.icon,
                            lvRect(rect.left + inset, top, rect.left + inset + size, top + size));
    }
};

class CRQuickMenuDefaults : public CRMenuItem {
    CRPropRef _props;
public:
    CRQuickMenuDefaults(CRMenu *menu, CRPropRef props)
        : CRMenuItem(menu, 0, lString32(_("Restore defaults")), LVImageSourceRef(), LVFontRef()), _props(props) {}
    int onSelect() override
    {
        for (const auto &slot : pbQuickMenuSlots())
            _props->setString(slot.property, "device");
        _menu->invalidateControls();
        _menu->setDirty();
        _menu->getWindowManager()->update(true);
        return 1;
    }
};

class CRSettingsSearchMenu : public CRSettingsGroupMenu {
    class Row : public CRMenuItem {
        lString32 _detail;
    public:
        Row(CRMenu *menu, const lString32 &title, const lString32 &detail)
            : CRMenuItem(menu, 0, title, LVImageSourceRef(), LVFontRef()), _detail(detail) {}
        lString32 getSubmenuValue() override { return _detail; }
    };

    struct Match {
        CRMenu *control;
        std::vector<CRMenu *> parents;
    };
    std::vector<Match> _matches;
    lString32 _query;

    static lString32 searchText(lString32 text)
    {
        text.trim().trimDoubleSpaces(false, false);
        return text.lowercase();
    }

    void collect(CRMenu *group, const lString32 &path, const lString32 &query,
                 std::vector<CRMenu *> &parents)
    {
        auto &items = group->getItems();
        for (int i = 0; i < items.length(); ++i) {
            if (!items[i]->isSubmenu())
                continue;
            auto *control = static_cast<CRMenu *>(items[i]);
            const auto title = control->getLabel();
            if (!title.empty() && searchText(title).pos(query) >= 0) {
                _matches.push_back({control, parents});
                addItem(new Row(this, title, path));
            }
            // Option rows and tap-zone actions belong to their original control.
            if (control->getPropName().empty() && !dynamic_cast<CRTapZoneSettingsMenuItem *>(control)) {
                parents.push_back(control);
                collect(control, parents.size() == 1 ? title : path + U" / " + title, query, parents);
                parents.pop_back();
            }
        }
    }

    void openKeyboard()
    {
        pbOpenSettingsSearchKeyboard(_wm, _query, [this](const lString32 &query) {
            _query = query;
            _items.clear();
            _matches.clear();
            _topItem = 0;
            _selectedItem = -1;
            addItem(new Row(this, lString32(_("Search")), _query));
            std::vector<CRMenu *> parents;
            collect(_menu, _menu->getLabel(), searchText(query), parents);
            if (_matches.empty())
                addItem(new Row(this, lString32(_("No matching settings.")), lString32()));
            invalidateControls();
            reconfigure(0);
            _wm->activateWindow(this);
            _wm->update(true);
        });
    }

protected:
    bool onItemSelect(int index, int) override
    {
        if (index == 0) {
            openKeyboard();
        } else if (index > 0 && static_cast<size_t>(index) <= _matches.size()) {
            const auto &match = _matches[index - 1];
            for (auto *parent : match.parents)
                _wm->activateWindow(parent);
            if (match.control->onSelect() <= 0)
                _wm->activateWindow(match.control);
        }
        return true;
    }

public:
    CRSettingsSearchMenu(CRMenu *parent, int id, LVFontRef valueFont)
        : CRSettingsGroupMenu(parent->getWindowManager(), parent, id, _("Search Settings"), "", valueFont)
    {
        setSkinName(U"#settings");
        setAccelerators(parent->getAccelerators());
    }

    int onSelect() override
    {
        openKeyboard();
        return 1;
    }
};

void CRSettingsMenu::drawTitleBar()
{
    if (!_searchMenu || !_wm->getScreen()->isTouchSupported()) {
        CRMenu::drawTitleBar();
        return;
    }
    drawReaderHeader(_label, _settingsScope, settingsFont(), settingsFont(true),
                     lString32(_("Cancel")), lString32(_("Done")), BTN_SETTINGS_DONE, true);
}

void CRSettingsMenu::destroyMenu()
{
    if (_searchMenu)
        _searchMenu->destroyMenu();
    CRMenu::destroyMenu();
}

class CRDefaultReaderItem : public CRMenuItem {
    const unsigned &_selection;
    lString32 _formats;
public:
    CRDefaultReaderItem(CRMenu *menu, const unsigned &selection, pbassoc::Group group,
                        const char *label, const char *formats)
        : CRMenuItem(menu, static_cast<int>(group), label, LVImageSourceRef(), LVFontRef()),
          _selection(selection), _formats(formats) {}
    lString32 getSubmenuValue() override { return _formats; }
    CheckState getCheckState() const override
    {
        const auto group = static_cast<unsigned>(_id);
        const unsigned selected = _selection & group;
        if (selected == group)
            return CheckState::Checked;
        return selected ? CheckState::Mixed : CheckState::Unchecked;
    }
};

class CRDefaultReaderMenu : public CRSettingsGroupMenu {
    unsigned _selection = 0;

    bool onItemSelect(int item, int) override
    {
        if (item < 0 || item >= getItems().length())
            return false;
        const auto group = static_cast<unsigned>(getItems()[item]->getId());
        if (group == pbassoc::Group::All)
            _selection = _selection == group ? 0u : group;
        else
            _selection ^= group;
        requestFullRedraw();
        return true;
    }

    void applySelection()
    {
        if (!_selection) {
            closeMenu(0);
            return;
        }
        const auto result = pbassoc::makeDefault(_selection,
            lString32(U"/mnt/ext1/system/config/extensions.cfg"),
            lString32(U"/ebrmain/config/extensions.cfg"));
        switch (result) {
        case pbassoc::Result::Updated:
            Message(ICON_INFORMATION, "CoolReader", _("CoolReader is now the default for the selected formats."), 2500);
            break;
        case pbassoc::Result::AlreadyDefault:
            Message(ICON_INFORMATION, "CoolReader", _("CoolReader is already the default for the selected formats."), 2500);
            break;
        case pbassoc::Result::Error:
            Message(ICON_WARNING, "CoolReader", _("Could not save file associations."), 3000);
            requestFullRedraw();
            return;
        }
        closeMenu(0);
    }
public:
    int onSelect() override
    {
        _selection = 0;
        return CRSettingsGroupMenu::onSelect();
    }
    bool onCommand(int command, int params) override
    {
        if (command == MCMD_OK ||
            ((command == DCMD_BUTTON_PRESSED || command == DCMD_BUTTON_PRESSED_LONG) &&
             params == BTN_SETTINGS_DONE)) {
            applySelection();
            return true;
        }
        return CRMenu::onCommand(command, params);
    }

    CRDefaultReaderMenu(CRMenu *parent, int id, LVFontRef valueFont)
        : CRSettingsGroupMenu(parent->getWindowManager(), parent, id,
            _("Default reader"), _("Choose which formats open in CoolReader"), valueFont)
    {
        using pbassoc::Group;
        setSkinName(lString32("#settings"));
        setAccelerators(parent->getAccelerators());
        addItem(new CRDefaultReaderItem(this, _selection, Group::All, _("All supported formats"), ""));
        addItem(new CRDefaultReaderItem(this, _selection, Group::FictionBook, _("FictionBook"), "FB2, FB3, FB2.ZIP, FBZ"));
        addItem(new CRDefaultReaderItem(this, _selection, Group::Epub, _("EPUB"), ""));
        addItem(new CRDefaultReaderItem(this, _selection, Group::Documents, _("Office documents"), "DOC, DOCX, ODT, RTF"));
        addItem(new CRDefaultReaderItem(this, _selection, Group::Web, _("Web and help"), "HTM, HTML, XHTML, CHM"));
        addItem(new CRDefaultReaderItem(this, _selection, Group::Palm, _("Mobipocket and Palm"), "MOBI, PRC, PDB"));
        addItem(new CRDefaultReaderItem(this, _selection, Group::Text, _("Plain text"), "TXT, TCR, PML"));
    }
};
#endif

class CRSettingsFontSample : public CRMenuItem {
    CRPropRef _preferences;
    bool _previewLayout;
public:
    CRSettingsFontSample(CRMenu *parent, CRPropRef preferences, bool previewLayout = false)
        : CRMenuItem(parent,0,lString32(_("Font sample")),LVImageSourceRef(),LVFontRef()),
          _preferences(preferences), _previewLayout(previewLayout) {}
    virtual bool isSettingsPreview() const { return true; }
    virtual int onSelect() { return 1; }
    virtual void Draw(LVDrawBuf &buf, lvRect &rect, CRRectSkinRef skin,
                      CRRectSkinRef, bool) {
        LVDrawStateSaver state(buf);
        lvRect clip; buf.GetClipRect(&clip);
        lvRect rc(rect); rc.intersect(clip); buf.SetClipRect(&rc);
        lUInt32 ink=skin->getTextColor(), paper=skin->getBackgroundColor();
        buf.FillRect(rect,paper); buf.SetTextColor(ink);
        rc.shrinkBy(lvRect(24,8,24,8));
        LVFontRef caption=_menu->settingsFont(true);
        int captionY=rc.top;
        rc.top += caption->getHeight()+8;
        double strength=0;
        _preferences->getStringDef(PROP_FONT_WEIGHT_EMBOLDEN,"0").atod(strength,'.');
        strength=std::max(0.0,std::min(1.75,strength));
        int requested=_preferences->getIntDef(PROP_FONT_SIZE,42);
        // Bound the sample to its row; the book keeps the requested size.
        int size=std::max(8,std::min(requested,std::max(8,rc.height()/2)));
        lString32 label(size==requested ? _("Font sample") : _("Font sample (scaled to fit)"));
        caption->DrawTextString(&buf,rc.left,captionY,label.c_str(),label.length(),U'?');
        LVFontRef font=fontMan->GetFont(size,400+(int)(strength*300+0.5),false,
            css_ff_sans_serif,UnicodeToUtf8(_preferences->getStringDef(PROP_FONT_FACE,"DejaVu Sans")));
        if (font.isNull()) return;
        int lineHeight = font->getHeight();
        if (_previewLayout) {
            auto margin = [&](const char *key, int available) {
                return std::max(0, std::min(_preferences->getIntDef(key, 0), available / 6));
            };
            const lvRect margins(margin(PROP_PAGE_MARGIN_LEFT, rc.width()), margin(PROP_PAGE_MARGIN_TOP, rc.height()),
                                 margin(PROP_PAGE_MARGIN_RIGHT, rc.width()), margin(PROP_PAGE_MARGIN_BOTTOM, rc.height()));
            rc.shrinkBy(margins);
            const int spacing = std::max(50, std::min(300, _preferences->getIntDef(PROP_INTERLINE_SPACE, 100)));
            lineHeight = std::max(1, lineHeight * spacing / 100);
        }
        lString32 text(_("The quick brown fox jumps over lazy dog"));
        while (!text.empty() && rc.top+font->getHeight()<=rc.bottom) {
            int count=0;
            while (count<text.length() && (int)font->getTextWidth(text.c_str(),count+1)<=rc.width()) ++count;
            if (!count) break;
            if (count<text.length()) {
                int space=count;
                while (space>0 && text[space]!=U' ') --space;
                if (space>0) count=space;
            }
            font->DrawTextString(&buf,rc.left,rc.top,text.c_str(),count,U'?');
            rc.top+=lineHeight; text.erase(0,count);
            while (!text.empty() && text[0]==U' ') text.erase(0,1);
        }
    }
};

#ifdef POCKETBOOK_FW6
class CRPresetAction : public CRMenuItem {
    lString32 _detail;
    std::function<void()> _action;
public:
    CRPresetAction(CRMenu *menu, const lString32 &label, const lString32 &detail, std::function<void()> action)
        : CRMenuItem(menu, 0, label, LVImageSourceRef(), LVFontRef()), _detail(detail), _action(std::move(action)) {}
    lString32 getSubmenuValue() override { return _detail; }
    int onSelect() override { _action(); return 1; }
};

class CRPresetScopeMenu : public CRMenu {
    std::shared_ptr<readingpresets::Edit> _edit;
    CRPropRef _staged, _preview;

    void addScope(const lString8 &key, const char *label, const lString32 &detail = lString32()) {
        if (key.empty()) return;
        addItem(new CRPresetAction(this, lString32(label), detail, [this, key] {
            readingpresets::replaceAppearance(_preview, _staged);
            _edit->destination = key;
            _edit->selectedName = _label;
            _menu->closeMenu(0);
        }));
    }

public:
    CRPresetScopeMenu(CRMenu *parent, const lString32 &name,
                      const std::shared_ptr<readingpresets::Edit> &edit, CRPropRef staged, CRPropRef preset)
        : CRMenu(parent->getWindowManager(), parent, 0, name, LVImageSourceRef(), LVFontRef(), parent->getValueFont()),
          _edit(edit), _staged(staged), _preview(readingpresets::appearance(preset)) {
        setSkinName(lString32("#settings"));
        setAccelerators(parent->getAccelerators());
        addScope(_edit->context.book, _("This book"));
        addScope(_edit->context.format, _("Format defaults"), _edit->context.formatName);
        addScope(lString8("defaults."), _("Reader defaults"));
        addItem(new CRSettingsFontSample(this, _preview, true));
    }
};

class CRReadingPresetsMenu : public CRSettingsGroupMenu {
    std::shared_ptr<readingpresets::Edit> _edit;
    CRPropRef _staged;

    void addPreset(const lString32 &name, CRPropRef store) {
        addItem(new CRPresetScopeMenu(this, name, _edit, _staged,
                  store->getSubProps(readingpresets::Edit::presetKey(name).c_str())));
    }

    void askForName() {
        auto *wm = _wm;
        pbOpenPresetKeyboard(wm, [this, wm](const lString32 &input) {
            if (wm->getTopVisibleWindow() != this) return;
            lString32 name = input;
            name.trim();
            auto store = _edit->presets();
            if (store->getSubProps(readingpresets::Edit::presetKey(name).c_str())->hasProperty("name")) {
                Message(ICON_WARNING, _("Reading presets"), _("A preset with this name already exists."), 3000);
            } else if (_edit->savePreset(name, _staged)) {
                addPreset(name, _edit->presets());
                reconfigure(0);
                setCurPage((_items.length() - 1) / _pageItems);
                setCurItem(_items.length() - 1);
            } else {
                Message(ICON_WARNING, _("Reading presets"), _("Use a preset name of 1 to 40 characters."), 3000);
            }
            wm->update(true);
        });
    }

public:
    CRReadingPresetsMenu(CRMenu *parent, int id, LVFontRef valueFont,
                         const std::shared_ptr<readingpresets::Edit> &edit, CRPropRef staged)
        : CRSettingsGroupMenu(parent->getWindowManager(), parent, id, _("Reading presets"), "", valueFont),
          _edit(edit), _staged(staged) {
        setSkinName(lString32("#settings"));
        setAccelerators(parent->getAccelerators());
        addItem(new CRPresetAction(this, lString32(_("Save as preset")), lString32(), [this] { askForName(); }));
        auto store = _edit->presets();
        for (const auto &name : readingpresets::Edit::names(store))
            addPreset(name, store);
    }

    lString32 getSubmenuValue() override {
        if (_edit->destination.empty()) return lString32();
        const char *scope = _edit->destination == _edit->context.book ? _("This book") :
            _edit->destination == _edit->context.format ? _("Format defaults") : _("Reader defaults");
        return _edit->selectedName + U" · " + scope;
    }
};
#endif

CRSettingsMenu::CRSettingsMenu( CRGUIWindowManager * wm, CRPropRef newProps, int id, LVFontRef font,
                               CRGUIAcceleratorTableRef menuAccelerators, lvRect &rc, lString32 scope
#ifdef POCKETBOOK_FW6
                               , std::shared_ptr<readingpresets::Edit> presets
#endif
                               )
: CRFullScreenMenu( wm, id, lString32(_("Settings")), 8, rc ),
  props( newProps ),
  _menuAccelerators( menuAccelerators ), _menuItemId(mm_Last)
{
    if( (
        pbSkinFileName == lString32("pb626fw5.cr3skin") ||
        pbSkinFileName == lString32("pb631fw5.cr3skin")
        ) &&
        props->getIntDef(PROP_FONT_ANTIALIASING, 2) == 0
        )
        forcePartialBwUpdates = true;

    setSkinName(lString32("#settings"));

    _fullscreen = true;
#ifdef POCKETBOOK_FW6
    enableSettingsEditor(props, scope.empty() ? lString32(_("Reader defaults")) : scope, readerUiDpi());
#endif

    item_def_t antialiasing_modes[] = {
        {_("On for all fonts"), "2"},
        {_("On for big fonts only"), "1"},
        {_("Off"), "0"},
        {NULL, NULL},
    };

    item_def_t on_off_option[] = {
        {_("On"), "1"},
        {_("Off"), "0"},
        {NULL, NULL},
    };

    item_def_t time_format_option[] = {
        {_("AM/PM"), "1"},
        {_("24h"), "0"},
        {NULL, NULL},
    };

    item_def_t highlight_bookmark[] = {
        {_("None"), "0"},
        {_("Solid"), "1"},
        {_("Underline"), "2"},
        {NULL, NULL},
    };

    item_def_t space_condensing_percent[] = {
        {"25%", "25"},
        {"30%", "30"},
        {"35%", "35"},
        {"40%", "40"},
        {"45%", "45"},
        {"50%", "50"},
        {"55%", "55"},
        {"60%", "60"},
        {"65%", "65"},
        {"70%", "70"},
        {"75%", "75"},
        {"80%", "80"},
        {"85%", "85"},
        {"90%", "90"},
        {"95%", "95"},
        {"100%", "100"},
        {NULL, NULL}
    };

    item_def_t space_expanding_percent[] = {
        {"100%", "100"},
        {"150%", "150"},
        {"200%", "200"},
        {"250%", "250"},
        {"300%", "300"},
        {"400%", "400"},
        {"600%", "600"},
        {"800%", "800"},
        {NULL, NULL}
    };

    item_def_t tracking[] = {
        {"-50",  "-50"},
        {"-40",  "-40"},
        {"-30",  "-30"},
        {"-25",  "-25"},
        {"-20",  "-20"},
        {"-15",  "-15"},
        {"-10",  "-10"},
        {"-5",   "-5"},
        {"0",    "0"},
        {"5",    "5"},
        {"10" ,  "10"},
        {"15" ,  "15"},
        {"20" ,  "20"},
        {"25" ,  "25"},
        {"30" ,  "30"},
        {"35" ,  "35"},
        {"40" ,  "40"},
        {"45" ,  "45"},
        {"50" ,  "50"},
        {"60" ,  "60"},
        {"70" ,  "70"},
        {"80" ,  "80"},
        {"90" ,  "90"},
        {"100",  "100"},
        {"125",  "125"},
        {"150",  "150"},
        {"175",  "175"},
        {"200",  "200"},
        {"250",  "250"},
        {NULL, NULL}
    };


    item_def_t inverse_mode[] = {
        {_("Normal"), "0"},
        {_("Inverse"), "1"},
        {NULL, NULL},
    };

    item_def_t embolden_mode[] = {
        {_("Normal"), "0"},
        {_("Bold"), "1"},
        {NULL, NULL},
    };

    item_def_t font_weight_strength[] = {
        {_("Normal"), "0"},
        {_("Slightly heavier"), "0.25"},
        {_("Medium"), "0.5"},
        {_("Semi-bold"), "0.75"},
        {_("Bold"), "1"},
        {_("Extra bold"), "1.25"},
        {_("Heavy"), "1.5"},
        {_("Extra heavy"), "1.75"},
        {NULL, NULL},
    };
    lString8 font_weight_labels[sizeof(font_weight_strength) / sizeof(item_def_t)];
    for (int i = 0; font_weight_strength[i].translate_default; ++i) {
        font_weight_labels[i] = lString8(font_weight_strength[i].value) + " ("
            + font_weight_strength[i].translate_default + ")";
        font_weight_strength[i].translate_default = font_weight_labels[i].c_str();
    }

    item_def_t landscape_pages[] = {
        {_("One"), "1"},
        {_("Two"), "2"},
        {NULL, NULL},
    };

    item_def_t status_line[] = {
        {_("Top"), "0"},
        //    {"VIEWER_DLG_STATUS_LINE_BOTTOM", "Bottom", "1"},
        {_("Off"), "2"},
        {NULL, NULL},
    };

    item_def_t interline_spaces[] = {
        {_("70%"), "70"},
        {_("75%"), "75"},
        {_("80%"), "80"},
        {_("85%"), "85"},
        {_("90%"), "90"},
        {_("95%"), "95"},
        {_("100%"), "100"},
        {_("105%"), "105"},
        {_("110%"), "110"},
        {_("115%"), "115"},
        {_("120%"), "120"},
        {_("125%"), "125"},
        {_("130%"), "130"},
        {_("135%"), "135"},
        {_("140%"), "140"},
        {_("145%"), "145"},
        {_("150%"), "150"},
        {_("160%"), "160"},
        {_("180%"), "180"},
        {_("200%"), "200"},
        {NULL, NULL},
    };

    item_def_t page_margins[] = {
    /*#if BIG_PAGE_MARGINS==1
        //static int def_margin[] = { 8, 0, 5, 10, 20, 30, 50, 60 };
        {"0", "0"},
        {"1", "1"},
        {"2", "2"},
        {"3", "3"},
        {"4", "4"},
        {"5", "5"},
        {"8", "8"},
        {"10", "10"},
        {"12", "12"},
        {"14", "14"},
        {"16", "16"},
        {"20", "20"},
        {"22", "22"},
        {"24", "24"},
        {"26", "26"},
        {"30", "30"},
        {"40", "40"},
        {"50", "50"},
        {"60", "60"},
        {"80", "80"},
        {"100", "100"},
        {"130", "130"},
        {"200", "200"},
        {"300", "300"},
    #else*/
        {"0", "0"},
        {"1", "1"},
        {"2", "2"},
        {"3", "3"},
        {"4", "4"},
        {"5", "5"},
        {"6", "6"},
        {"7", "7"},
        {"8", "8"},
        {"9", "9"},
        {"10", "10"},
        {"11", "11"},
        {"12", "12"},
        {"13", "13"},
        {"14", "14"},
        {"15", "15"},
        {"16", "16"},
        {"17", "17"},
        {"18", "18"},
        {"19", "19"},
        {"20", "20"},
        {"25", "25"},
        {"30", "30"},
        {"35", "35"},
        {"40", "40"},
        {"45", "45"},
        {"50", "50"},
        {"60", "60"},
        {"70", "70"},
        {"80", "80"},
        {"90", "90"},
        {"100", "100"},
        {"110", "110"},
        {"120", "120"},
        {"130", "130"},
        {"140", "140"},
        {"150", "150"},
        {"160", "160"},
        {"170", "170"},
        {"180", "180"},
        {"190", "190"},
        {"200", "200"},
        {"250", "250"},
        {"300", "300"},
    // #endif
        {NULL, NULL},
    };
#if ENABLE_UPDATE_MODE_SETTING==1
    item_def_t screen_update_options[] = {
        {_("Always use fast updates"), "0"},
        {_("Don't use fast updates"), "1"},
        {_("Full updates every 2 pages"), "2"},
        {_("Full updates every 3 pages"), "3"},
        {_("Full updates every 4 pages"), "4"},
        {_("Full updates every 5 pages"), "5"},
        {_("Full updates every 6 pages"), "6"},
        {_("Full updates every 7 pages"), "7"},
        {_("Full updates every 8 pages"), "8"},
        {_("Full updates every 9 pages"), "9"},
        {_("Full updates every 10 pages"), "10"},
        {_("Full updates every 14 pages"), "14"},
        {_("Full updates every 20 pages"), "20"},
        {_("Full updates every 25 pages"), "25"},
        {_("Full updates every 30 pages"), "30"},
        {_("Full updates every 35 pages"), "35"},
        {_("Full updates every 40 pages"), "40"},
        {_("Full updates every 45 pages"), "45"},
        {_("Full updates every 50 pages"), "50"},
        {NULL, NULL},
    };
#endif
    item_def_t turbo_update_options[] = {
        {_("Turbo mode disabled"), "0"},
        {_("Turbo mode enabled"), "1"},
        {NULL, NULL},
    };
    item_def_t standby[] = {
        {_("Off"), "0"},
        {_("1 minute"), "1"},
        {_("2 minutes"), "2"},
        {_("3 minutes"), "3"},
        {_("4 minutes"), "4"},
        {_("5 minutes"), "5"},
        {_("6 minutes"), "6"},
        {_("7 minutes"), "7"},
        {_("8 minutes"), "8"},
        {_("9 minutes"), "9"},
        {_("10 minutes"), "10"},
        {_("15 minutes"), "15"},
        {_("20 minutes"), "20"},
        {_("25 minutes"), "25"},
        {_("30 minutes"), "30"},
        {_("35 minutes"), "35"},
        {_("40 minutes"), "40"},
        {_("45 minutes"), "45"},
        {_("50 minutes"), "50"},
        {_("55 minutes"), "55"},
        {_("1 hour"), "60"},
        {_("2 hours"), "120"},
        {NULL, NULL},
    };
    #ifdef POCKETBOOK_PRO_FW5
    item_def_t front_light_swipes[] = {
        {_("Off"), "0"},
        {_("Fixed"), "1"},
        {_("Dynamic"), "2"},
        {NULL, NULL},
    };
    #endif
#ifdef CR_POCKETBOOK
    item_def_t rotate_mode_options[] = {
        {"360°", "0"},
        {"180°", "1"},
        {_("180+slow next page"), "2"},
        {_("180+slow prev/next page"), "3"},
        {_("180+FAST next page"), "4"},
        {_("180+FAST prev/next page"), "5"},
        {_("180+FAST next/prev page"), "6"},
        {NULL, NULL}
    };
    item_def_t rotate_angle_options[] = {
        {"20°", "0"},
        {"25°", "1"},
        {"30°", "2"},
        {"35°", "3"},
        {"40°", "4"},
        {"45°", "5"},
        {"50°", "6"},
        {"55°", "7"},
        {"60°", "8"},
        {"65°", "9"},
        {"70°", "10"},
        {NULL, NULL}
    };
    item_def_t gray_buffer_bpp[] = {
        {_("Auto"), "0"},
        {_("2 BPP"), "2"},
        {_("3 BPP"), "3"},
        {_("4 BPP"), "4"},
        {_("8 BPP"), "8"},
        {NULL, NULL}
    };
#endif

    item_def_t image_scaling_modes[] = {
        {_("Disabled (1:1)"), "0"},
        {_("Integer scale"), "1"},
        {_("Arbitrary scale"), "2"},
        {NULL, NULL}
    };

    item_def_t image_scaling_factors[] = {
        {_("Auto"), "0"},
        {_("*1"), "1"},
        {_("*2"), "2"},
        {_("*3"), "3"},
        {NULL, NULL}
    };



    item_def_t font_gammas[] = {
        {"0.3",  "0.3"},
        {"0.35", "0.35"},
        {"0.4",  "0.4"},
        {"0.45", "0.45"},
        {"0.5",  "0.5"},
        {"0.55", "0.55"},
        {"0.6",  "0.6"},
        {"0.65", "0.65"},
        {"0.7",  "0.7"},
        {"0.75", "0.75"},
        {"0.8",  "0.8"},
        {"0.85", "0.85"},
        {"0.9",  "0.9"},
        {"0.95", "0.95"},
        {"1.0",  "1.0"},
        {"1.05", "1.05"},
        {"1.1",  "1.1"},
        {"1.15", "1.15"},
        {"1.2",  "1.2"},
        {"1.25", "1.25"},
        {"1.3",  "1.3"},
        {"1.35", "1.35"},
        {"1.4",  "1.4"},
        {"1.45", "1.45"},
        {"1.5",  "1.5"},
        {"1.55", "1.55"},
        {"1.6",  "1.6"},
        {"1.65", "1.65"},
        {"1.7",  "1.7"},
        {"1.75", "1.75"},
        {"1.8",  "1.8"},
        {"1.85", "1.85"},
        {"1.9",  "1.9"},
        {"1.95", "1.95"},
        {"2.0",  "2.0"},
        {"2.5",  "2.5"},
        {"3.0",  "3.0"},
        {"4.0",  "4.0"},
        {"5.0",  "5.0"},
        {"7.0",  "7.0"},
        {"11.0", "11.0"},
        {NULL, NULL}
    };

    item_def_t font_hinting[] = {
        {_("No hinting"), "0"},
        {_("Use bytecode"), "1"},
        {_("Autohinting"), "2"},
        {_("Light"), "3"},
        {NULL, NULL}
    };

    item_def_t css_styles[] = {
        {_("Default paragraph formatting"), "styles.def"},
        {C_("CSS", "Title"), "styles.title"},
        {_("Subtitle"), "styles.subtitle"},
        {_("Preformatted text / code"), "styles.pre"},
        {_("Link"), "styles.link"},
        {_("Cite"), "styles.cite"},
        {_("Epigraph"), "styles.epigraph"},
        {_("Poem"), "styles.poem"},
        {_("Text / Cite / Epigraph author"), "styles.text-author"},
        {_("Footnote"), "styles.footnote"},
        {_("Footnote link"), "styles.footnote-link"},
        {_("Footnote title"), "styles.footnote-title"},
        {_("Annotation"), "styles.annotation"},
        {NULL, NULL}
    };

    const char * css_style_icons[] = {
        "cr3_option_styles_default",
        "cr3_option_styles_title",
        "cr3_option_styles_subtitile",
        "cr3_option_styles_pre",
        "cr3_option_styles_link",
        "cr3_option_styles_cite",
        "cr3_option_styles_epigraph",
        "cr3_option_styles_poem",
        "cr3_option_styles_author",
        "cr3_option_styles_footnote",
        "cr3_option_styles_footnote_link",
        "cr3_option_styles_footnote_title",
        "cr3_option_styles_annotation",
    };

    item_def_t tap_zone_sizes[] = {
        {"20%",  "20"},
        {"25%",  "25"},
        {"30%",  "30"},
        {"33%",  "33"},
        {"40%",  "40"},
        {"50%",  "50"},
        {"60%",  "60"},
        {NULL, NULL}
    };

    CRLog::trace("showSettingsMenu() - %d property values found", props->getCount() );

    setSkinName(lString32("#settings"));
    //setSkinName(lString32(U"#main"));

    LVFontRef valueFont( fontMan->GetFont( VALUE_FONT_SIZE, 400, true, css_ff_sans_serif, lString8("Arial")) );
    CRMenu * mainMenu = this;
    mainMenu->setAccelerators( _menuAccelerators );

    CRMenu *fontMenu = new CRSettingsGroupMenu(_wm, mainMenu, _menuItemId++,
        _("Font & text"), _("Font face, size, weight and spacing"), valueFont);
    CRMenu *pageMenu = new CRSettingsGroupMenu(_wm, mainMenu, _menuItemId++,
        _("Page layout"), _("Margins, hyphenation and footnotes"), valueFont);
    CRMenu *screenMenu = new CRSettingsGroupMenu(_wm, mainMenu, _menuItemId++,
        _("Screen & sleep"), _("Refresh, orientation and status line"), valueFont);
    CRMenu *advancedMenu = new CRSettingsGroupMenu(_wm, mainMenu, _menuItemId++,
        _("Advanced"), _("Rendering, document styles and cache"), valueFont);
    CRMenu *aboutMenu = new CRSettingsGroupMenu(_wm, mainMenu, _menuItemId++,
        _("About & updates"), _("Version and software updates"), valueFont);
    CRMenu *groups[] = {fontMenu, pageMenu, screenMenu, advancedMenu, aboutMenu};
    for (unsigned i=0; i<sizeof(groups)/sizeof(groups[0]); ++i) {
        groups[i]->setSkinName(lString32("#settings"));
        groups[i]->setAccelerators(_menuAccelerators);
    }
    createFontFaceMenuItem(fontMenu, valueFont, mm_FontFace, _("Font face"),
                           "cr3_option_font_face", PROP_FONT_FACE);
    createFontSizeMenu(_wm, fontMenu, cr_font_sizes, sizeof(cr_font_sizes)/sizeof(int),
                       "cr3_option_font_size", props, PROP_FONT_SIZE);

    CRMenu * fontSettingsMenu = new CRMenu( _wm, advancedMenu, _menuItemId++, _("Font settings"),
                                           "cr3_option_font_settings", LVFontRef(), valueFont, CRPropRef());
    fontSettingsMenu->setSkinName(lString32("#settings"));
    fontSettingsMenu->setAccelerators( _menuAccelerators );

    createSettingsMenuItem(fontMenu, mm_Embolden, _("Font weight"), "cr3_option_font_weight",
                           valueFont, PROP_FONT_WEIGHT_EMBOLDEN, font_weight_strength);
    createSettingsMenuItem(fontSettingsMenu, mm_FontAntiAliasing, _("Font antialiasing"),
                           "cr3_option_font_antialiasing", valueFont,
                           PROP_FONT_ANTIALIASING, antialiasing_modes);
    createSettingsMenuItem(fontSettingsMenu, mm_FontHinting, _("Font hinting"), "cr3_option_font_hinting",
                           valueFont, PROP_FONT_HINTING, font_hinting);
    createSettingsMenuItem(fontSettingsMenu, mm_Kerning, _("Font kerning"), "cr3_option_font_kerning",
                           valueFont, PROP_FONT_KERNING_ENABLED, on_off_option);
    // Legacy font.embolding has no adjustable rasterizer backend in CREngine
    // 3.2. Keep the saved key for rollback; Normal/Bold remains available.

    createSettingsMenuItem(fontSettingsMenu, mm_Tracking, _("Tracking"), "cr3_option_font_tracking",
                           valueFont, PROP_FONT_TRACKING, tracking);
    createSettingsMenuItem(fontSettingsMenu, mm_fontGamma, _("Font Gamma"), "cr3_option_font_gamma",
                           valueFont, PROP_FONT_GAMMA, font_gammas);
    createSettingsMenuItem(fontMenu, mm_EmbeddedFonts, _("Document embedded fonts"),
                           "cr3_option_embedded_fonts", valueFont, PROP_EMBEDDED_FONTS, on_off_option);

    createFontFaceMenuItem(fontSettingsMenu, valueFont, mm_FontFallbackFace, _("Fallback font face"),
                           "cr3_option_font_fallback_face", PROP_FALLBACK_FONT_FACE);

    fontSettingsMenu->reconfigure( 0 );
    advancedMenu->addItem( fontSettingsMenu );

    CRMenu * formatSettingsMenu = new CRMenu( _wm, advancedMenu, _menuItemId++, _("Formatting settings"),
                                             "cr3_option_format", LVFontRef(), valueFont, CRPropRef());
    formatSettingsMenu->setSkinName(lString32("#settings"));
    formatSettingsMenu->setAccelerators( _menuAccelerators );

    createSettingsMenuItem(fontMenu, mm_InterlineSpace, _("Line spacing"),
                           "cr3_option_format_interline_space", valueFont,
                           PROP_INTERLINE_SPACE, interline_spaces);
    if (isSettingsEditor()) fontMenu->addItem(new CRSettingsFontSample(fontMenu, props));

    //====== Hyphenation ==========
    if ( HyphMan::getDictList() ) {
        // strings from CREngine - just to catch by gettext tools
        _("[No Hyphenation]");
        _("[Algorythmic Hyphenation]");
        CRMenu * hyphMenu = new CRMenu(_wm, pageMenu, mm_Hyphenation,
                                       _("Hyphenation"), "cr3_option_hyph",
                                       LVFontRef(), valueFont, props, PROP_HYPHENATION_DICT );
        for ( int i=0; i<HyphMan::getDictList()->length(); i++ ) {
            HyphDictionary * item = HyphMan::getDictList()->get( i );
            hyphMenu->addItem( new CRMenuItem( hyphMenu, i,
                                              item->getTitle(),
                                              LVImageSourceRef(),
                                              LVFontRef(), item->getId().c_str() ) );
        }
        hyphMenu->setAccelerators( _menuAccelerators );
        hyphMenu->setSkinName(lString32("#settings"));
        hyphMenu->reconfigure( 0 );
        pageMenu->addItem( hyphMenu );
    }
    createSettingsMenuItem(formatSettingsMenu, mm_PreformattedText, _("Preformatted text"),
                           "cr3_option_format_pre", valueFont, PROP_TXT_OPTION_PREFORMATTED,
                           on_off_option);
    createSettingsMenuItem(formatSettingsMenu, mm_SpaceCondensing, _("Space condensing percent"),
                           "cr3_option_format_space_condens", valueFont,
                           PROP_FORMAT_MIN_SPACE_CONDENSING_PERCENT, space_condensing_percent);
    createSettingsMenuItem(formatSettingsMenu, mm_SpaceExpanding, _("Space expanding percent"),
                           "cr3_option_format_space_expand", valueFont,
                           PROP_FORMAT_MAX_SPACE_EXPANDING_PERCENT, space_expanding_percent);
    createSettingsMenuItem(formatSettingsMenu, mm_FloatingPunctuation, _("Floating punctuation"),
                           "cr3_option_format_floating_punct",
                           valueFont, PROP_FLOATING_PUNCTUATION, on_off_option);

    //====== Image scaling ==============
    CRMenu * scalingMenu = new CRMenu(_wm, formatSettingsMenu, mm_ImageScaling,
                                      _("Image scaling"), "cr3_option_scaling", LVFontRef(),
                                      valueFont, CRPropRef() );
    scalingMenu->setAccelerators( _menuAccelerators );
    scalingMenu->setSkinName(lString32("#settings"));

    createSettingsMenuItem(scalingMenu, mm_blockImagesZoominMode, _("Block image scaling mode"),
                           "cr3_option_scaling_block_mode", valueFont,
                           PROP_IMG_SCALING_ZOOMIN_BLOCK_MODE, image_scaling_modes);
    createSettingsMenuItem(scalingMenu, mm_blockImagesZoominScale, _("Block image max zoom"),
                           "cr3_option_scaling_block_max_zoom", valueFont,
                           PROP_IMG_SCALING_ZOOMIN_BLOCK_SCALE, image_scaling_factors);
    createSettingsMenuItem(scalingMenu, mm_inlineImagesZoominMode, _("Inline image scaling mode"),
                           "cr3_option_scaling_inline_mode", valueFont,
                           PROP_IMG_SCALING_ZOOMIN_INLINE_MODE, image_scaling_modes);
    createSettingsMenuItem(scalingMenu, mm_inlineImagesZoominScale, _("Inline image max zoom"),
                           "cr3_option_scaling_inline_max_zoom", valueFont,
                           PROP_IMG_SCALING_ZOOMIN_INLINE_SCALE, image_scaling_factors);

    scalingMenu->reconfigure( 0 );
    formatSettingsMenu->addItem( scalingMenu );
    formatSettingsMenu->reconfigure( 0 );
    advancedMenu->addItem( formatSettingsMenu );

    CRMenu *pageSettingsMenu = screenMenu;

    createSettingsMenuItem(pageSettingsMenu, mm_StatusLine, _("Status line"),
                           "cr3_option_page_status", valueFont, PROP_STATUS_LINE, status_line);

    //====== Status line settings ========
    CRMenu * statusMenu = new CRMenu(_wm, pageSettingsMenu, mm_StatusMenu,
                                     _("Status line settings"), "cr3_option_status",
                                     LVFontRef(), valueFont, CRPropRef() );
    statusMenu->setAccelerators( _menuAccelerators );
    statusMenu->setSkinName(lString32(U"#settings"));

    createFontFaceMenuItem(statusMenu, valueFont, _menuItemId++, _("Font face"),
                           "cr3_option_status_font_face", PROP_STATUS_FONT_FACE);

    unsigned sizesCount = sizeof(cr_status_font_sizes)/sizeof(cr_status_font_sizes[0]);
    for(unsigned i = 0; i < sizesCount; i++) {
        cr_status_font_sizes[i] = MIN_STATUS_FONT_SIZE + i;
    }
    createFontSizeMenu( _wm, statusMenu, cr_status_font_sizes, sizesCount, "cr3_option_status_font_size",
                       props, PROP_STATUS_FONT_SIZE);
    createSettingsMenuItem(statusMenu, mm_StatusFontEmbolden, _("Font weight"),
                           "cr3_option_status_font_weight", valueFont, PROP_STATUS_FONT_EMBOLDEN,
                           embolden_mode);
    createSettingsMenuItem(statusMenu, mm_TimeFormat, _("Time format"),
                           "cr3_option_status_time_format", valueFont, PROP_TIME_FORMAT, time_format_option);
    createSettingsMenuItem(statusMenu, mm_ShowTime, _("Show time"),
                           "cr3_option_status_show_time", valueFont, PROP_SHOW_TIME, on_off_option);
    createSettingsMenuItem(statusMenu, mm_ShowTitle, _("Show title"),
                           "cr3_option_status_show_title", valueFont, PROP_SHOW_TITLE, on_off_option);
    createSettingsMenuItem(statusMenu, mm_ShowBattery, _("Show battery"),
                           "cr3_option_status_show_battery", valueFont, PROP_SHOW_BATTERY, on_off_option);
    createSettingsMenuItem(statusMenu, mm_ShowBatteryPercent, _("Show battery percent"),
                           "cr3_option_status_battery_percent", valueFont, PROP_SHOW_BATTERY_PERCENT,
                           on_off_option);
#ifdef POCKETBOOK_FW6
    createSettingsMenuItem(statusMenu, mm_ShowFrontlight, _("Show frontlight icon"),
                           "", valueFont, PROP_SHOW_FRONTLIGHT, on_off_option);
    createSettingsMenuItem(statusMenu, mm_ShowFrontlightBrightness, _("Show frontlight brightness"),
                           "", valueFont, PROP_SHOW_FRONTLIGHT_BRIGHTNESS, on_off_option);
    createSettingsMenuItem(statusMenu, mm_ShowFrontlightTemperature, _("Show frontlight temperature (%)"),
                           "", valueFont, PROP_SHOW_FRONTLIGHT_TEMPERATURE, on_off_option);
#endif
    createSettingsMenuItem(statusMenu, mm_ShowPosPercent, _("Show position percent"),
                           "cr3_option_status_pos_percent", valueFont, PROP_SHOW_POS_PERCENT, on_off_option);
    createSettingsMenuItem(statusMenu, mm_ShowPageCount, _("Show page count"),
                           "cr3_option_status_page_count", valueFont, PROP_SHOW_PAGE_COUNT, on_off_option);
    createSettingsMenuItem(statusMenu, mm_ShowPagesTillChapterEnd, _("Show page count till chapter end"),
                           "cr3_option_status_chapter_end", valueFont, PROP_SHOW_CHAPTER_PAGES_REMAIN,
                           on_off_option);
    createSettingsMenuItem(statusMenu, mm_ShowPageNumber, _("Show page number"),
                           "cr3_option_status_page_number", valueFont, PROP_SHOW_PAGE_NUMBER, on_off_option);
    createSettingsMenuItem(statusMenu, mm_showChapterMarks, _("Show chapter marks"),
                           "cr3_option_status_chapter_marks", valueFont, PROP_STATUS_CHAPTER_MARKS,
                           on_off_option);
    statusMenu->reconfigure( 0 );
    pageSettingsMenu->addItem( statusMenu );
    //====== End of Status line  ========

    //====== Margins ==============
    CRMenu * marginsMenu = new CRMenu(_wm, pageMenu, mm_PageMargins,
                                      _("Page margins"), "cr3_option_margins",
                                      LVFontRef(), valueFont, CRPropRef() );
    marginsMenu->setAccelerators( _menuAccelerators );
    marginsMenu->setSkinName(lString32("#settings"));

    createSettingsMenuItem(marginsMenu, mm_PageMarginTop, _("Top margin"),
                           "cr3_option_margins_top", valueFont, PROP_PAGE_MARGIN_TOP, page_margins);
    createSettingsMenuItem(marginsMenu, mm_PageMarginBottom, _("Bottom margin"),
                           "cr3_option_margins_bottom", valueFont, PROP_PAGE_MARGIN_BOTTOM, page_margins);
    createSettingsMenuItem(marginsMenu, mm_PageMarginLeft, _("Left margin"),
                           "cr3_option_margins_left", valueFont, PROP_PAGE_MARGIN_LEFT, page_margins);
    createSettingsMenuItem(marginsMenu, mm_PageMarginRight, _("Right margin"),
                           "cr3_option_margins_right", valueFont, PROP_PAGE_MARGIN_RIGHT, page_margins);
    marginsMenu->reconfigure( 0 );
    pageMenu->addItem( marginsMenu );
    //====== End of Margins ==============
    createSettingsMenuItem(pageMenu, mm_Footnotes, _("Footnotes at page bottom"),
                           "cr3_option_page_footnotes", valueFont, PROP_FOOTNOTES, on_off_option);

    pageSettingsMenu->reconfigure( 0 );


    CRMenu *displaySettingsMenu = screenMenu;

#if CR_INTERNAL_PAGE_ORIENTATION==1 || defined(CR_POCKETBOOK)
    CRMenu * orientationMenu = createOrientationMenu(_wm, displaySettingsMenu, props);
    displaySettingsMenu->addItem( orientationMenu );
#endif
    createSettingsMenuItem(displaySettingsMenu, mm_LandscapePages, _("Landscape pages"),
                           "cr3_option_display_landscape", valueFont, PROP_LANDSCAPE_PAGES, landscape_pages);
    createSettingsMenuItem(displaySettingsMenu, mm_Inverse, _("Inverse display"),
                           "cr3_option_display_inverse", valueFont, PROP_DISPLAY_INVERSE, inverse_mode);
#if 0
    createSettingsMenuItem(displaySettingsMenu, mm_BookmarkIcons, _("Show bookmark icons"),
                           "cr3_option_display_bm_icons", valueFont, PROP_BOOKMARK_ICONS, bookmark_icons);
#endif
    createSettingsMenuItem(displaySettingsMenu, mm_HighlightBookmarks, _("Highlight bookmarks"),
                           "cr3_option_display_bm_highlight", valueFont, PROP_HIGHLIGHT_COMMENT_BOOKMARKS,
                           highlight_bookmark);
#if ENABLE_UPDATE_MODE_SETTING==1
    createSettingsMenuItem(displaySettingsMenu, mm_FastUpdates, _("Display update mode"),
                           "cr3_option_display_update_mode", valueFont, PROP_DISPLAY_FULL_UPDATE_INTERVAL,
                           screen_update_options);
#endif


    //====== Display Settings > Standby Settings ========
    if( (_wm->getScreen()->isTouchSupported()) ) {
        createSettingsMenuItem(displaySettingsMenu, mm_Standby, _("Standby"),
                               "cr3_option_display_standby", valueFont, PROP_DISPLAY_STANDBY, standby);
    }
    //====== Display Settings > Standby Settings ========


    if ( _wm->getScreen()->getTurboUpdateSupported() ) {
        createSettingsMenuItem(displaySettingsMenu, mm_TurboUpdateMode, _("Turbo update mode"),
                               "cr3_option_display_turbo", valueFont, PROP_DISPLAY_TURBO_UPDATE_MODE,
                               turbo_update_options);
    }
#ifdef CR_POCKETBOOK
    createSettingsMenuItem(advancedMenu, mm_grayBufferMode, _("Gray buffer depth (needs restart)"),
                           "cr3_option_display_buffer_depth", valueFont, PROP_POCKETBOOK_GRAYBUFFER_BPP,
                           gray_buffer_bpp);
#endif
#ifdef POCKETBOOK_PRO_FW5
    createSettingsMenuItem(advancedMenu, mm_customSystemTheme, _("Custom system theme (needs restart)"),
                           "cr3_option_custom_system_theme", valueFont, PROP_CUSTOM_SYSTEM_THEME,
                           on_off_option);
#endif
#ifdef POCKETBOOK_PRO
    if( canUseNewTouchToc() ) {
        createSettingsMenuItem(advancedMenu, mm_useNewTouchTOC, _("Use new TOC menu"),
                               "cr3_option_use_new_touch_toc", valueFont, PROP_USE_NEW_TOUCH_TOC,
                               on_off_option);
    }
#endif
    CRSkinList &skins = wm->getSkinList();
    if (skins.length() > 1) {
        CRSkinSelectMenu * skinsMenu = new CRSkinSelectMenu(_wm, displaySettingsMenu, mm_Skin,
                                       _("Skin"), valueFont, props);
        for ( int i=0; i<skins.length(); i++ ) {
            CRSkinListItem * item = skins.get( i );
            skinsMenu->addItem( new CRMenuItem( skinsMenu, i,
                                              item->getTitle(),
                                              LVImageSourceRef(),
                                              LVFontRef(), item->getId().c_str() ) );
        }
        skinsMenu->setAccelerators( _menuAccelerators );
        skinsMenu->setSkinName(lString32("#settings"));
        skinsMenu->reconfigure( 0 );
        displaySettingsMenu->addItem( skinsMenu );
    }
    displaySettingsMenu->reconfigure( 0 );


    CRMenu * controlSettingsMenu = new CRSettingsGroupMenu(_wm, mainMenu, _menuItemId++,
        _("Controls"), _("Buttons, taps and gestures"), valueFont);
    controlSettingsMenu->setSkinName(lString32("#settings"));
    controlSettingsMenu->setAccelerators( _menuAccelerators );
#ifdef CR_POCKETBOOK
    if (isGSensorSupported()) {
        createSettingsMenuItem(controlSettingsMenu, mm_rotateMode, _("Rotate"),
                               "cr3_option_control_rotate", valueFont, PROP_POCKETBOOK_ROTATE_MODE,
                               rotate_mode_options);
        createSettingsMenuItem(controlSettingsMenu, mm_rotateAngle, _("Page turn angle"),
                               "cr3_option_control_turn", valueFont, PROP_POCKETBOOK_ROTATE_ANGLE,
                               rotate_angle_options);
    }
#endif
#ifndef CR_POCKETBOOK
    CRControlsMenu * controlsMenu =
            new CRControlsMenu(controlSettingsMenu, mm_Controls, props, lString32("main"), 8, _rect);
    controlsMenu->setAccelerators( _menuAccelerators );
    controlsMenu->setSkinName(lString32("#settings"));
    controlsMenu->setValueFont(valueFont);
    controlsMenu->reconfigure( 0 );
    controlSettingsMenu->addItem( controlsMenu );
#endif
#ifdef POCKETBOOK_FW6
    if (pbQuickMenuUsesIconStrip(_wm->getSkinFilePath(), _wm->getScreen())) {
        auto *quickMenu = new CRSettingsGroupMenu(_wm, controlSettingsMenu, _menuItemId++,
            _("Quick Menu shortcuts"), "", valueFont);
        quickMenu->setAccelerators(_menuAccelerators);
        quickMenu->setSkinName(U"#settings");
        for (const auto &slot : pbQuickMenuSlots())
            quickMenu->addItem(new CRQuickMenuSlot(quickMenu, _menuItemId++, slot, valueFont, props));
        quickMenu->addItem(new CRQuickMenuDefaults(quickMenu, props));
        quickMenu->reconfigure(0);
        controlSettingsMenu->addItem(quickMenu);
    }
#endif
    if (getWindowManager()->getScreen()->isTouchSupported()) {
        CRTapZoneSettingsMenuItem * touchMenu = new CRTapZoneSettingsMenuItem(controlSettingsMenu, props,
                                                                              _("Tap action"), PROP_TAP_ZONE_ACTION);
        controlSettingsMenu->addItem(touchMenu);
        touchMenu = new CRTapZoneSettingsMenuItem(controlSettingsMenu, props, _("Long tap action"),
                                                  PROP_TAP_ZONE_ACTION_LONG);
        controlSettingsMenu->addItem(touchMenu);

        createSettingsMenuItem(controlSettingsMenu, mm_TapZoneSize, _("Height of the upper tap zone"),
                               "cr3_option_tap_zone_upper_height", valueFont, PROP_TAP_ZONE_HEIGHT_1,
                               tap_zone_sizes);
        createSettingsMenuItem(controlSettingsMenu, mm_TapZoneSize, _("Height of the middle tap zone"),
                               "cr3_option_tap_zone_mid_height", valueFont, PROP_TAP_ZONE_HEIGHT_2,
                               tap_zone_sizes);
        createSettingsMenuItem(controlSettingsMenu, mm_TapZoneSize, _("Width of the left tap zone"),
                               "cr3_option_tap_zone_left_width", valueFont, PROP_TAP_ZONE_WIDTH_1,
                               tap_zone_sizes);
        createSettingsMenuItem(controlSettingsMenu, mm_TapZoneSize, _("Width of the middle tap zone"),
                               "cr3_option_tap_zone_mid_width", valueFont, PROP_TAP_ZONE_WIDTH_2,
                               tap_zone_sizes);

        createSettingsMenuItem(controlSettingsMenu, mm_CtrlPageTurnSwipes, _("Page Turn Swipes"),
                               "cr3_option_ctrl_page_turn_swipes", valueFont, PROP_CTRL_PAGE_TURN_SWIPES, on_off_option);
        #ifdef POCKETBOOK_PRO_FW5
        createSettingsMenuItem(controlSettingsMenu, mm_CtrlFrontLightSwipes, _("Front Light Swipes"),
                               "cr3_option_ctrl_front_light_swipes", valueFont, PROP_CTRL_FRONT_LIGHT_SWIPES, front_light_swipes);
        #endif
        #if defined(POCKETBOOK_PRO) && !defined(POCKETBOOK_PRO_PRO2)
        createSettingsMenuItem(controlSettingsMenu, mm_CtrlPinchZoom, _("Pinch zoom"),
                               "cr3_option_ctrl_pinch_zoom", valueFont, PROP_CTRL_PINCH_ZOOM, on_off_option);
        #endif
    }
#ifdef CR_POCKETBOOK
    props->setStringDef(PROP_POCKETBOOK_DICT_TOOLBAR, "0");
    createSettingsMenuItem(controlSettingsMenu, mm_DictionaryToolbar, _("Dictionary toolbar"),
                           "", valueFont, PROP_POCKETBOOK_DICT_TOOLBAR, on_off_option);
#endif
    if ( !controlSettingsMenu->getItems().empty()) {
        controlSettingsMenu->reconfigure( 0 );

    } else {
        delete controlSettingsMenu;
        controlSettingsMenu = NULL;
    }
    /*
        SetTimeMenuItem * setTime = new SetTimeMenuItem( mainMenu, mm_SetTime, _wm->translateString("VIEWER_MENU_SET_TIME", "Set time"),
                LVImageSourceRef(), menuFont, U"bla" );
        mainMenu->addItem( setTime );
*/

    CRMenu * stylesMenu = new CRMenu(_wm, advancedMenu, _menuItemId++,
                                     _("Style settings"),
                                     "cr3_option_styles", LVFontRef(), valueFont, CRPropRef() );
    stylesMenu->setAccelerators( _menuAccelerators );
    stylesMenu->setSkinName(lString32("#settings"));

    createSettingsMenuItem(stylesMenu, mm_EmbeddedStyles, _("Document embedded styles"),
                           "cr3_option_styles_embedded",
                           valueFont, PROP_EMBEDDED_STYLES, on_off_option);
    for ( int i=0; css_styles[i].translate_default; i++) {
        CRMenu * styleMenu = new CRMenu(_wm, stylesMenu, _menuItemId++,
                                        lString32(css_styles[i].translate_default),
                                        css_style_icons[i], LVFontRef(), valueFont, CRPropRef() );
        styleMenu->setAccelerators( _menuAccelerators );
        styleMenu->setSkinName(lString32("#settings"));
        createStyleMenuItems(styleMenu, valueFont, css_styles[i].value );
        styleMenu->reconfigure( 0 );
        stylesMenu->addItem( styleMenu );
    }
    stylesMenu->reconfigure( 0 );
    advancedMenu->addItem( stylesMenu );

    // CLEAR CACHE
    if( ldomDocCache::enabled() ) {
        advancedMenu->addItem( new CRMenuItem( advancedMenu, PB_CMD_CLEAR_CACHE,
                _("Clear cache"),
                LVImageSourceRef(),
                LVFontRef() ) );
    }

    // OTA UPDATE
    #ifdef POCKETBOOK_PRO
    #ifdef POCKETBOOK_FW6
    props->setStringDef(PROP_OTA_AUTO_CHECK, "1");
    createSettingsMenuItem(aboutMenu, mm_AutoUpdateCheck, _("Check for updates automatically"),
                           "", valueFont, PROP_OTA_AUTO_CHECK, on_off_option);
    aboutMenu->addItem(new CROTAUpdateMenuItem(aboutMenu, PB_CMD_OTA_UPDATE, _("Check for updates")));
    aboutMenu->addItem(new CRVersionMenuItem(aboutMenu, mm_Version, _("Version")));
    #else
    aboutMenu->addItem( new CRMenuItem( aboutMenu, PB_CMD_OTA_UPDATE,
                _("OTA Update"),
                LVImageSourceRef(),
                LVFontRef() ) );

    // OTA UPDATE DEV
    if( useDeveloperFeatures ) {
        aboutMenu->addItem( new CRMenuItem( aboutMenu, PB_CMD_OTA_UPDATE_DEV,
                _("OTA Update Dev"),
                LVImageSourceRef(),
                LVFontRef() ) );
    }
    #endif // legacy OTA channels
    #endif

#ifdef POCKETBOOK_FW6
    if (isSettingsEditor())
        _searchMenu = new CRSettingsSearchMenu(mainMenu, _menuItemId++, valueFont);
#endif
    mainMenu->addItem(fontMenu);
#ifdef POCKETBOOK_FW6
    if (presets)
        mainMenu->addItem(new CRReadingPresetsMenu(mainMenu, _menuItemId++, valueFont, presets, props));
#endif
    mainMenu->addItem(pageMenu);
    mainMenu->addItem(screenMenu);
    if (controlSettingsMenu) mainMenu->addItem(controlSettingsMenu);
#ifdef POCKETBOOK_FW6
    props->setStringDef(pbuilanguage::property,
        pbuilanguage::readPreference(pbuilanguage::preferencePath(STATEPATH)).c_str());
    item_def_t languages[sizeof(pbuilanguage::choices) / sizeof(pbuilanguage::choices[0]) + 2] = {
        {_("Device language"), pbuilanguage::system},
    };
    int languageIndex = 1;
    for (const auto &language : pbuilanguage::choices)
        languages[languageIndex++] = {language.name, language.code};
    createSettingsMenuItem(mainMenu, _menuItemId++, _("Interface language"), "",
                           valueFont, pbuilanguage::property, languages);
#endif
    mainMenu->addItem(advancedMenu);
#ifdef POCKETBOOK_FW6
    mainMenu->addItem(new CRDefaultReaderMenu(mainMenu, _menuItemId++, valueFont));
    mainMenu->addItem(pbCreateDictionaryDownloadsMenu(mainMenu, _menuItemId++));
    auto *backupMenu = new CRSettingsGroupMenu(_wm, mainMenu, _menuItemId++,
        _("Back up and restore"), "", valueFont);
    backupMenu->setSkinName(U"#settings");
    backupMenu->setAccelerators(_menuAccelerators);
    backupMenu->addItem(new CRMenuItem(backupMenu, PB_CMD_EXPORT_READER_BACKUP,
        _("Export backup"), LVImageSourceRef(), LVFontRef()));
    backupMenu->addItem(new CRMenuItem(backupMenu, PB_CMD_RESTORE_READER_BACKUP,
        _("Restore backup"), LVImageSourceRef(), LVFontRef()));
    backupMenu->addItem(new CRMenuItem(backupMenu, PB_CMD_IMPORT_READER_PROGRESS,
        _("Import progress"), LVImageSourceRef(), LVFontRef()));
    backupMenu->reconfigure(0);
    mainMenu->addItem(backupMenu);
#endif
    mainMenu->addItem(aboutMenu);
    captureSettingsBaseline();
    reconfigure(0);

    if( forcePartialBwUpdates )
        SetWeakTimer("FullUpdate", FullUpdate, 150);
}

/// use to override status text
lString32 CRSettingsMenu::getStatusText()
{
    /// find key by command
    int applyKey = 0;
    int applyFlags = 0;
    int cancelKey = 0;
    int cancelFlags = 0;
    if ( _acceleratorTable.isNull() || !_acceleratorTable->findCommandKey( MCMD_OK, 0, applyKey, applyFlags )
        || !_acceleratorTable->findCommandKey( MCMD_CANCEL, 0, cancelKey, cancelFlags ) )
        return _statusText;
    lString32 pattern(_("Press $1 to change option\n$2 to apply, $3 to cancel"));
#ifdef CR_POCKETBOOK
	pattern.replaceParam(1, getCommandKeyName(MCMD_SELECT) );
#else
    pattern.replaceParam(1, getItemNumberKeysName());
#endif
    pattern.replaceParam(2, getCommandKeyName(MCMD_OK) );
    pattern.replaceParam(3, getCommandKeyName(MCMD_CANCEL) );
    return pattern;
}
