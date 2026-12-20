#ifndef CR3_DICTIONARY_SOURCES_H
#define CR3_DICTIONARY_SOURCES_H

#include "props.h"
#include "lvstreamutils.h"
#include <algorithm>
#include <vector>

class DictionarySources {
    struct Source {
        lString32 id;
        bool enabled;
        int index;
    };
    std::vector<Source> sources;

    std::vector<Source>::iterator find(int index) {
        return std::find_if(sources.begin(), sources.end(),
                            [index](const Source &source) { return source.index == index; });
    }

    static lString8 key(int position) { return lString8::itoa(position); }

public:
    void load(const lString32 &path) {
        sources.clear();
        LVStreamRef stream = LVOpenFileStream(path.c_str(), LVOM_READ);
        if (stream.isNull() || stream->GetSize() > 1024 * 1024) return;
        CRPropRef props = LVCreatePropsContainer();
        if (!props->loadFromStream(stream.get())) return;
        for (int i = 0; i < props->getCount(); ++i) {
            const lString8 slot = key(i);
            lString32 id = props->getStringDef(slot.c_str());
            if (id.empty()) break;
            if (std::none_of(sources.begin(), sources.end(),
                             [&id](const Source &source) { return source.id == id; }))
                sources.push_back({id, props->getBoolDef((slot + ".enabled").c_str(), true), -1});
        }
    }

    bool save(const lString32 &path) const {
        CRPropRef props = LVCreatePropsContainer();
        for (size_t i = 0; i < sources.size(); ++i) {
            const lString8 slot = key(i);
            props->setString(slot.c_str(), sources[i].id);
            props->setBool((slot + ".enabled").c_str(), sources[i].enabled);
        }
        LVStreamRef stream = LVCreateMemoryStream(nullptr, 0, false, LVOM_WRITE);
        return props->saveToStream(stream.get()) && LVWriteFileAtomic(path, stream, false);
    }

    void refresh(const std::vector<lString32> &installed) {
        // Keep absent sources in place so uninstalling a dictionary preserves its preferences.
        for (auto &source : sources) source.index = -1;
        for (size_t i = 0; i < installed.size(); ++i) {
            auto source = std::find_if(sources.begin(), sources.end(),
                [&](const Source &entry) { return entry.id == installed[i]; });
            if (source == sources.end()) sources.push_back({installed[i], true, static_cast<int>(i)});
            else source->index = i;
        }
    }

    bool enabled(int index) const {
        return index >= 0 && std::any_of(sources.begin(), sources.end(),
            [index](const Source &source) { return source.index == index && source.enabled; });
    }

    std::vector<int> order(bool enabledOnly, int preferred = -1) const {
        std::vector<int> result;
        if (enabledOnly && enabled(preferred)) result.push_back(preferred);
        for (const auto &source : sources)
            if (source.index >= 0 && (!enabledOnly || (source.enabled && source.index != preferred)))
                result.push_back(source.index);
        return result;
    }

    void toggle(int index) {
        auto source = find(index);
        if (source != sources.end()) source->enabled = !source->enabled;
    }

    void swap(int index, int other) {
        auto first = find(index), second = find(other);
        if (first != sources.end() && second != sources.end()) std::iter_swap(first, second);
    }
};

#endif
