#ifndef CR3_READING_PRESETS_H
#define CR3_READING_PRESETS_H

#include "lvdocview.h"
#include "lvstreamutils.h"
#include <algorithm>
#include <vector>
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>

namespace readingpresets {

constexpr const char *appearanceKeys[] = {
    PROP_FONT_FACE, PROP_FONT_BASE_WEIGHT, PROP_FONT_WEIGHT_EMBOLDEN, PROP_FONT_SIZE,
    PROP_INTERLINE_SPACE, PROP_PAGE_MARGIN_TOP, PROP_PAGE_MARGIN_BOTTOM,
    PROP_PAGE_MARGIN_LEFT, PROP_PAGE_MARGIN_RIGHT
};

inline void copyAppearance(CRPropRef source, CRPropRef destination) {
    for (const char *key : appearanceKeys)
        if (source->hasProperty(key)) destination->setString(key, source->getStringDef(key));
}

inline CRPropRef appearance(CRPropRef source) {
    CRPropRef result = LVCreatePropsContainer();
    copyAppearance(source, result);
    return result;
}

inline void replaceAppearance(CRPropRef source, CRPropRef destination) {
    CRPropRef updated = destination - appearance(destination);
    copyAppearance(source, updated);
    destination->set(updated);
}

inline void removeMissingAppearance(CRPropRef source, CRPropRef destination) {
    CRPropRef removed = appearance(destination) - source;
    if (removed->getCount()) destination->set(destination - removed);
}

inline lString8 keyForText(const lString32 &text) {
    const lString8 bytes = UnicodeToUtf8(text);
    const char digits[] = "0123456789abcdef";
    lString8 key;
    for (int i = 0; i < bytes.length(); ++i) {
        const unsigned char byte = bytes[i];
        key << digits[byte >> 4] << digits[byte & 15];
    }
    return key;
}

inline lString32 bookSettingsPath(const lString32 &filename) {
    const int fb2 = filename.pos(U".fb2");
    const lString32 base = fb2 < 0 ? LVExtractPath(filename) + LVExtractFilenameWithoutExtension(filename)
                                  : filename.substr(0, fb2);
    return base + U"_cr3.ini";
}

struct Context {
    enum class LegacyScope { Defaults, Format, Book };
    lString8 book, format;
    lString32 formatName;
    LegacyScope legacy = LegacyScope::Defaults;
};

inline lString8 effectiveScope(CRPropRef store, const Context &context) {
    if (!context.book.empty() && store->getSubProps(context.book.c_str())->getCount()) return context.book;
    if (context.legacy == Context::LegacyScope::Book) return lString8();
    if (!context.format.empty() && store->getSubProps(context.format.c_str())->getCount()) return context.format;
    if (context.legacy == Context::LegacyScope::Format) return lString8();
    return store->getSubProps("defaults.")->getCount() ? lString8("defaults.") : lString8();
}

constexpr int maxFileSize = 2 * 1024 * 1024;

inline CRPropRef load(const lString32 &path) {
    CRPropRef store = LVCreatePropsContainer();
    LVStreamRef stream = LVOpenFileStream(path.c_str(), LVOM_READ);
    if (stream.isNull())
        return LVFileExists(path) ? CRPropRef() : store;
    if (stream->GetSize() > maxFileSize || !store->loadFromStream(stream.get()))
        return CRPropRef();
    return store;
}

inline bool save(const lString32 &path, CRPropRef changes, const lString8 &replaceScope = lString8()) {
    if (!changes->getCount()) return true;
    const lString32 directory = LVExtractPath(path);
    if (!LVDirectoryExists(directory) && !LVCreateDirectory(directory) && !LVDirectoryExists(directory))
        return false;
    // Merge into the latest file while locked so another reader instance can save an unrelated preset.
    const int fd = open(UnicodeToUtf8(directory).c_str(), O_RDONLY | O_DIRECTORY);
    if (fd < 0) return false;
    bool saved = false;
    if (flock(fd, LOCK_EX) == 0) {
        CRPropRef store = load(path);
        if (!store.isNull()) {
            if (!replaceScope.empty()) store->getSubProps(replaceScope.c_str())->clear();
            for (int i = 0; i < changes->getCount(); ++i)
                store->setString(changes->getName(i), changes->getValue(i));
            LVStreamRef stream = LVCreateMemoryStream(nullptr, 0, false, LVOM_WRITE);
            saved = store->saveToStream(stream.get()) && stream->GetSize() <= maxFileSize &&
                LVWriteFileAtomic(path, stream, false);
        }
    }
    close(fd);
    return saved;
}

struct Edit {
    lString32 path;
    Context context;
    CRPropRef changes = LVCreatePropsContainer();
    lString8 destination;
    lString32 selectedName;

    Edit(const lString32 &file, const Context &scope) : path(file), context(scope) {}

    static lString8 presetKey(const lString32 &name) { return lString8("preset.") + keyForText(name) + "."; }

    bool savePreset(lString32 name, CRPropRef staged) {
        name.trim();
        if (name.empty() || name.length() > 40) return false;
        for (int i = 0; i < name.length(); ++i)
            if (name[i] < 32) return false;
        auto prefix = changes->getSubProps(presetKey(name).c_str());
        prefix->setString("name", name);
        copyAppearance(staged, prefix);
        return true;
    }

    CRPropRef presets() const {
        CRPropRef store = load(path);
        if (store.isNull()) store = LVCreatePropsContainer();
        for (int i = 0; i < changes->getCount(); ++i)
            store->setString(changes->getName(i), changes->getValue(i));
        return store;
    }

    static std::vector<lString32> names(CRPropRef store) {
        std::vector<lString32> result;
        auto presets = store->getSubProps("preset.");
        for (int i = 0; i < presets->getCount(); ++i)
            if (lString8(presets->getName(i)).endsWith(".name"))
                result.push_back(presets->getValue(i));
        std::sort(result.begin(), result.end(), [](const lString32 &left, const lString32 &right) {
            return left.compare(right) < 0;
        });
        return result;
    }

    bool commit(CRPropRef staged) {
        if (!destination.empty()) copyAppearance(staged, changes->getSubProps(destination.c_str()));
        return save(path, changes, destination);
    }
};

} // namespace readingpresets

#endif
