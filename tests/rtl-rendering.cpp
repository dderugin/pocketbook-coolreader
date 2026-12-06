#include "crengine.h"
#include "lvdocview.h"
#include "lvxmlutils.h"
#include "testutil.h"

#include <algorithm>
#include <vector>

lString32 pbSkinFileName, openedCacheFile, currentCacheDir;

static ldomNode *findTextNode(ldomNode *node, const lString32 &text)
{
    if (node->isText())
        return node->getText() == text ? node : nullptr;
    for (int i = 0; i < node->getChildCount(); ++i) {
        if (ldomNode *match = findTextNode(node->getChildNode(i), text))
            return match;
    }
    return nullptr;
}

// Crop a rendered paragraph down to its ink, so alignment and margins do not
// affect the comparison with the explicitly encoded Arabic ligature.
static std::vector<lUInt32> paragraphInk(LVDocView &view, LVDrawBuf &page, ldomNode *paragraph)
{
    lvRect para;
    paragraph->getAbsRect(para);
    lvPoint top(para.left, para.top);
    lvPoint bottom(para.right, para.bottom);
    if (!view.docToWindowPoint(top) || !view.docToWindowPoint(bottom, true))
        return {};
    lvRect ink(page.GetWidth(), page.GetHeight(), 0, 0);
    const lUInt32 paper = page.GetPixel(0, 0);
    for (int y = std::max(0, top.y); y < std::min(bottom.y, page.GetHeight()); ++y) {
        for (int x = 0; x < page.GetWidth(); ++x) {
            if (page.GetPixel(x, y) != paper) {
                ink.left = std::min(ink.left, x);
                ink.right = std::max(ink.right, x + 1);
                ink.top = std::min(ink.top, y);
                ink.bottom = std::max(ink.bottom, y + 1);
            }
        }
    }
    if (ink.isEmpty())
        return {};
    std::vector<lUInt32> pixels{static_cast<lUInt32>(ink.width()),
                               static_cast<lUInt32>(ink.height())};
    for (int y = ink.top; y < ink.bottom; ++y)
        for (int x = ink.left; x < ink.right; ++x)
            pixels.push_back(page.GetPixel(x, y));
    return pixels;
}

static int checkRtlRun(ldomNode *text, int offset)
{
    CHECK(text);
    lvRect english, rtl;
    CHECK(ldomXPointer(text, offset).getRectEx(english));
    CHECK(ldomXPointer(text, offset + 4).getRectEx(rtl));
    CHECK(english.top == rtl.top && english.left > rtl.left);
    return 0;
}

