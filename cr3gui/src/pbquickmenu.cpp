#include "pbquickmenu.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <tuple>

ibitmap *LVImageSourceRef_to_ibitmab(LVImageSourceRef &img);

int pbQuickMenuPageAt(int x, int barLeft, int barWidth, int pageCount)
{
    if (pageCount <= 0 || barWidth <= 0)
        return 0;
    const int offset = std::min(std::max(x - barLeft, 0), barWidth);
    return std::max(1, static_cast<int>(static_cast<lInt64>(offset) * pageCount / barWidth));
}

int pbQuickMenuRequestedPage(const lString32 &text, int pageCount)
{
    if (text.empty() || pageCount <= 0)
        return 0;
    int page = 0;
    for (int i = 0; i < text.length(); ++i) {
        const lChar32 ch = text[i];
        if (ch < U'0' || ch > U'9')
            return 0;
        const lInt64 value = static_cast<lInt64>(page) * 10 + (ch - U'0');
        page = static_cast<int>(std::min(value, static_cast<lInt64>(pageCount)));
    }
    return std::max(1, page);
}

namespace {
constexpr int bookmarkIcon = 2;

bool canvasContains(const icanvas &canvas, const lvRect &rect)
{
    return !rect.isEmpty() && rect.left >= 0 && rect.top >= 0 &&
           rect.right <= canvas.width && rect.bottom <= canvas.height &&
           rect.left >= canvas.clipx1 && rect.top >= canvas.clipy1 &&
           rect.right - 1 <= canvas.clipx2 && rect.bottom - 1 <= canvas.clipy2;
}

bool drawIcon(const CRSkinRef &skin, const lvRect &rect, int index, bool bookmarked, bool pressed)
{
    lString32 path = lString32("icon_") + pbQuickMenuIconNames[index];
    if (index == bookmarkIcon && bookmarked)
        path += "_alt";
    if (pressed)
        path += "_tap";
    path += ".png";
    LVImageSourceRef image = skin->getImage(path);
    if (image.isNull())
        return false;
    ibitmap *bitmap = LVImageSourceRef_to_ibitmab(image);
    if (!bitmap)
        return false;
    StretchBitmap(rect.left, rect.top, rect.width(), rect.height(), bitmap, 0);
    // Preserve the white strip that covers the scaler's right-edge artifact.
    const int whiteEdge = std::round(rect.width() * 0.04);
    FillArea(rect.right - whiteEdge, rect.top, whiteEdge, rect.height(), 0xFFFFFF);
    free(bitmap);
    return true;
}

#ifdef POCKETBOOK_FW6
void drawShortcut(const CRSkinRef &skin, const lvRect &rect, const PBQuickMenuAction &action, bool pressed)
{
    LVGrayDrawBuf buffer(rect.width(), rect.height(), 8);
    buffer.Clear(buffer.GetWhiteColor());
    const int size = std::min(rect.width(), rect.height()) / 2;
    const int left = (rect.width() - size) / 2;
    pbQuickMenuDrawGlyph(buffer, skin, action.icon, lvRect(left, 1, left + size, 1 + size));
    const auto caption = lString32(_(action.label));
    lString32 lines[] = {caption, lString32()};
    const int labelHeight = rect.height() - size - 2;
    const auto labelWidth = static_cast<unsigned>(std::max(0, rect.width() - 3));
    int fontSize = std::max(8, labelHeight / 2);
    const auto captionFont = [&] {
        return fontMan->GetFont(fontSize, 500, false, css_ff_sans_serif, lString8("DejaVu Sans"));
    };
    auto font = captionFont();
    if (!font.isNull() && font->getTextWidth(caption.c_str(), caption.length()) > labelWidth) {
        const int space = caption.pos(U' ');
        if (space >= 0) {
            lines[0] = caption.substr(0, space);
            lines[1] = caption.substr(space + 1);
        }
    }

    // Keep both a wrapped caption and its descenders within the slot.
    const int rows = lines[1].empty() ? 1 : 2;
    while (!font.isNull() && fontSize > 6 &&
            (rows * font->getHeight() > labelHeight ||
             font->getTextWidth(lines[0].c_str(), lines[0].length()) > labelWidth ||
             font->getTextWidth(lines[1].c_str(), lines[1].length()) > labelWidth)) {
        --fontSize;
        font = captionFont();
    }

    if (!font.isNull()) {
        buffer.SetTextColor(buffer.GetBlackColor());
        int y = size + 1 + (labelHeight - rows * font->getHeight()) / 2;
        for (int row = 0; row < rows; ++row, y += font->getHeight()) {
            const auto &line = lines[row];
            const int width = font->getTextWidth(line.c_str(), line.length());
            font->DrawTextString(&buffer, (rect.width() - width) / 2, y, line.c_str(), line.length(), U'?');
        }
    }
    if (pressed)
        buffer.InvertRect(0, 0, rect.width(), rect.height());
    Stretch(buffer.GetScanLine(0), IMAGE_GRAY8, rect.width(), rect.height(), buffer.GetRowSize(),
            rect.left, rect.top, rect.width(), rect.height(), 0);
}
#endif

}

