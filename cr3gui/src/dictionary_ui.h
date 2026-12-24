#ifndef CR3_DICTIONARY_UI_H
#define CR3_DICTIONARY_UI_H
#include "crgui.h"
#include <algorithm>
#include <cstdlib>

namespace dictview {
inline CRGUIAcceleratorTableRef withPageKeys(CRGUIAcceleratorTableRef dictionary,
                                             CRGUIAcceleratorTableRef reader)
{
    if (reader.isNull())
        return dictionary;
    CRGUIAcceleratorTableRef keys(dictionary.isNull() ? new CRGUIAcceleratorTable()
                                                       : new CRGUIAcceleratorTable(*dictionary));
    for (int command : {DCMD_PAGEUP, DCMD_PAGEDOWN}) {
        int key, flags;
        if (reader->findCommandKey(command, 0, key, flags) && !keys->findKeyAccelerator(key, flags))
            keys->add(key, flags, command, 0);
    }
    return keys;
}

inline int titleHeight(const lvRect &window, bool showToolbar) {
    const int row = std::min(window.height()/4, window.width() >= 1000 ? 72 : 56);
    return showToolbar ? 2 * row : row;
}
// The same rectangles drive painting and touch input, in every orientation.
struct Header {
    static constexpr int resizeButton = 7;
    static constexpr int buttonCount = 8;
    lvRect buttons[buttonCount];
    Header(const lvRect &rc, bool showToolbar, bool showEntries = false) {
        int middle = showToolbar ? rc.top + rc.height()/2 : rc.bottom;
        int closeWidth = std::max(80, rc.width()/7);
        buttons[0] = lvRect(rc.left,rc.top,rc.right-closeWidth,middle);
        buttons[1] = lvRect(rc.right-closeWidth,rc.top,rc.right,middle);
        const int resizeWidth = std::max(100, rc.width() / 4);
        buttons[resizeButton] = lvRect(buttons[0].right - resizeWidth, rc.top, buttons[0].right, middle);
        buttons[0].right -= resizeWidth;
        if (!showToolbar) {
            if (showEntries) {
                const int width = std::min(buttons[0].width() / 3, std::max(90, rc.width() / 6));
                buttons[4] = lvRect(buttons[0].right - width, rc.top, buttons[0].right, middle);
                buttons[0].right -= width;
            }
            return;
        }
        const int order[] = {6,4,5,2,3};
        for (int i=0;i<5;++i)
            buttons[order[i]] = lvRect(rc.left+rc.width()*i/5,middle,rc.left+rc.width()*(i+1)/5,rc.bottom);
    }
    int hit(int x,int y) const {
        for (int i=0;i<buttonCount;++i) if (buttons[i].isPointInside(lvPoint(x,y))) return i;
        return -1;
    }
};
enum class TouchAction { None, Tap, PreviousPage, NextPage };
class TouchGesture {
    lvPoint origin;
    int threshold = 0;
    bool active = false, inScrollableArea = false, moved = false, cancelled = false;

public:
    bool captured() const { return active; }
    void begin(lvPoint point, bool scrollable, const lvRect &panel) {
        origin = point;
        active = true;
        inScrollableArea = scrollable;
        moved = cancelled = false;
        threshold = std::max(24, std::min(48, std::min(panel.width(), panel.height()) / 12));
    }
    void move(lvPoint point) {
        moved = moved || std::max(std::abs(point.x - origin.x), std::abs(point.y - origin.y)) > threshold / 3;
    }
    void cancel() { cancelled = true; }
    void reset() { active = false; }
    TouchAction release(lvPoint point) {
        if (!active)
            return TouchAction::None;
        reset();
        if (cancelled)
            return TouchAction::None;
        int dy = point.y - origin.y;
        if (inScrollableArea && std::abs(dy) >= threshold && std::abs(dy) > std::abs(point.x - origin.x))
            return dy < 0 ? TouchAction::NextPage : TouchAction::PreviousPage;
        move(point);
        return moved ? TouchAction::None : TouchAction::Tap;
    }
};
struct Scrollbar {
    static constexpr int gutterWidth = 24;
    lvRect hitArea, track, thumb;
    int lastSpread = 0;
    int visiblePages = 1;
    bool relative = false;

