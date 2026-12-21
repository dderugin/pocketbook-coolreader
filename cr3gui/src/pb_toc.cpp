#include "reader_ui.h"
#include <cri18n.h>
#include "cr3pocketbook.h"
#include "pb_toc.h"
#include <map>

namespace {

constexpr int findChapterId = -1;
constexpr int clearChapterSearchId = -2;
constexpr int noChaptersId = -3;
constexpr int openLandmarksId = -4;
constexpr int returnToContentsId = -5;
constexpr int landmarksButton = -6;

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
                     const std::vector<lString32> &parents, V3DocViewWin &reader)
    : CRFullScreenMenu(wm, id, lString32(_("Contents")), 8, rc),
      props(newProps), _menuAccelerators(menuAccelerators), _reader(reader),
      _document(reader.getDocView()->getDocument())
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

    if (reader.getDocView()->getDocFormat() == doc_format_epub)
        collectLandmarks(*_document->getLandmarks());
    buildItems();
    reconfigure(0);
    if (_currentChapter >= 0) {
        const int actions = isSettingsEditor() ? 0 : (_landmarks.empty() ? 1 : 2);
        const int row = _currentChapter + actions;
        setCurPage(row / _pageItems);
    }

    if (forcePartialBwUpdates)
        SetWeakTimer("FullUpdate", FullUpdate, 150);
}

void CRTocMenu::collectLandmarks(const LVTocItem &root)
{
    for (int i = 0; i < root.getChildCount(); ++i) {
        auto &item = *root.getChild(i);
        auto target = item.getXPointer();
        if (!item.getName().empty() && !target.isNull())
            _landmarks.push_back({item.getName(), target});
        collectLandmarks(item);
    }
}

void CRTocMenu::drawTitleBar()
{
    if (!isSettingsEditor() || (_chapters.empty() && _landmarks.empty())) {
        CRFullScreenMenu::drawTitleBar();
        return;
    }
    const auto context = !_showingLandmarks && !_query.empty() ? _query : lString32("CoolReader");
    lString32 action;
    int actionButton = BTN_SETTINGS_SEARCH;
    if (!_showingLandmarks) {
        if (!_landmarks.empty()) {
            action = _("Landmarks");
            actionButton = landmarksButton;
        } else {
            action = _("Find chapter");
        }
    }
    drawReaderHeader(_label, context, settingsFont(), settingsFont(true), lString32(_("Back")),
                     action, actionButton, !_showingLandmarks && !_landmarks.empty() && !_chapters.empty());
}

bool CRTocMenu::onCommand(int command, int params)
{
    const bool button = command == DCMD_BUTTON_PRESSED || command == DCMD_BUTTON_PRESSED_LONG;
    if (_showingLandmarks && (command == MCMD_CANCEL || (button && params == BTN_CLOSE))) {
        showLandmarks(false);
        return true;
    }
    if (button && params == landmarksButton && !_landmarks.empty()) {
        showLandmarks(true);
        return true;
    }
    if (button && params == BTN_SETTINGS_SEARCH && !_showingLandmarks && !_chapters.empty()) {
        findChapter();
        return true;
    }
    return CRMenu::onCommand(command, params);
}

void CRTocMenu::showLandmarks(bool show)
{
    if (show)
        _chapterTop = _topItem;
    _showingLandmarks = show;
    _label = show ? _("Landmarks") : _("Contents");
    rebuildItems(show ? 0 : _chapterTop);
}

bool CRTocMenu::onItemSelect(int index, int param)
{
    if (index >= 0 && index < _items.length()) {
        const int id = _items[index]->getId();
        if (_showingLandmarks) {
            if (id == returnToContentsId) {
                showLandmarks(false);
            } else {
                auto &view = *_reader.getDocView();
                if (view.getDocument() == _document) {
                    view.savePosToNavigationHistory();
                    view.goToBookmark(_landmarks[id].target);
                    view.updateBookMarksRanges();
                    _reader.requestFullRedraw();
                }
                auto *wm = _wm;
                closeMenu(0);
                wm->update(true);
            }
            return true;
        }
        switch (id) {
        case openLandmarksId:
            showLandmarks(true);
            return true;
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
    rebuildItems(_query.empty() ? _browseTop : 0);
}

void CRTocMenu::rebuildItems(int top)
{
    _items.clear();
    _topItem = 0;
    _selectedItem = -1;
    invalidateControls();
    buildItems();
    reconfigure(0);
    _topItem = top;
    _pageUpdate = true;
    setDirty();
    _wm->update(true);
}

void CRTocMenu::buildItems()
{
    if (_showingLandmarks) {
        if (!isSettingsEditor())
            addItem(new ChapterRow(this, returnToContentsId, lString32(_("Contents")), lString32()));
        for (size_t i = 0; i < _landmarks.size(); ++i)
            addItem(new ChapterRow(this, static_cast<int>(i), _landmarks[i].title, lString32()));
        return;
    }
    if (!isSettingsEditor() && !_landmarks.empty())
        addItem(new ChapterRow(this, openLandmarksId, lString32(_("Landmarks")), lString32()));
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
