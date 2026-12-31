#ifndef CR_READER_BACKUP_H
#define CR_READER_BACKUP_H

#include "lvdocview.h"
#include "lvstreamutils.h"
#include <array>
#include <string>
#include <utility>

namespace readerbackup {

enum Section { History, Settings, Presets, Dictionaries, SectionCount };
using Paths = std::array<lString32, SectionCount>;

struct Summary {
    int books = 0;
    int bookmarks = 0;
    int settings = 0;
    int presets = 0;
    int dictionaries = 0;
};

constexpr char signature[] = "CR3BACKUP\x01";
constexpr size_t limits[SectionCount] = {16 * 1024 * 1024, 2 * 1024 * 1024,
                                        2 * 1024 * 1024, 1024 * 1024};
constexpr size_t maxSize = sizeof(signature) - 1 + SectionCount * 8 +
    limits[History] + limits[Settings] + limits[Presets] + limits[Dictionaries];

inline LVStreamRef view(const std::string &bytes) {
    return LVCreateMemoryStream(const_cast<char *>(bytes.data()), bytes.size(), false, LVOM_READ);
}

inline bool read(LVStreamRef stream, size_t limit, std::string &bytes) {
    if (stream.isNull() || stream->GetSize() > limit || stream->SetPos(0) != LVERR_OK)
        return false;
    bytes.resize(stream->GetSize());
    if (bytes.empty()) return true;
    lvsize_t count = 0;
    return stream->Read(&bytes[0], bytes.size(), &count) == LVERR_OK && count == bytes.size();
}

inline void appendNumber(std::string &bytes, lUInt32 value) {
    for (int shift = 24; shift >= 0; shift -= 8)
        bytes.push_back(static_cast<char>(value >> shift));
}

inline lUInt32 number(const std::string &bytes, size_t offset) {
    lUInt32 value = 0;
    for (size_t i = 0; i < 4; ++i)
        value = (value << 8) | static_cast<unsigned char>(bytes[offset + i]);
    return value;
}

class Bundle {
    std::array<std::string, SectionCount> _sections;
    Summary _summary;

    bool validate() {
        CRFileHist history;
        if (!history.loadFromStream(view(_sections[History])))
            return false;
        // The backup writer emits canonical history XML. Round-tripping also
        // rejects incomplete XML that the normal recovery reader may tolerate.
        LVStreamRef canonical = LVCreateMemoryStream();
        std::string normalized;
        if (!history.saveToStream(canonical.get()) ||
            !read(canonical, limits[History], normalized) || normalized != _sections[History])
            return false;

        Summary summary;
        auto &records = history.getRecords();
        summary.books = records.length();
        for (int i = 0; i < records.length(); ++i)
            summary.bookmarks += records[i]->getBookmarks().length();
        for (int i = Settings; i < SectionCount; ++i) {
            CRPropRef props = LVCreatePropsContainer();
            canonical = LVCreateMemoryStream();
            if (!props->loadFromStream(view(_sections[i]).get()) ||
                !props->saveToStream(canonical.get()) ||
                !read(canonical, limits[i], normalized) || normalized != _sections[i])
                return false;
            if (i == Settings) {
                if (!props->getCount()) return false;
                summary.settings = props->getCount();
            } else if (i == Presets) {
                auto named = props->getSubProps("preset.");
                for (int k = 0; k < named->getCount(); ++k)
                    if (lString8(named->getName(k)).endsWith(".name")) ++summary.presets;
            } else {
                while (!props->getStringDef(lString8::itoa(summary.dictionaries).c_str()).empty())
                    ++summary.dictionaries;
            }
        }
        _summary = summary;
        return true;
    }

public:
    const Summary &summary() const { return _summary; }
    bool readHistory(CRFileHist &history) const {
        return _summary.settings && history.loadFromStream(view(_sections[History]));
    }

    bool capture(const Paths &paths) {
        Bundle candidate;
        if (!read(LVOpenFileStream(paths[History].c_str(), LVOM_READ),
                  limits[History], candidate._sections[History]))
            return false;
        for (int i = Settings; i < SectionCount; ++i) {
            CRPropRef props = LVCreatePropsContainer();
            LVStreamRef source = LVOpenFileStream(paths[i].c_str(), LVOM_READ);
            if (source.isNull()) {
                if (i == Settings || LVFileExists(paths[i])) return false;
            } else if (source->GetSize() > limits[i] || !props->loadFromStream(source.get())) {
                return false;
            }
            LVStreamRef canonical = LVCreateMemoryStream();
            if (!props->saveToStream(canonical.get()) ||
                !read(canonical, limits[i], candidate._sections[i]))
                return false;
        }
        if (!candidate.validate()) return false;
        *this = std::move(candidate);
        return true;
    }

    bool load(const lString32 &path) {
        std::string bytes;
        if (!read(LVOpenFileStream(path.c_str(), LVOM_READ), maxSize, bytes) ||
            bytes.compare(0, sizeof(signature) - 1, signature) != 0)
            return false;

        size_t offset = sizeof(signature) - 1;
        Bundle candidate;
        for (int i = 0; i < SectionCount; ++i) {
            if (bytes.size() - offset < 8) return false;
            const size_t size = number(bytes, offset);
            const lUInt32 checksum = number(bytes, offset + 4);
            offset += 8;
            if (size > limits[i] || size > bytes.size() - offset ||
                lStr_crc32(0, bytes.data() + offset, size) != checksum)
                return false;
            candidate._sections[i].assign(bytes, offset, size);
            offset += size;
        }
        if (offset != bytes.size() || !candidate.validate()) return false;
        *this = std::move(candidate);
        return true;
    }

    bool save(const lString32 &path) const {
        if (!_summary.settings) return false;
        std::string bytes(signature);
        for (const auto &section : _sections) {
            appendNumber(bytes, section.size());
            appendNumber(bytes, lStr_crc32(0, section.data(), section.size()));
            bytes += section;
        }
        return LVWriteFileAtomic(path, view(bytes), false);
    }

    // Only apply from the startup journal, before any reader state is loaded.
    // Once a file matches, retries skip it so its original .bak is preserved.
    bool apply(const Paths &paths) const {
        if (!_summary.settings) return false;
        for (int i = 0; i < SectionCount; ++i) {
            std::string current;
            if (read(LVOpenFileStream(paths[i].c_str(), LVOM_READ), limits[i], current) &&
                current == _sections[i])
                continue;
            if (!LVWriteFileAtomic(paths[i], view(_sections[i]), true))
                return false;
        }
        return true;
    }
};

enum class RestoreResult { None, Restored, Invalid, WriteFailed };
inline RestoreResult restorePending(const lString32 &journal, const Paths &paths) {
    if (!LVFileExists(journal)) return RestoreResult::None;
    Bundle backup;
    if (!backup.load(journal)) return RestoreResult::Invalid;
    if (!backup.apply(paths) || !LVDeleteFile(journal))
        return RestoreResult::WriteFailed;
    return RestoreResult::Restored;
}

}

#endif
