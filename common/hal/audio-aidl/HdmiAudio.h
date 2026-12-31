/*
 * Copyright (C) 2026 The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <vector>

#include <aidl/android/media/audio/common/AudioProfile.h>

namespace aidl::android::hardware::audio::core::max3pro {

// What the HDMI sink can play, read from the ELD that hdmi-codec exposes on
// the HDMI card (built by DRM from the sink's EDID audio data blocks).
//
// The HDMI path (FRDDR_B -> TDMOUT_C -> TOHDMITX -> dw-hdmi I2S) carries:
//  - LPCM up to 8 channels, one I2S lane per channel pair;
//  - AC-3, E-AC-3 (with JOC / Atmos) and DTS as IEC 61937 bursts in 2-channel
//    16-bit frames. AudioFlinger's SpdifStreamOut wraps the bitstream and
//    opens the stream as PCM 16 bit stereo at the IEC 61937 rate (4x for
//    E-AC-3) with AUDIO_OUTPUT_FLAG_IEC958_NONAUDIO.
// TrueHD and DTS-HD MA are not supported.
struct HdmiCapabilities {
    // Linear PCM (stereo, and 5.1 / 7.1 if the sink takes them).
    std::vector<::aidl::android::media::audio::common::AudioProfile> pcm;
    // AC-3 / E-AC-3 / E-AC-3 JOC / DTS, as the sink advertises them.
    std::vector<::aidl::android::media::audio::common::AudioProfile> encoded;
    // PCM 16 bit stereo at the IEC 61937 rates the encoded formats need.
    // Empty when the sink takes no encoded format.
    std::vector<::aidl::android::media::audio::common::AudioProfile> iecCarrier;

    // Everything, for the HDMI device port.
    std::vector<::aidl::android::media::audio::common::AudioProfile> all() const;
};

// Reads the ELD of the HDMI card. Without a usable ELD (DVI sink, no audio
// block, ELD not read yet) the result is 48 kHz 16-bit stereo PCM only.
HdmiCapabilities readHdmiCapabilities(int card);

// Sets or clears the "non-audio" (IEC 61937) bit in the channel status of the
// HDMI card ("IEC958 Playback Default"). hdmi-codec passes it to dw-hdmi on
// hw_params, so it must be set before the PCM is opened.
bool setHdmiNonAudio(int card, bool nonAudio);

// After the PCM is opened: for each ALSA channel slot, the index of the
// Android channel (in the AIDL layout's bit order) to send there, or -1 for
// silence. Empty when the order is already Android's (stereo) or unknown.
std::vector<int> hdmiChannelOrder(int card, int channelLayoutMask, int channels);

}  // namespace aidl::android::hardware::audio::core::max3pro
