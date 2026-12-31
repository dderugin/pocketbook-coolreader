#ifndef CR3_PBQUICKMENU_H
#define CR3_PBQUICKMENU_H

#include "crskin.h"
#include "mainwnd.h"
#include "cr3pocketbook.h"
#include "cri18n.h"
#include "lvstreamutils.h"
#include <algorithm>
#include <array>
#include <inkview.h>
#include <vector>

constexpr int pbQuickMenuIconCount = 7;
constexpr const char *pbQuickMenuIconNames[pbQuickMenuIconCount] = {
    "home", "toc", "bookmarks", "dictionary", "search", "rotate", "settings"
};
int pbQuickMenuPageAt(int x, int barLeft, int barWidth, int pageCount);
int pbQuickMenuRequestedPage(const lString32 &text, int pageCount);

#ifdef POCKETBOOK_FW6
struct PBQuickMenuAction {
    const char *id;
    const char *label;
    int command;
    int parameter;
    int icon;
};

struct PBQuickMenuSlot {
    int icon;
    const char *property;
    const char *label;
};

// Mark descriptor labels for extraction, then translate when rendering them.
#define N_(text) text
inline const std::array<PBQuickMenuSlot, 3> &pbQuickMenuSlots()
{
    static const std::array<PBQuickMenuSlot, 3> slots = {{
        {1, "cr3.pocketbook.quickmenu.contents", N_("Contents slot")},
        {3, "cr3.pocketbook.quickmenu.dictionary", N_("Dictionary slot")},
        {4, "cr3.pocketbook.quickmenu.search", N_("Search slot")}
    }};
    return slots;
}

inline const std::array<PBQuickMenuAction, 8> &pbQuickMenuActions()
{
    static const std::array<PBQuickMenuAction, 8> actions = {{
        {"device", N_("Device default"), 0, 0, -1},
        {"contents", N_("Contents"), PB_CMD_CONTENTS, 0, 1},
        {"dictionary", N_("Dictionary"), MCMD_DICT, 0, 3},
        {"search", N_("Search"), MCMD_SEARCH, 0, 4},
        {"recent", N_("Recent books"), MCMD_RECENT_BOOK_LIST, 0, -1},
        {"reading-time", N_("Reading time"), PB_CMD_READING_TIME, 0, -1},
        {"page", N_("Go to page"), MCMD_GO_PAGE, 0, -1},
        {"bookmarks", N_("Bookmarks"), MCMD_BOOKMARK_LIST_GO_MODE, 0, 2}
    }};
    return actions;
}

#undef N_

using PBQuickMenuAssignments = std::array<const PBQuickMenuAction *, pbQuickMenuIconCount>;

inline const PBQuickMenuAction *pbQuickMenuAction(CRPropRef props, const PBQuickMenuSlot &slot)
{
    const auto id = props->getStringDef(slot.property);
    for (const auto &action : pbQuickMenuActions())
        if (action.command && id == action.id)
            return &action;
    return nullptr;
}

inline PBQuickMenuAssignments pbQuickMenuAssignments(CRPropRef props)
{
    PBQuickMenuAssignments assignments{};
    for (const auto &slot : pbQuickMenuSlots())
        assignments[slot.icon] = pbQuickMenuAction(props, slot);
    return assignments;
}

inline bool pbQuickMenuUsesIconStrip(const lString32 &skin, CRGUIScreen *screen)
{
    const auto filename = LVExtractFilename(skin);
    return screen->isTouchSupported() && std::max(screen->getWidth(), screen->getHeight()) > 800 &&
        (filename == U"pb626fw5.cr3skin" || filename == U"pb631fw5.cr3skin");
}

inline void pbQuickMenuDrawGlyph(LVDrawBuf &buf, const CRSkinRef &skin, int icon, const lvRect &rect)
{
    if (icon >= 0 && !skin.isNull()) {
        auto image = skin->getImage(lString32("icon_") + pbQuickMenuIconNames[icon] + U".png");
        if (!image.isNull()) {
            buf.Draw(image, rect.left, rect.top, rect.width(), rect.height());
            return;
        }
    }
    const int stroke = std::max(1, rect.width() / 14);
    buf.DrawFrame(rect, buf.GetBlackColor(), stroke);
    for (int line = 1; line <= 3; ++line) {
        const int y = rect.top + rect.height() * line / 4;
        buf.FillRect(rect.left + 3 * stroke, y, rect.right - 3 * stroke, y + stroke, buf.GetBlackColor());
    }
}
#endif


struct PBQuickMenuLayout {
    int width, height, iconWidth, iconHeight, spacing, orientation;
    bool operator==(const PBQuickMenuLayout &other) const;
};

class PBQuickMenuIcons {
    class CanvasRegion {
        std::vector<lUInt8> _pixels;
    public:
        void capture(const icanvas &canvas, const lvRect &rect);
        bool restore(icanvas &canvas, const lvRect &rect) const;
        void clear() { _pixels.clear(); }
    };

#ifdef POCKETBOOK_FW6
    PBQuickMenuAssignments _assignments{};
#endif
    CRSkinRef _skin;
    PBQuickMenuLayout _layout{};
    int _scanline = 0;
    CanvasRegion _strips[2];
    CanvasRegion _pressed[pbQuickMenuIconCount + 1];
    icanvas *prepare(const CRSkinRef &skin, const PBQuickMenuLayout &layout);
public:
#ifdef POCKETBOOK_FW6
    void setAssignments(const PBQuickMenuAssignments &assignments);
#endif
    void drawTop(const CRSkinRef &skin, const PBQuickMenuLayout &layout, bool bookmarked);
    bool drawPressed(const CRSkinRef &skin, const PBQuickMenuLayout &layout, bool bookmarked, int index);
};

#endif