static int testBook(const lString32 &path, const char *css, bool arabic, bool epub)
{
    LVDocView view(8);
    view.setDefaultFontFace(lString8("DejaVu Sans"));
    view.Resize(600, 800);
    view.overrideVisiblePageCount(1);
    view.setShowCover(false);
    view.setStyleSheet(UnicodeToUtf8(LVReadTextFile(lString32(css))));
    CRPropRef props = LVCreatePropsContainer();
    props->setInt(PROP_FONT_SHAPING, SHAPING_MODE_HARFBUZZ_LIGHT);
    props->setInt(PROP_STATUS_LINE, 2);
    props->setInt(PROP_FONT_SIZE, 40);
    view.propsUpdateDefaults(props);
    view.propsApply(props);
    CHECK(fontMan->GetShapingMode() == SHAPING_MODE_HARFBUZZ);
    CHECK(view.LoadDocument(path.c_str()));
    LVDocImageRef image = view.getPageImage(0);
    CHECK(!image.isNull() && view.getPageCount() == 1);
    CHECK(view.getDocProps()->getStringDef(DOC_PROP_LANGUAGE) == (arabic ? U"ar" : U"he"));
    ldomNode *root = view.getDocument()->getRootNode();
    ldomNode *mixed = findTextNode(root, arabic ? U"سلام ABC 123 عالم" : U"שלום ABC 123 עולם");
    CHECK(mixed);
    lvRect positions[17];
    for (int i = 0; i < 17; ++i)
        CHECK(ldomXPointer(mixed, i).getRectEx(positions[i]));
    // Both RTL words run right to left, while ABC and 123 preserve LTR order.
    CHECK(positions[0].left > positions[3].left);
    CHECK(positions[3].left > positions[5].left);
    CHECK(positions[5].left < positions[7].left && positions[7].left < positions[9].left);
    CHECK(positions[9].left < positions[11].left);
    CHECK(positions[14].left > positions[16].left && positions[14].left < positions[5].left);
    ldomXRange selection(ldomXPointerEx(mixed, 7), ldomXPointerEx(mixed, 17));
    LVArray<lvRect> segments;
    selection.getSegmentRects(segments);
    CHECK(segments.length() == 2);
    const lvPoint unselected((positions[5].left + positions[5].right) / 2, positions[5].top);
    for (int i = 0; i < segments.length(); ++i)
        CHECK(!segments[i].isPointInside(unselected));
    if (epub) {
        // An explicitly RTL EPUB paragraph starts with an English run.
        CHECK(checkRtlRun(findTextNode(root, arabic ? U"ABC سلام" : U"ABC שלום"), 0) == 0);
        // Inline direction must survive both an HTML break and a preserved newline.
        CHECK(checkRtlRun(findTextNode(root, arabic ? U"DEF سلام" : U"DEF שלום"), 0) == 0);
        CHECK(checkRtlRun(findTextNode(root, arabic ? U"GHI سلام" : U"GHI שלום"), 0) == 0);
        ldomNode *pre = findTextNode(root, arabic ? U"JKL سلام\nMNO سلام" : U"JKL שלום\nMNO שלום");
        CHECK(checkRtlRun(pre, 0) == 0);
        CHECK(checkRtlRun(pre, 9) == 0);

        ldomNode *extraSpace = findTextNode(root, arabic ? U" عالم" : U" עולם");
        ldomNode *singleSpace = findTextNode(root, arabic ? U"عالم" : U"עולם");
        CHECK(extraSpace && singleSpace);
        auto spacedInk = paragraphInk(view, *image->getDrawBuf(), extraSpace->getParentNode()->getParentNode());
        CHECK(!spacedInk.empty());
        CHECK(spacedInk == paragraphInk(view, *image->getDrawBuf(), singleSpace->getParentNode()->getParentNode()));
    }

    ldomNode *shaped = findTextNode(root, arabic ? U"لا" : U"שָׁלוֹם");
    ldomNode *reference = findTextNode(root, arabic ? U"ﻻ" : U"שלום");
    CHECK(shaped && reference);
    auto shapedInk = paragraphInk(view, *image->getDrawBuf(), shaped->getParentNode());
    auto referenceInk = paragraphInk(view, *image->getDrawBuf(), reference->getParentNode());
    CHECK(!shapedInk.empty() && !referenceInk.empty());
    if (arabic) {
        CHECK(shapedInk == referenceInk);
    } else {
        // The marked and unmarked words occupy the same width. Niqqud adds
        // ink above and below the letters.
        CHECK(shapedInk[0] == referenceInk[0] && shapedInk[1] > referenceInk[1]);
    }
    CHECK(view.searchPages(arabic ? U"عالم" : U"עולם", 0, 1) == 0);
    CHECK(view.getMarkedRanges()->length() > 0);
    return 0;
}

int main(int argc, char **argv)
{
    CHECK(argc == 5);
    InitFontManager(lString8::empty_str);
    CHECK(fontMan->RegisterFont(lString8(argv[1])));
    for (bool arabic : {true, false}) {
        for (bool epub : {true, false}) {
            lString32 path = lString32(argv[2]) + (arabic ? U"/ar" : U"/he");
            path += epub ? U".epub" : U".fb2";
            std::fprintf(stderr, "Testing %s\n", LCSTR(path));
            CHECK(testBook(path, argv[epub ? 3 : 4], arabic, epub) == 0);
        }
    }
    ShutdownFontManager();
    return 0;
}