    Scrollbar() = default;
    Scrollbar(const lvRect &client, int page, int pageCount, int visible)
        : visiblePages(visible) {
        if (visible <= 0 || pageCount <= visible || client.width() < gutterWidth || client.height() < 36)
            return;
        lastSpread = (pageCount - 1) / visible;
        hitArea = lvRect(client.right - gutterWidth, client.top, client.right, client.bottom);
        const int center = (hitArea.left + hitArea.right) / 2;
        track = lvRect(center - 2, client.top + 6, center + 2, client.bottom - 6);
        const int thumbHeight = std::max(16, track.height() / (lastSpread + 1));
        const int spread = std::max(0, std::min(lastSpread, page / visible));
        const int top = track.top + static_cast<int>(static_cast<lInt64>(track.height() - thumbHeight) * spread / lastSpread);
        thumb = lvRect(center - 5, top, center + 5, top + thumbHeight);
    }

    // A cursor-based dictionary only exposes its immediate neighbors.
    Scrollbar(const lvRect &client, bool earlier, bool later)
        : Scrollbar(client, earlier ? 1 : 0, earlier && later ? 3 : (earlier || later ? 2 : 1), 1) {
        relative = true;
    }

    int pageAt(int thumbTop) const {
        const int travel = track.height() - thumb.height();
        if (travel <= 0) return 0;
        const int offset = std::max(0, std::min(travel, thumbTop - track.top));
        const int spread = static_cast<int>((static_cast<lInt64>(offset) * lastSpread + travel / 2) / travel);
        return spread * visiblePages;
    }

