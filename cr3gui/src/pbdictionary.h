#ifndef PB_DICTIONARY_H_INCLUDED
#define PB_DICTIONARY_H_INCLUDED
#include "lvstring.h"
#include "lvutf8.h"
#include "lvxmlutils.h"
#include <cstring>
#include <regex.h>
#include <set>
#include <string>
#include <vector>

namespace PbDictionary {
inline void appendArticleText(std::string &out, char c) {
    switch (c) {
    case '&': out += "&amp;"; break;
    case '<': out += "&lt;"; break;
    case '>': out += "&gt;"; break;
    default:
        if (static_cast<unsigned char>(c) >= 32 || c == '\t') out += c;
        break;
    }
}

inline std::string nativeArticleBody(const std::string &text) {
    const size_t start = text.find_first_not_of(" \t\r\n");
    if (start == std::string::npos) return {};
    // SDIC packs can contain authored HTML instead of InkView style markers.
    const char firstTagChar = text[start + 1];
    if (text[start] == '<' && ((firstTagChar >= 'a' && firstTagChar <= 'z') || (firstTagChar >= 'A' && firstTagChar <= 'Z'))
            && text.find('>', start + 1) != std::string::npos)
        return text;

    std::string out = "<p>";
    const char *closeStyle = "";
    const size_t end = text.find_last_not_of(" \t\r\n") + 1;
    bool lineStart = true;
    for (size_t i = start; i < end; ++i) {
        const char c = text[i];
        if (lineStart && !*closeStyle && (c == '[' || c == '/')) {
            const size_t close = text.find_first_of(c == '[' ? "]\r\n\1\2\3" : "/\r\n\1\2\3", i + 1);
            if (close != std::string::npos && text[close] == (c == '[' ? ']' : '/') && close > i + 1 && close - i <= 96
                    && (c == '[' || close + 1 == end || strchr(" ,;\t\r\n", text[close + 1]))) {
                out += "<i>";
                for (; i <= close; ++i) appendArticleText(out, text[i]);
                out += "</i>";
                --i;
                lineStart = false;
                continue;
            }
        }
        if (c >= 1 && c <= 3) {
            out += closeStyle;
            closeStyle = "";
            if (c == 2) { out += "<i>"; closeStyle = "</i>"; }
            if (c == 3) { out += "<b>"; closeStyle = "</b>"; }
        } else if (c == '\n' || c == '\r') {
            if (c == '\r' && text[i + 1] == '\n') ++i;
            out += "<br/>";
            lineStart = true;
        } else {
            appendArticleText(out, c);
            if (c != ' ' && c != '\t') lineStart = false;
        }
    }
    out += closeStyle;
    out += "</p>";
    return out;
}

inline void appendHeadword(std::string &html, const char *word) {
    html += "<h2 class=\"dict-headword\"><b>";
    for (const char *c = word ? word : ""; *c; ++c) appendArticleText(html, *c);
    html += "</b></h2>";
}

inline lString8 articleHtml(const char *word, const char *translation, bool formattedHtml) {
    std::string html = "<html><body>";
    appendHeadword(html, word);
    if (translation) html += formattedHtml ? translation : nativeArticleBody(translation);
    html += "</body></html>";
    return lString8(html.c_str());
}

inline void appendDictionaryArticle(std::string &html, const char *query, const char *word,
                                    const char *translation, const char *source, bool formattedHtml) {
    html += "<p style=\"text-align: right; font-size: 80%; margin: 0.3em 0;\"><b>";
    for (const char *c = source; *c; ++c) appendArticleText(html, *c);
    html += "</b></p>";
    if (strcmp(query, word)) {
        html += "<p><b>";
        for (const char *c = word; *c; ++c) appendArticleText(html, *c);
        html += "</b></p>";
    }
    html += formattedHtml ? translation : nativeArticleBody(translation);
}

// Suggestion rows are plain text, regardless of the dictionary's storage format.
inline lString32 preview(const char *translation) {
    const size_t limit = 32768;
    std::string input(translation ? translation : "", translation ? strnlen(translation, limit) : 0);
    std::string text;
    for (size_t i = 0; i < input.size(); ++i) {
        char c = input[i];
        if (c == 1 || c == 2 || c == 3) continue; // legacy PocketBook style markers
        if (c == '<' && i + 1 < input.size()) {
            size_t start = i + 1;
            if (input[start] == '/') ++start;
            bool tag = start < input.size() && ((input[start] >= 'a' && input[start] <= 'z') ||
                (input[start] >= 'A' && input[start] <= 'Z') || input[start] == '!' || input[start] == '?');
            if (tag) {
                char quote = 0; size_t end = start;
                for (; end < input.size(); ++end) {
                    char next = input[end];
                    if (quote) { if (next == quote) quote = 0; }
                    else if (next == '\'' || next == '"') quote = next;
                    else if (next == '>') break;
                }
                if (end < input.size()) { text += ' '; i = end; continue; }
            }
        }
        text += c;
    }
    lString32 value = Utf8ToUnicode(text.c_str());
    PreProcessXmlString(value, 0);
    value.trim();
    return value.substr(0, 256);
}
// Deferred UI updates outlive native lookup buffers and suggestion menu rows.
class ArticleSnapshot {
    lString8 _word, _translation;
    bool _present = false;
public:
    ArticleSnapshot() {}
    ArticleSnapshot(const char *word, const char *translation) { set(word, translation); }
    void set(const char *word, const char *translation) {
        lString8 nextWord(word ? word : ""), nextTranslation(translation ? translation : "");
        _word = nextWord; _translation = nextTranslation; _present = word != NULL;
    }
    void clear() { _present = false; _word.clear(); _translation.clear(); }
    bool present() const { return _present; }
    const char *word() const { return _word.c_str(); }
    const char *translation() const { return _translation.c_str(); }
};
// While the list is open, the backend cursor stays on the last displayed entry.
// Move from there instead of looking up a boundary word that may have duplicates.
class EntryPages {
    using Step = int (*)(char **, char **);
    Step next, previous;
    std::vector<ArticleSnapshot> page;
    bool earlier = false, later = false;

