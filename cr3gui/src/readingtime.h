#ifndef CR3_READING_TIME_H
#define CR3_READING_TIME_H

#include "readingstate.h"
#include <algorithm>
#include <chrono>
#include <ctime>
#include <limits>

namespace readingtime {

using Millis = lInt64;
constexpr Millis idleLimit = 5 * 60 * 1000;
constexpr int checkpointInterval = 2 * 60 * 1000;

struct Instant {
    Millis monotonic;
    Millis wall;
};

inline Instant now()
{
    using namespace std::chrono;
    return {duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count(),
            duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count()};
}

struct Totals {
    Millis today = 0;
    Millis week = 0;
    Millis book = 0;
};

class Tracker {
    lString8 _book;
    Instant _previous{};
    Millis _idleAt = 0;
    bool _eligible = false;
    CRPropRef _pending = LVCreatePropsContainer();

    static constexpr lvsize_t maxFileSize = 2 * 1024 * 1024;

    static lString8 dayKey(std::tm &date)
    {
        char day[24] = {};
        return std::strftime(day, sizeof(day), "day.%Y-%m-%d", &date) ? lString8(day) : lString8();
    }

    static Millis count(CRPropRef props, const char *key)
    {
        Millis value = 0;
        return props->getStringDef(key).atoi(value) && value >= 0 ? value : 0;
    }

    static Millis add(Millis first, Millis second)
    {
        return first + std::min(second, std::numeric_limits<Millis>::max() - first);
    }

    static void credit(CRPropRef props, const char *key, Millis elapsed)
    {
        if (elapsed > 0)
            props->setString(key, lString32::itoa(add(count(props, key), elapsed)));
    }

    void accrue(Millis wall, Millis elapsed)
    {
        credit(_pending, _book.c_str(), elapsed);
        while (elapsed > 0) {
            const auto time = static_cast<std::time_t>(wall / 1000);
            std::tm date{};
            if (!localtime_r(&time, &date))
                return;
            const auto key = dayKey(date);
            if (key.empty())
                return;
            ++date.tm_mday;
            date.tm_hour = date.tm_min = date.tm_sec = 0;
            date.tm_isdst = -1;
            const auto midnight = std::mktime(&date);
            const Millis untilMidnight = midnight == static_cast<std::time_t>(-1)
                ? elapsed : static_cast<Millis>(midnight) * 1000 - wall;
            const Millis portion = untilMidnight > 0 ? std::min(elapsed, untilMidnight) : elapsed;
            credit(_pending, key.c_str(), portion);
            wall += portion;
            elapsed -= portion;
        }
    }

    static CRPropRef load(const lString32 &file)
    {
        CRPropRef data = LVCreatePropsContainer();
        if (file.empty())
            return data;
        auto stream = LVOpenFileStream(file.c_str(), LVOM_READ);
        if (stream.isNull())
            return LVFileExists(file) ? CRPropRef() : data;
        if (stream->GetSize() > maxFileSize || !data->loadFromStream(stream.get()) ||
                data->getIntDef("version", 0) != 1)
            return CRPropRef();
        return data;
    }

    Millis total(CRPropRef saved, const lString8 &key) const
    {
        return add(count(saved, key.c_str()), count(_pending, key.c_str()));
    }

public:
    bool hasBook() const { return !_book.empty(); }

    // Only the previously visible interval is credited, and only up to the
    // inactivity deadline. A new input after that deadline starts a new interval.
    void observe(Instant current, bool visible, bool input = false)
    {
        if (_eligible) {
            const Millis elapsed = std::min(current.monotonic, _idleAt) - _previous.monotonic;
            if (elapsed > 0)
                accrue(_previous.wall, elapsed);
        }
        visible = visible && hasBook();
        if (visible && (!_eligible || input))
            _idleAt = current.monotonic + idleLimit;
        _eligible = visible;
        _previous = current;
    }

    void openBook(const lString8 &key, Instant current)
    {
        observe(current, false);
        _book = key.empty() ? lString8() : lString8("book.") + key;
    }

    bool counting(Instant current) const { return _eligible && current.monotonic < _idleAt; }

    bool save(const lString32 &file)
    {
        if (_pending->getCount() == 0)
            return true;
        if (file.empty())
            return false;
        CRStateDirectoryLock lock(file);
        if (!lock.acquired())
            return false;
        auto data = load(file);
        if (data.isNull())
            return false;
        data->setInt("version", 1);
        for (int i = 0; i < _pending->getCount(); ++i) {
            const char *key = _pending->getName(i);
            credit(data, key, count(_pending, key));
        }
        auto stream = LVCreateMemoryStream(nullptr, 0, false, LVOM_WRITE);
        if (!data->saveToStream(stream.get()) || stream->GetSize() > maxFileSize)
            return false;
        if (!LVWriteFileAtomic(file, stream, false)) {
            // If rename succeeded before directory sync failed, a retry must
            // not add the same elapsed time again.
            auto installed = load(file);
            if (installed.isNull())
                return false;
            for (int i = 0; i < _pending->getCount(); ++i) {
                const char *key = _pending->getName(i);
                if (count(installed, key) != count(data, key))
                    return false;
            }
        }
        _pending->clear();
        return true;
    }

    bool summary(const lString32 &file, Instant current, Totals &result) const
    {
        auto saved = load(file);
        if (saved.isNull())
            return false;
        Totals totals;
        if (hasBook())
            totals.book = total(saved, _book);
        const auto time = static_cast<std::time_t>(current.wall / 1000);
        std::tm date{};
        if (!localtime_r(&time, &date))
            return false;
        totals.today = total(saved, dayKey(date));
        totals.week = totals.today;
        // Calendar dates (including today), even across a 23- or 25-hour day.
        date.tm_hour = 12;
        date.tm_min = date.tm_sec = 0;
        for (int i = 1; i < 7; ++i) {
            --date.tm_mday;
            date.tm_isdst = -1;
            if (std::mktime(&date) == static_cast<std::time_t>(-1))
                return false;
            totals.week = add(totals.week, total(saved, dayKey(date)));
        }
        result = totals;
        return true;
    }
};

} // namespace readingtime
#endif