bool PBQuickMenuLayout::operator==(const PBQuickMenuLayout &other) const
{
    return std::tie(width, height, iconWidth, iconHeight, spacing, orientation) ==
           std::tie(other.width, other.height, other.iconWidth, other.iconHeight, other.spacing, other.orientation);
}

void PBQuickMenuIcons::CanvasRegion::capture(const icanvas &canvas, const lvRect &rect)
{
    const int rowBytes = rect.width();
    _pixels.resize(static_cast<size_t>(rect.height()) * rowBytes);
    const lUInt8 *row = canvas.addr + rect.top * canvas.scanline + rect.left;
    for (int y = 0; y < rect.height(); ++y, row += canvas.scanline)
        memcpy(_pixels.data() + y * rowBytes, row, rowBytes);
}

bool PBQuickMenuIcons::CanvasRegion::restore(icanvas &canvas, const lvRect &rect) const
{
    if (_pixels.empty())
        return false;
    const int rowBytes = rect.width();
    lUInt8 *row = canvas.addr + rect.top * canvas.scanline + rect.left;
    for (int y = 0; y < rect.height(); ++y, row += canvas.scanline)
        memcpy(row, _pixels.data() + y * rowBytes, rowBytes);
    return true;
}

icanvas *PBQuickMenuIcons::prepare(const CRSkinRef &skin, const PBQuickMenuLayout &layout)
{
    icanvas *canvas = GetCanvas();
    // InkView can leave background pixels intact when drawing to packed canvases.
    if (!canvas || !canvas->addr || canvas->width != layout.width || canvas->height != layout.height ||
        canvas->depth != 8 || canvas->scanline < canvas->width)
        return NULL;
    if (_skin.get() != skin.get() || !(_layout == layout) || _scanline != canvas->scanline) {
        _skin = skin;
        _layout = layout;
        _scanline = canvas->scanline;
        for (CanvasRegion &strip : _strips)
            strip.clear();
        for (CanvasRegion &pressed : _pressed)
            pressed.clear();
    }
    return canvas;
}

#ifdef POCKETBOOK_FW6
void PBQuickMenuIcons::setAssignments(const PBQuickMenuAssignments &assignments)
{
    if (_assignments == assignments)
        return;
    _assignments = assignments;
    for (auto &strip : _strips)
        strip.clear();
    for (auto &pressed : _pressed)
        pressed.clear();
}
#endif

void PBQuickMenuIcons::drawTop(const CRSkinRef &skin, const PBQuickMenuLayout &layout, bool bookmarked)
{
    icanvas *canvas = prepare(skin, layout);
    const lvRect strip(0, 0, layout.width, layout.iconHeight + 2);
    const bool canCache = canvas && canvasContains(*canvas, strip);
    CanvasRegion &cached = _strips[bookmarked];
    if (canCache && cached.restore(*canvas, strip))
        return;

    FillArea(0, 0, strip.width(), strip.height(), 0xFFFFFF);
    FillArea(0, layout.iconHeight, layout.width, 1, 0x000000);
    int x = layout.spacing;
    for (int index = 0; index < pbQuickMenuIconCount; ++index) {
        const lvRect rect(x, 0, x + layout.iconWidth, layout.iconHeight);
#ifdef POCKETBOOK_FW6
        if (_assignments[index])
            drawShortcut(skin, rect, *_assignments[index], false);
        else
#endif
            drawIcon(skin, rect, index, bookmarked, false);
        x += layout.iconWidth + layout.spacing;
    }
    if (canCache)
        cached.capture(*canvas, strip);
}

bool PBQuickMenuIcons::drawPressed(const CRSkinRef &skin, const PBQuickMenuLayout &layout, bool bookmarked, int index)
{
    icanvas *canvas = prepare(skin, layout);
    const int x = layout.spacing + index * (layout.iconWidth + layout.spacing);
    const lvRect rect(x, 0, x + layout.iconWidth, layout.iconHeight);
    const bool canCache = canvas && canvasContains(*canvas, rect);
    CanvasRegion &cached = _pressed[index == bookmarkIcon && bookmarked ? pbQuickMenuIconCount : index];
    if (canCache && cached.restore(*canvas, rect))
        return true;
#ifdef POCKETBOOK_FW6
    if (_assignments[index])
        drawShortcut(skin, rect, *_assignments[index], true);
    else
#endif
    if (!drawIcon(skin, rect, index, bookmarked, true))
        return false;
    if (canCache)
        cached.capture(*canvas, rect);
    return true;
}
