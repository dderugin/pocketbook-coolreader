#ifndef CR3_FRONTLIGHT_PRESETS_H
#define CR3_FRONTLIGHT_PRESETS_H

#include "readingpresets.h"

namespace frontlightpresets {

inline bool validLevel(int level) { return level >= 0 && level <= 100; }

struct Levels {
    int brightness = -1;
    int warmth = -1;
};

struct Preset {
    lString32 name;
    Levels levels;
};

inline bool save(const lString32 &file, lString32 name, const Levels &levels)
{
    name.trim();
    if (file.empty() || name.empty() || name.length() > 40 || !validLevel(levels.brightness) ||
            (levels.warmth != -1 && !validLevel(levels.warmth)))
        return false;
    for (int i = 0; i < name.length(); ++i)
        if (name[i] < 32)
            return false;

    auto changes = LVCreatePropsContainer();
    auto entry = changes->getSubProps(readingpresets::Edit::presetKey(name).c_str());
    entry->setString("name", name);
    entry->setInt("brightness", levels.brightness);
    entry->setInt("warmth", levels.warmth);
    return readingpresets::save(file, changes);
}

inline bool load(const lString32 &file, std::vector<Preset> &presets)
{
    auto store = readingpresets::load(file);
    if (store.isNull())
        return false;
    presets.clear();
    for (const auto &name : readingpresets::Edit::names(store)) {
        auto entry = store->getSubProps(readingpresets::Edit::presetKey(name).c_str());
        const int brightness = entry->getIntDef("brightness", -1);
        const int warmth = entry->getIntDef("warmth", -1);
        if (!name.empty() && validLevel(brightness))
            presets.push_back({name, {brightness, validLevel(warmth) ? warmth : -1}});
    }
    return true;
}

} // namespace frontlightpresets
#endif
