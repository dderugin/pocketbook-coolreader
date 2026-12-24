#ifndef CR_READING_STATE_H
#define CR_READING_STATE_H

#include "lvdocview.h"
#include "lvstreamutils.h"
#ifndef _WIN32
#include "historymerge.h"
#include <cerrno>
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#ifdef POCKETBOOK_FW6
#include "progressimport.h"
#endif
#endif

#ifndef _WIN32
class CRStateDirectoryLock {
    int _fd = -1;
public:
    explicit CRStateDirectoryLock(const lString32 &path) {
        lString32 directory = LVExtractPath(path);
        if (directory.empty())
            directory = U".";
        if (!LVDirectoryExists(directory) && !LVCreateDirectory(directory) && !LVDirectoryExists(directory))
            return;
        // The directory keeps the same inode when a state file is replaced.
        int fd = open(UnicodeToUtf8(directory).c_str(), O_RDONLY | O_DIRECTORY);
        if (fd < 0)
            return;
        int status;
        do {
            status = flock(fd, LOCK_EX);
        } while (status < 0 && errno == EINTR);
        if (status == 0)
            _fd = fd;
        else
            close(fd);
    }
    CRStateDirectoryLock(const CRStateDirectoryLock &) = delete;
    CRStateDirectoryLock &operator=(const CRStateDirectoryLock &) = delete;
    ~CRStateDirectoryLock() { if (_fd >= 0) close(_fd); }
    bool acquired() const { return _fd >= 0; }
};
#endif

// Durable reader state is independent of the disposable document/image caches.
// Failed writes retain the last successful snapshot and remain retryable.
class CRReadingStateWriter {
    CRPropRef _savedSettings;
    lString32 _savedSettingsFile, _recoveredSettingsFile;
#ifndef _WIN32
    CRFileHist _historyBaseline;
    lString32 _historyPath;

    void rememberHistory(const lString32 &path, CRFileHist &local) {
        LVPtrVector<CRFileHistRecord> records(local.getRecords());
        _historyBaseline.getRecords().swap(records);
        _historyPath = path;
    }
#else
    lString32 _recoveredHistoryFile;
#endif

