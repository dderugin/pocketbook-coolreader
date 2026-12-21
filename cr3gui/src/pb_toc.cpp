#include "reader_ui.h"
#include <cri18n.h>
#include "cr3pocketbook.h"
#include "pb_toc.h"
#include <map>

namespace {

constexpr int findChapterId = -1;
constexpr int clearChapterSearchId = -2;
constexpr int noChaptersId = -3;
constexpr int findChapterButton = -5;

lString32 searchTitle(lString32 text)
{
    text.trimDoubleSpaces(false, false);
    return text.lowercase();
}

class ChapterRow : public CRMenuItem {
    lString32 _detail;
public:
    ChapterRow(CRMenu *menu, int id, const lString32 &label, const lString32 &detail)
        : CRMenuItem(menu, id, label, LVImageSourceRef(), LVFontRef()), _detail(detail) {}
    lString32 getSubmenuValue() override { return _detail; }
};

}

CRTocMenu::CRTocMenu(CRGUIWindowManager *wm, CRPropRef newProps, int id,
                     CRGUIAcceleratorTableRef menuAccelerators, lvRect &rc,
                     tocentry *tocItems, int length, int currentPage,
                     const std::vector<lString32> &parents)
    : CRFullScreenMenu(wm, id, lString32(_("Contents")), 8, rc),
      props(newProps), _menuAccelerators(menuAccelerators)
{
    if (!fontAntiAliasingActivated())
        forcePartialBwUpdates = true;

    setSkinName(U"#touch-toc");
    styleReaderMenu(this);
    _fullscreen = true;
    setAccelerators(_menuAccelerators);

    const auto titleOrder = [](const lString32 &left, const lString32 &right) {
        return left.compare(right) < 0;
    };
    std::map<lString32, int, decltype(titleOrder)> titleCounts(titleOrder);
    _chapters.reserve(length);
    for (int i = 0; i < length; ++i) {
        const auto &item = tocItems[i];
        const lString32 title = Utf8ToUnicode(item.text);
        const auto matchTitle = searchTitle(title);
        ++titleCounts[matchTitle];
        const auto parent = static_cast<size_t>(i) < parents.size() ? parents[i] : lString32();
        _chapters.push_back({title, matchTitle, parent, item.level, item.page, false});
        if (currentPage >= item.position)
            _currentChapter = i;
    }
    for (auto &chapter : _chapters)
        chapter.duplicate = titleCounts[chapter.matchTitle] > 1;

    buildItems();
    reconfigure(0);
    if (_currentChapter >= 0) {
        const int row = _currentChapter + (isSettingsEditor() ? 0 : 1);
        setCurPage(row / _pageItems);
    }

    if (forcePartialBwUpdates)
        SetWeakTimer("FullUpdate", FullUpdate, 150);
}

void CRTocMenu::drawTitleBar()
{
    if (!isSettingsEditor() || _chapters.empty()) {
        CRFullScreenMenu::drawTitleBar();
        return;
    }
    drawReaderHeader(_label, _query.empty() ? lString32("CoolReader") : _query,
                     settingsFont(), settingsFont(true), lString32(_("Back")),
                     lString32(_("Find chapter")), findChapterButton);
}

bool CRTocMenu::onCommand(int command, int params)
{
    if (command == DCMD_BUTTON_PRESSED && params == findChapterButton) {
        findChapter();
        return true;
    }
    return CRMenu::onCommand(command, params);
}

bool CRTocMenu::onItemSelect(int index, int param)
{
    if (index >= 0 && index < _items.length()) {
        switch (_items[index]->getId()) {
        case findChapterId:
            findChapter();
            return true;
        case clearChapterSearchId:
            setQuery(lString32());
            return true;
        case noChaptersId:
            return true;
        }
    }
    return CRMenu::onItemSelect(index, param);
}

void CRTocMenu::findChapter()
{
    pbOpenChapterSearchKeyboard(_wm, _query, [this](const lString32 &query) { setQuery(query); });
}

void CRTocMenu::setQuery(const lString32 &query)
{
    if (_query.empty())
        _browseTop = _topItem;
    _query = query;
    _query.trimDoubleSpaces(false, false);
    _items.clear();
    _topItem = 0;
    _selectedItem = -1;
    invalidateControls();
    buildItems();
    reconfigure(0);
    if (_query.empty())
        _topItem = _browseTop;
    _pageUpdate = true;
    setDirty();
    _wm->update(true);
}

void CRTocMenu::buildItems()
{
    if (_chapters.empty()) {
        addItem(new ChapterRow(this, noChaptersId, lString32(_("Empty TOC")), lString32()));
        return;
    }

    if (!isSettingsEditor())
        addItem(new ChapterRow(this, findChapterId, lString32(_("Find chapter")), _query));
    if (!_query.empty())
        addItem(new ChapterRow(this, clearChapterSearchId, lString32(_("Clear chapter search")), lString32()));

    const int firstResult = _items.length();
    const auto query = searchTitle(_query);
    for (size_t i = 0; i < _chapters.size(); ++i) {
        const auto &chapter = _chapters[i];
        if (!query.empty() && chapter.matchTitle.pos(query) < 0)
            continue;
        lString32 label = chapter.title;
        lString32 detail;
        if (query.empty()) {
            if (static_cast<int>(i) == _currentChapter)
                label = U">  " + label;
            for (int level = chapter.level; level > 1; --level)
                label = U"     " + label;
        } else if (chapter.duplicate) {
            detail = chapter.parents;
            if (detail.empty())
                detail = lString32::itoa(chapter.page);
            if (!isSettingsEditor())
                label << U" — " << detail;
        }
        addItem(new ChapterRow(this, PB_TOC_SAFE_CMD_RANGE + chapter.page, label, detail));
    }
    if (_items.length() == firstResult)
        addItem(new ChapterRow(this, noChaptersId, lString32(_("No matching chapters.")), lString32()));
}