    static ArticleSnapshot step(Step move) {
        char *word = nullptr, *translation = nullptr;
        if (move(&word, &translation) && word && *word)
            return ArticleSnapshot(word, translation);
        return ArticleSnapshot();
    }
    static bool hasNeighbor(Step away, Step back) {
        if (!step(away).present())
            return false;
        step(back);
        return true;
    }
public:
    EntryPages(Step next, Step previous) : next(next), previous(previous) {}
    const std::vector<ArticleSnapshot> &entries() const { return page; }
    bool hasPreviousPage() const { return earlier; }
    bool hasNextPage() const { return later; }

    void start(const ArticleSnapshot &first, int count, bool positioned) {
        page.assign(1, first);
        earlier = later = false;
        if (!positioned)
            return;
        earlier = hasNeighbor(previous, next);
        while (static_cast<int>(page.size()) < count) {
            ArticleSnapshot entry = step(next);
            if (!entry.present())
                return;
            page.push_back(entry);
        }
        later = hasNeighbor(next, previous);
    }
    bool nextPage(int count) {
        if (!later)
            return false;
        ArticleSnapshot first = step(next);
        if (!first.present()) {
            later = false;
            return false;
        }
        start(first, count, true);
        return true;
    }
    bool previousPage(int count) {
        if (!earlier)
            return false;
        for (size_t i = 1; i < page.size(); ++i)
            if (!step(previous).present())
                return false;
        std::vector<ArticleSnapshot> preceding;
        while (static_cast<int>(preceding.size()) < count) {
            ArticleSnapshot entry = step(previous);
            if (!entry.present())
                break;
            preceding.push_back(entry);
        }
        earlier = false;
        if (preceding.empty())
            return false;
        if (static_cast<int>(preceding.size()) == count)
            earlier = hasNeighbor(previous, next);
        later = true;
        // Return the cursor to the last row of the previous page.
        for (size_t i = 1; i < preceding.size(); ++i)
            step(next);
        page.assign(preceding.rbegin(), preceding.rend());
        return true;
    }
};
class RedirectPatterns {
    regex_t patterns[2];
    bool valid[2];
public:
    RedirectPatterns() {
        const char *rules[] = {
            "^[\n\t ]+\\([^\\)]+\\)[\t ]+(to|of|see|from)[\t ]+([a-z]+)[\\. \t\n]+$",
            "^[\n\t ]+\\([^\\)]+\\)[\t ]+([a-z\\.]+[ ])?(to|of|see|from)[\t ]+([a-z]+)[\\. \n\t]+$"
        };
        for (int i = 0; i < 2; ++i) valid[i] = regcomp(&patterns[i], rules[i], REG_ICASE | REG_EXTENDED) == 0;
    }
    ~RedirectPatterns() {
        for (int i = 0; i < 2; ++i) if (valid[i]) regfree(&patterns[i]);
    }
    lString32 find(const char *translation) const {
        if (!translation) return lString32();
        size_t length = strlen(translation);
        for (int i = 0; i < 2; ++i) {
            regmatch_t matches[5];
            if (!valid[i] || regexec(&patterns[i], translation, 5, matches, 0)) continue;
            int capture = i == 0 ? 2 : 3;
            regoff_t first = matches[capture].rm_so, last = matches[capture].rm_eo;
            if (first >= 0 && last > first && static_cast<size_t>(last) <= length)
                return Utf8ToUnicode(lString8(translation + first, last - first));
        }
        return lString32();
    }
private:
    RedirectPatterns(const RedirectPatterns &);
    RedirectPatterns &operator=(const RedirectPatterns &);
};
inline lString32 redirectFor(const char *translation) {
    static RedirectPatterns patterns;
    return patterns.find(translation);
}

class RedirectChain {
    std::set<std::string> visited;
    static std::string key(lString32 word) {
        word.lowercase();
        return UnicodeToUtf8(word).c_str();
    }
public:
    bool canFollow(const lString32 &word) const {
        return !word.empty() && visited.size() < 16 && !visited.count(key(word));
    }
    void add(const lString32 &word) { visited.insert(key(word)); }
};
}
#endif
