#ifndef PB_STANDBY_FRONTLIGHT_H
#define PB_STANDBY_FRONTLIGHT_H

#include <inkview.h>

// Use the separate enabled flag so ordinary standby preserves hardware settings
// and avoids overriding automatic adjustments.
class PBStandbyFrontlight {
    bool _suspended = false;
    bool _restoreEnabled = false;
    bool _restorePreset = false;
    int _presetBrightness = -1;
    int _presetWarmth = -1;

public:
    void rememberPreset(int brightness, int warmth) {
        _presetBrightness = brightness;
        _presetWarmth = warmth;
    }

    void suspend(int (*getWarmth)() = nullptr) {
        if (_suspended) return;
        _restoreEnabled = GetFrontlightEnabled() > 0;
        // A subsequent manual adjustment takes precedence over an old preset.
        _restorePreset = _restoreEnabled && _presetBrightness > 0 &&
            GetFrontlightState() == _presetBrightness &&
            (_presetWarmth < 0 || (getWarmth && getWarmth() == _presetWarmth));
        _suspended = true;
        if (_restoreEnabled) SetFrontlightEnabled(0);
    }

    void resume(int (*getWarmth)() = nullptr, void (*setWarmth)(int) = nullptr) {
        if (!_suspended) return;
        if (_restorePreset) {
            if (_presetWarmth >= 0 && getWarmth && setWarmth && getWarmth() != _presetWarmth)
                setWarmth(_presetWarmth);
            if (GetFrontlightState() != _presetBrightness)
                SetFrontlightState(_presetBrightness);
        }
        if (_restoreEnabled) SetFrontlightEnabled(1);
        _restorePreset = _restoreEnabled = _suspended = false;
    }
};

#endif