    static bool readHistory(const lString32 &path, CRFileHist &history) {
        LVStreamRef stream = LVOpenFileStream(path.c_str(), LVOM_READ);
        CRFileHist parsed;
        if (stream.isNull() || !parsed.loadFromStream(stream))
            return false;
        history.getRecords().swap(parsed.getRecords());
        return true;
    }
public:
    static void syncFontSettings(LVDocView &view, CRPropRef props) {
        CRPropRef current = view.propsGetCurrent();
        const char *keys[] = {PROP_FONT_FACE, PROP_FONT_BASE_WEIGHT, PROP_FONT_WEIGHT_EMBOLDEN};
        for (const char *key : keys)
            if (current->hasProperty(key)) props->setString(key, current->getStringDef(key));
        props->setInt(PROP_FONT_SIZE, view.getRequestedFontSize());
    }
    bool loadSettings(lString32 path, CRPropRef destination) {
        for (int backup = 0; backup <= 1; ++backup) {
            lString32 file = backup ? path + ".bak" : path;
            LVStreamRef stream = LVOpenFileStream(file.c_str(), LVOM_READ);
            CRPropRef loaded = LVCreatePropsContainer();
            if (!stream.isNull() && stream->GetSize() <= 2 * 1024 * 1024 &&
                loaded->loadFromStream(stream.get()) && loaded->getCount()) {
                for (int i = 0; i < loaded->getCount(); ++i)
                    destination->setString(loaded->getName(i), loaded->getValue(i));
                _recoveredSettingsFile = backup ? path : lString32::empty_str;
                return true;
            }
        }
        return false;
    }
    bool loadHistory(LVDocView &view, lString32 path) {
        for (int backup = 0; backup <= 1; ++backup) {
            if (readHistory(backup ? path + U".bak" : path, *view.getHistory())) {
#ifndef _WIN32
                rememberHistory(path, *view.getHistory());
#else
                _recoveredHistoryFile = backup ? path : lString32::empty_str;
#endif
                return true;
            }
        }
#ifndef _WIN32
        _historyBaseline.clear();
        _historyPath = path;
#endif
        return false;
    }
    bool saveSettings(LVDocView &view, CRPropRef props, lString32 path) {
        if (path.empty()) return false;
        syncFontSettings(view, props);
        return saveSettings(props, path);
    }
    bool saveSettings(CRPropRef props, lString32 path) {
        if (path.empty()) return false;
        if (!_savedSettings.isNull() && path == _savedSettingsFile && LVFileExists(path) &&
            (_savedSettings ^ props)->getCount() == 0 && (props ^ _savedSettings)->getCount() == 0)
            return true;
        LVStreamRef data = LVCreateMemoryStream();
        bool saved = props->saveToStream(data.get()) &&
            LVWriteFileAtomic(path, data, _recoveredSettingsFile != path);
        if (saved) {
            _savedSettings = LVClonePropsContainer(props);
            _savedSettingsFile = path;
            _recoveredSettingsFile.clear();
        }
        return saved;
    }
    bool saveHistory(LVDocView &view, lString32 path) {
        if (path.empty() || !view.isDocumentOpened()) return false;
        view.savePosition();
#ifndef _WIN32
        CRStateDirectoryLock lock(path);
        if (!lock.acquired())
            return false;

        CRFileHist noBaseline;
        CRFileHist &before = path == _historyPath ? _historyBaseline : noBaseline;
        CRFileHist &local = *view.getHistory();
        CRFileHist latest;
        const bool validPrimary = readHistory(path, latest);
        if (!validPrimary && !readHistory(path + U".bak", latest)) {
            LVPtrVector<CRFileHistRecord> recovered(before.getRecords());
            latest.getRecords().swap(recovered);
        }

        bool changed = false;
        if (!historymerge::merge(before, local, latest, changed))
            return false;
        if (changed || !validPrimary) {
            LVStreamRef data = LVCreateMemoryStream();
            if (!latest.saveToStream(data.get()) || !LVWriteFileAtomic(path, data, validPrimary))
                return false;
        }
        // Keep the baseline as seen by this view. Remote edits may not be
        // visible here, and replacing live records could invalidate open menus.
        rememberHistory(path, local);
        return true;
#else
        LVStreamRef data = LVCreateMemoryStream();
        bool saved = view.getHistory()->saveToStream(data.get()) &&
            LVWriteFileAtomic(path, data, _recoveredHistoryFile != path);
        if (saved) _recoveredHistoryFile.clear();
        return saved;
#endif
    }

#if defined(POCKETBOOK_FW6) && !defined(_WIN32)
    bool reviewProgressImport(const lString32 &path, progressimport::Plan &plan) {
        CRStateDirectoryLock lock(path);
        CRFileHist latest;
        if (!lock.acquired() || (!readHistory(path, latest) && !readHistory(path + U".bak", latest)))
            return false;
        plan.review(latest);
        return true;
    }

    progressimport::Result importProgress(LVDocView &view, const lString32 &path,
                                          progressimport::Plan &plan) {
        using progressimport::Result;
        auto *active = view.getCurrentFileHistRecord();
        CRFileHist latest;
        bool move = false;
        {
            CRStateDirectoryLock lock(path);
            if (!lock.acquired())
                return Result::Failed;
            const bool primary = readHistory(path, latest);
            if (!primary && !readHistory(path + U".bak", latest))
                return Result::Failed;

            const auto findActive = [&]() {
                return active ? latest.getRecord(active->getFilePathName(), active->getFileSize(),
                                                 active->getFingerprint()) : nullptr;
            };
            auto *before = findActive();
            const auto beforePosition = before ? before->getLastPos()->getStartPos() : lString32();
            const auto result = plan.apply(latest);
            if (result != Result::Applied)
                return result;

            auto *after = findActive();
            move = after && beforePosition != after->getLastPos()->getStartPos();
            if (move && view.getDocument()->createXPointer(after->getLastPos()->getStartPos()).isNull())
                return Result::Failed;
            LVStreamRef data = LVCreateMemoryStream();
            if (!latest.saveToStream(data.get()) || !LVWriteFileAtomic(path, data, primary))
                return Result::Failed;

            // Keep a live position that the import did not explicitly change.
            if (after && !move)
                after->setLastPos(active->getLastPos());
        }
        // The confirmation runs with the reader open and its menus dismissed.
        view.getHistory()->getRecords().swap(latest.getRecords());
        if (move)
            view.restorePosition();
        else
            view.updateBookMarksRanges();
        view.clearImageCache();
        rememberHistory(path, *view.getHistory());
        return Result::Applied;
    }
#endif
};

#endif
