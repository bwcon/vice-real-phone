// Decides whose picture is on the in-game phone, and who gets the buttons.
// No Windows calls, so that tests/unit.cpp can test it.
#pragma once
#include <cstdint>

// A button that does something once when it is held for 0.6 seconds.
class Hold {
public:
    bool update(uint64_t now, bool allowed, bool down) {
        if (!down || !allowed) {
            // A button that was down before it was allowed must be released first.
            armed_ = allowed;
            since_ = now;
            return false;
        }
        if (!armed_ || now - since_ < 600) return false;
        armed_ = false;
        return true;
    }

private:
    bool armed_ = false;
    uint64_t since_ = 0;
};

struct PhoneSwitch {
    bool android = false;  // the real phone's picture is on the in-game phone
    bool control = false;  // the buttons go to the real phone, not to the game
    bool hidden = false;   // locked to the game's own phone

    // Call once per frame, with the buttons that are down now.
    void update(uint64_t now, bool phone_open, bool toggle, bool control_toggle, bool hide) {
        if (hide && !hide_before_) hidden = !hidden;
        hide_before_ = hide;

        // The phone always opens as the game's own phone.
        if (!phone_open || hidden) android = false;
        if (toggle_.update(now, phone_open && !hidden, toggle)) control = android = !android;
        if (control_.update(now, android, control_toggle)) control = !control;
        if (!android) control = false;
    }

private:
    bool hide_before_ = false;
    Hold toggle_, control_;
};
