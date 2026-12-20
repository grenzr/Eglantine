// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace VideoCommon::VR {

enum class PresentationPath { DesktopMirror, OffscreenComposite, DirectStereo };

inline PresentationPath ChoosePresentationPath(bool requested, bool active, bool mirror,
                                                bool ready_pair, bool single_layer,
                                                bool accelerated_source) {
    if (!requested || !active || mirror) {
        return PresentationPath::DesktopMirror;
    }
    return ready_pair && single_layer && accelerated_source ? PresentationPath::DirectStereo
                                                            : PresentationPath::OffscreenComposite;
}

} // namespace VideoCommon::VR
