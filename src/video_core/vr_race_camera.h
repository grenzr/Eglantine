// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

namespace VideoCommon::VR {

class RaceCamera {
public:
    static constexpr unsigned EntryFrames = 90;
    static constexpr unsigned OtherFrames = 2;
    static constexpr unsigned BlankFrames = 30;

    bool Update(bool live, bool chase, bool other) {
        if (!live) {
            *this = {};
            return false;
        }
        if (chase) {
            other_count = blank_count = 0;
            if (!driving && ++chase_count >= EntryFrames) {
                driving = true;
            }
        } else if (other) {
            chase_count = blank_count = 0;
            if (driving && ++other_count >= OtherFrames) {
                driving = false;
            }
        } else {
            chase_count = other_count = 0;
            if (driving && ++blank_count >= BlankFrames) {
                driving = false;
            }
        }
        return driving;
    }

private:
    unsigned chase_count{};
    unsigned other_count{};
    unsigned blank_count{};
    bool driving{};
};

}