    void draw(LVDrawBuf &buf) const {
        if (hitArea.isEmpty()) return;
        buf.FillRect(track, 0xaaaaaa);
        buf.FillRect(thumb, 0x000000);
    }
};
struct Entries {
    lvRect area;
    int count;
    explicit Entries(const lvRect &rc) : area(rc),
        count(std::max(1,rc.height()/(rc.width()>=1000?96:76))) {}
    lvRect row(int i) const { return lvRect(area.left,area.top+area.height()*i/count,area.right,area.top+area.height()*(i+1)/count); }
    int hit(int x,int y,int available) const {
        if (!area.isPointInside(lvPoint(x,y))) return -1;
        for (int i=0;i<std::min(count,available);++i) if (row(i).isPointInside(lvPoint(x,y))) return i;
        return -1;
    }
};
inline LVFontRef font(int size,bool bold=false) {
    return fontMan->GetFont(size,bold?700:400,false,css_ff_sans_serif,lString8("Liberation Sans, DejaVu Sans"));
}
inline lString32 fit(lString32 text, LVFontRef f, int width) {
    if (width<=0 || f.isNull()) return lString32();
    if (f->getTextWidth(text.c_str(),text.length())<=static_cast<unsigned>(width)) return text;
    int low=0,high=text.length();
    while (low<high) {
        int middle=(low+high+1)/2;
        lString32 candidate=text.substr(0,middle)+U"…";
        if (f->getTextWidth(candidate.c_str(),candidate.length())<=static_cast<unsigned>(width)) low=middle;
        else high=middle-1;
    }
    return text.substr(0,low)+U"…";
}
inline void label(LVDrawBuf &buf,CRRectSkinRef skin,const lvRect &rc,const lString32 &text,int size,bool bold=false,bool center=false) {
    lvRect padded(rc); padded.left+=10; padded.right-=10;
    LVFontRef f=font(size,bold);
    skin->drawText(buf,padded,fit(text,f,padded.width()),f,0,0xffffff,
        SKIN_VALIGN_CENTER | (center?SKIN_HALIGN_CENTER:SKIN_HALIGN_LEFT));
}
inline void dropdown(LVDrawBuf &buf,const lvRect &rc) {
    // Draw the indicator ourselves: reader fonts may not contain U+25BE.
    int x=rc.right-24, y=(rc.top+rc.bottom)/2-4;
    for (int row=0;row<8;++row) buf.FillRect(x-8+row,y+row,x+8-row,y+row+1,0);
}
inline void header(LVDrawBuf &buf,CRRectSkinRef skin,const lvRect &rc,const lString32 &caption,int selected,bool active,bool showToolbar,
                   bool showEntries = false, bool expanded = false) {
    skin->draw(buf,rc);
    Header layout(rc,showToolbar,showEntries);
    const char *labels[] = {"", _("Close"), _("Google"), _("Wikipedia"), _("Entries"), _("Pick word"), _("Search"),
                            expanded ? _("Collapse") : _("Expand")};
    int size=std::max(14,std::min(rc.width()>=1000?30:24,layout.buttons[0].height()/2));
    for (int i = 0; i < Header::buttonCount; ++i) {
        const lvRect &r=layout.buttons[i];
        if (r.isEmpty()) continue;
        lvRect text(r);
        if (i == 0) {
            dropdown(buf, text);
            text.right -= 36;
        }
        label(buf,skin,text,i==0?caption:lString32(labels[i]),size,i==0,i!=0);
        buf.FillRect(r.left,r.bottom-1,r.right,r.bottom,0);
        if (i!=0) buf.FillRect(r.left,r.top,r.left+1,r.bottom,0);
        if (active && selected==i) buf.InvertRect(r.left+2,r.top+2,r.right-2,r.bottom-2);
    }
}
inline void entryGroup(LVDrawBuf &buf, CRRectSkinRef skin, const lvRect &rc, const lString32 &name) {
    buf.FillRect(rc, 0xeeeeee);
    label(buf, skin, rc, name, std::min(22, rc.height() - 3), true);
    buf.FillRect(rc.left, rc.bottom - 1, rc.right, rc.bottom, 0xaaaaaa);
}
inline void entry(LVDrawBuf &buf,CRRectSkinRef skin,const lvRect &rc,const lString32 &word,const lString32 &preview,bool selected) {
    buf.FillRect(rc,0xffffff);
    lvRect title(rc),detail(rc); title.bottom=rc.top+rc.height()/2; detail.top=title.bottom;
    int size=std::max(16,std::min(34,rc.height()/3));
    label(buf,skin,title,word,size,true);
    label(buf,skin,detail,preview,size-3);
    buf.FillRect(rc.left,rc.bottom-1,rc.right,rc.bottom,0xaaaaaa);
    if (selected) buf.InvertRect(rc.left+2,rc.top+2,rc.right-2,rc.bottom-2);
}
inline lString32 entrySummary(lString32 text) {
    // A row should show the meaning before a dictionary's long list of IPA
    // variants. Pronunciation remains intact in the full article.
    int start=0;
    while (start<text.length() && text[start]==U'/') {
        int end=start+1;
        while (end<text.length() && text[end]!=U'/') ++end;
        if (end==text.length() || (end+1<text.length() && text[end+1]!=U' ' && text[end+1]!=U',')) break;
        int next=end+1;
        while (next<text.length() && (text[next]==U' ' || text[next]==U',')) ++next;
        if (next==text.length()) break;
        start=next;
    }
    if (start) text=text.substr(start);
    return text;
}
inline lString32 name(lString32 raw, const char **code = nullptr) {
    if (code) *code = nullptr;
    int suffix = raw.pos(U" (StarDict)");
    lString32 plain = suffix < 0 ? raw : raw.substr(0, suffix);
    const struct {
        const char *code;
        const char *original;
        const char *label;
    } names[] = {
        {"ca-ca", "reader.dict CA", _("Catalan definitions")},
        {"ca-en", "català-English FreeDict+WikDict dictionary", _("Catalan → English")},
        {"cs-cs", "reader.dict CS", _("Czech definitions")},
        {"cs-en", "čeština-English FreeDict+WikDict dictionary", _("Czech → English")},
        {"cs-ru", "čeština-Русский FreeDict+WikDict dictionary", _("Czech → Russian")},
        {"da-da", "reader.dict DA", _("Danish definitions")},
        {"da-en", "dansk-English FreeDict+WikDict dictionary (da-en)", _("Danish → English")},
        {"de-de", "reader.dict DE", _("German definitions")},
        {"de-en", "Deutsch-English FreeDict+WikDict dictionary (de-en)", _("German → English")},
        {"el-el", "reader.dict EL", _("Greek definitions")},
        {"el-en", "ελληνικά-English FreeDict+WikDict dictionary (el-en)", _("Greek → English")},
        {"nl-nl", "reader.dict NL", _("Dutch definitions")},
        {"nl-en", "Nederlands-English FreeDict+WikDict dictionary (nl-en)", _("Dutch → English")},
        {"en-en", "reader.dict EN", _("English definitions")},
        {"en-ca", "English-català FreeDict+WikDict dictionary", _("English → Catalan")},
        {"en-cs", "English-čeština FreeDict+WikDict dictionary", _("English → Czech")},
        {"en-da", "English-dansk FreeDict+WikDict dictionary (en-da)", _("English → Danish")},
        {"en-de", "English-Deutsch FreeDict+WikDict dictionary (en-de)", _("English → German")},
        {"en-el", "English-ελληνικά FreeDict+WikDict dictionary (en-el)", _("English → Greek")},
        {"en-nl", "English-Nederlands FreeDict+WikDict dictionary (en-nl)", _("English → Dutch")},
        {"en-es", "English-español FreeDict+WikDict dictionary (en-es)", _("English → Spanish")},
        {"en-fi", "English-suomi FreeDict+WikDict dictionary (en-fi)", _("English → Finnish")},
        {"en-fr", "English-français FreeDict+WikDict dictionary (en-fr)", _("English → French")},
        {"en-it", "English-italiano FreeDict+WikDict dictionary (en-it)", _("English → Italian")},
        {"en-pl", "English-język polski FreeDict+WikDict dictionary (en-pl)", _("English → Polish")},
        {"en-pt", "English-português FreeDict+WikDict dictionary (en-pt)", _("English → Portuguese")},
        {"en-ru", "English-Русский FreeDict+WikDict dictionary (en-ru)", _("English → Russian")},
        {"en-sv", "English-Svenska FreeDict+WikDict dictionary (en-sv)", _("English → Swedish")},
        {"en-tr", "English-Türkçe FreeDict+WikDict dictionary (en-tr)", _("English → Turkish")},
        {"es-es", "reader.dict ES", _("Spanish definitions")},
        {"es-en", "español-English FreeDict+WikDict dictionary (es-en)", _("Spanish → English")},
        {"fi-fi", "reader.dict FI", _("Finnish definitions")},
        {"fi-en", "suomi-English FreeDict+WikDict dictionary (fi-en)", _("Finnish → English")},
        {"fr-fr", "reader.dict FR", _("French definitions")},
        {"fr-en", "français-English FreeDict+WikDict dictionary (fr-en)", _("French → English")},
        {"it-it", "reader.dict IT", _("Italian definitions")},
        {"it-en", "italiano-English FreeDict+WikDict dictionary (it-en)", _("Italian → English")},
        {"pl-pl", "reader.dict PL", _("Polish definitions")},
        {"pl-en", "język polski-English FreeDict+WikDict dictionary (pl-en)", _("Polish → English")},
        {"pt-pt", "reader.dict PT", _("Portuguese definitions")},
        {"pt-en", "português-English FreeDict+WikDict dictionary (pt-en)", _("Portuguese → English")},
        {"ru-ru", "reader.dict RU", _("Russian definitions")},
        {"ru-cs", "Русский-čeština FreeDict+WikDict dictionary", _("Russian → Czech")},
        {"ru-en", "Русский-English FreeDict+WikDict dictionary (ru-en)", _("Russian → English")},
        {"sv-sv", "reader.dict SV", _("Swedish definitions")},
        {"sv-en", "Svenska-English FreeDict+WikDict dictionary (sv-en)", _("Swedish → English")},
        {"tr-tr", "reader.dict TR", _("Turkish definitions")},
        {"tr-en", "Türkçe-English FreeDict+WikDict dictionary (tr-en)", _("Turkish → English")},
        {"uk-uk", "reader.dict UK", _("Ukrainian definitions")},
    };
    for (const auto &name : names) {
        if (plain == lString32("ReaderTools ") + name.code || plain == lString32(name.original)) {
            if (code) *code = name.code;
            return lString32(name.label);
        }
    }
    return raw;
}
inline bool relevantSuggestion(lString32 query, lString32 headword) {
    query.lowercase();
    headword.lowercase();
    return !query.empty() && headword.startsWith(query);
}
inline lString8 bookDictionaryKey(const lString32 &filename) {
    if (filename.empty()) return lString8();
    const lString8 bytes = UnicodeToUtf8(filename);
    const char digits[] = "0123456789abcdef";
    lString8 key("cr3.pocketbook.book.dictionary.");
    for (int i = 0; i < bytes.length(); ++i) {
        unsigned char byte = static_cast<unsigned char>(bytes[i]);
        key << digits[byte >> 4] << digits[byte & 15];
    }
    return key;
}
inline lString32 primaryLanguage(lString32 language) {
    language.lowercase();
    int sep = language.pos(U"-");
    if (sep < 0) sep = language.pos(U"_");
    if (sep >= 0) language = language.substr(0, sep);
    if (language == "eng") return lString32("en");
    if (language == "cat") return lString32("ca");
    if (language == "ces" || language == "cze") return lString32("cs");
    if (language == "dan") return lString32("da");
    if (language == "deu" || language == "ger") return lString32("de");
    if (language == "ell" || language == "gre") return lString32("el");
    if (language == "spa") return lString32("es");
    if (language == "fin") return lString32("fi");
    if (language == "fra" || language == "fre") return lString32("fr");
    if (language == "ita") return lString32("it");
    if (language == "nld" || language == "dut") return lString32("nl");
    if (language == "pol") return lString32("pl");
    if (language == "por") return lString32("pt");
    if (language == "rus") return lString32("ru");
    if (language == "swe") return lString32("sv");
    if (language == "tur") return lString32("tr");
    if (language == "ukr") return lString32("uk");
    return language;
}
inline lString32 queryLanguage(lString32 word, lString32 bookLanguage, const lString32 &from, const lString32 &to) {
    word.lowercase();
    bool latin = false, cyrillic = false, greek = false, russian = false, ukrainian = false;
    for (int i = 0; i < word.length(); ++i) {
        lChar32 ch = word[i];
        latin |= (ch >= U'a' && ch <= U'z') || ((ch >= 0x00c0 && ch <= 0x024f) && (lGetCharProps(ch) & CH_PROP_ALPHA));
        cyrillic |= ch >= 0x0400 && ch <= 0x052f;
        greek |= ((ch >= 0x0370 && ch <= 0x03ff) || (ch >= 0x1f00 && ch <= 0x1fff)) &&
                 (lGetCharProps(ch) & CH_PROP_ALPHA);
        russian |= ch == U'ы' || ch == U'э' || ch == U'ё' || ch == U'ъ';
        ukrainian |= ch == U'і' || ch == U'ї' || ch == U'є' || ch == U'ґ';
    }
    if (greek && !latin && !cyrillic) return lString32("el");
    if (greek || latin == cyrillic || (russian && ukrainian)) return lString32();
    if (russian || ukrainian) return lString32(russian ? "ru" : "uk");
    for (const lString32 &language : {primaryLanguage(bookLanguage), from, to}) {
        if (cyrillic ? (language == "ru" || language == "uk") :
            (language == "en" || language == "ca" || language == "cs" || language == "da" || language == "de" ||
             language == "es" || language == "fi" || language == "fr" || language == "it" ||
             language == "nl" || language == "pl" || language == "pt" ||
             language == "sv" || language == "tr"))
            return language;
    }
    return lString32();
}
struct DictionaryPreference {
    lString32 current, from, to, source, preferred;
    DictionaryPreference(const lString32 &book, const lString32 &ui)
        : source(primaryLanguage(book)), preferred(primaryLanguage(ui)) {}
    DictionaryPreference(const lString32 &word, const lString32 &book, const lString32 &ui, const lString32 &selected) {
        const char *code = nullptr;
        name(selected, &code);
        if (code) current = lString32(code);
        from = current.substr(0, 2);
        to = current.substr(3, 2);
        source = queryLanguage(word, book, from, to);
        preferred = primaryLanguage(ui);
    }
    int score(const lString32 &pair) const {
        if (source.empty() || pair == current || pair.substr(0, 2) != source) return 0;
        lString32 target = pair.substr(3, 2);
        if (source == to && target == from && from != to) return 10;
        if (target == to && target != source) return 8;
        if (target == preferred && target != source) return 6;
        if (target == source) return 4;
        return 2;
    }
};
inline int suggestDictionary(const DictionaryPreference &preference, char **installed, int count, int selected,
                             const std::vector<int> *eligible = nullptr) {
    if (preference.source.empty()) return -1;
    int choice = -1, best = 0;
    const int candidates = eligible ? static_cast<int>(eligible->size()) : count;
    for (int position = 0; position < candidates; ++position) {
        int i = eligible ? (*eligible)[position] : position;
        if (i == selected) continue;
        const char *code = nullptr;
        lString32 raw = Utf8ToUnicode(installed[i]);
        name(raw, &code);
        if (!code) continue;
        int score = preference.score(lString32(code));
        if (score && raw.pos(U" (StarDict)") >= 0) ++score;
        if (score > best) {
            best = score;
            choice = i;
        }
    }
    return choice;
}
struct MissLayout {
    lvRect message, suggestion, edit;
    MissLayout(lvRect body, bool hasSuggestion) {
        const int row = std::min(body.width() >= 1000 ? 62 : 52, body.height() / (hasSuggestion ? 3 : 2));
        message = lvRect(body.left, body.top, body.right, body.top + row);
        if (hasSuggestion)
            suggestion = lvRect(body.left, message.bottom, body.right, message.bottom + row);
        const int top = hasSuggestion ? suggestion.bottom : message.bottom;
        edit = lvRect(body.left, top, body.right, top + row);
    }
};
inline void missAction(LVDrawBuf &buf, CRRectSkinRef skin, const lvRect &rc, const lString32 &text, bool selected) {
    if (rc.isEmpty()) return;
    buf.FillRect(rc.left + 10, rc.top, rc.right - 10, rc.top + 1, 0xaaaaaa);
    label(buf, skin, rc, text, std::min(28, rc.height()/2), true);
    if (selected) buf.InvertRect(rc.left + 2, rc.top + 2, rc.right - 2, rc.bottom - 2);
}

}
#endif
