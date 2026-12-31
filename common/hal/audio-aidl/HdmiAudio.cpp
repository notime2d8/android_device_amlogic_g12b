/*
 * Copyright (C) 2026 The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#define LOG_TAG "AHAL_Max3ProHdmi"

#include "HdmiAudio.h"

#include <algorithm>
#include <set>
#include <sstream>

#include <android-base/logging.h>
#include <android-base/properties.h>
#include <android-base/strings.h>
#include <media/stagefright/foundation/MediaDefs.h>
#include <sound/asound.h>
#include <tinyalsa/mixer.h>

#include <aidl/android/media/audio/common/AudioChannelLayout.h>
#include <aidl/android/media/audio/common/AudioFormatDescription.h>
#include <aidl/android/media/audio/common/AudioFormatType.h>
#include <aidl/android/media/audio/common/PcmType.h>

using aidl::android::media::audio::common::AudioChannelLayout;
using aidl::android::media::audio::common::AudioFormatDescription;
using aidl::android::media::audio::common::AudioFormatType;
using aidl::android::media::audio::common::AudioProfile;
using aidl::android::media::audio::common::PcmType;

namespace aidl::android::hardware::audio::core::max3pro {

namespace {

// CTA-861 short audio descriptor format codes.
constexpr int kSadLpcm = 1;
constexpr int kSadAc3 = 2;
constexpr int kSadDts = 7;
constexpr int kSadEac3 = 10;

// SAD byte 1 rate bits, lowest first.
constexpr int kSadRates[] = {32000, 44100, 48000, 88200, 96000, 176400, 192000};

// ELD layout (drm_eld.h): 4-byte header, then the baseline block.
constexpr size_t kEldHeaderSize = 4;
constexpr size_t kEldMnlOffset = 4;       // CEA_EDID_VER (7:5), MNL (4:0)
constexpr size_t kEldSadCountOffset = 5;  // SAD_COUNT (7:4)
constexpr size_t kEldMonitorNameOffset = 20;

// IEC 60958 channel status byte 0, bit 1 (IEC958_AES0_NONAUDIO in the
// kernel's sound/asoundef.h, which userspace does not get).
constexpr unsigned char kIec958Aes0NonAudio = 1 << 1;

// Handheld Settings > HDMI > Audio formats:
//   "" / "auto"  what the ELD lists;
//   "stereo"     stereo LPCM only;
//   "manual:<list>"  stereo LPCM plus the listed formats, whatever the ELD
//                says (for sinks behind a switch or a receiver that report
//                less than they play). List items: pcm51 pcm71 ac3 eac3
//                eac3_joc dts.
constexpr char kFormatsProperty[] = "persist.sys.max3pro.audio.hdmi_formats";

struct Sad {
    int format;
    int maxChannels;
    unsigned rateMask;  // SAD byte 1
    unsigned byte2;     // bit depths (LPCM) or format dependent value
};

AudioChannelLayout layout(int mask) {
    return AudioChannelLayout::make<AudioChannelLayout::layoutMask>(mask);
}

AudioFormatDescription pcm16() {
    return AudioFormatDescription{.type = AudioFormatType::PCM, .pcm = PcmType::INT_16_BIT};
}

AudioFormatDescription encoded(const char* mime) {
    return AudioFormatDescription{.type = AudioFormatType::NON_PCM, .encoding = mime};
}

std::vector<int> ratesFromMask(unsigned mask, unsigned allowed = 0x7f) {
    std::vector<int> rates;
    for (size_t i = 0; i < std::size(kSadRates); ++i) {
        if (mask & allowed & (1u << i)) rates.push_back(kSadRates[i]);
    }
    return rates;
}

std::vector<Sad> readSads(int card) {
    std::vector<Sad> sads;
    struct mixer* mixer = mixer_open(card);
    if (mixer == nullptr) {
        LOG(ERROR) << "cannot open the mixer of HDMI card " << card;
        return sads;
    }
    struct mixer_ctl* ctl = mixer_get_ctl_by_name(mixer, "ELD");
    const unsigned size = ctl != nullptr ? mixer_ctl_get_num_values(ctl) : 0;
    std::vector<uint8_t> eld(size);
    if (size <= kEldMonitorNameOffset || mixer_ctl_get_array(ctl, eld.data(), size) != 0) {
        LOG(WARNING) << "no ELD on HDMI card " << card;
        mixer_close(mixer);
        return sads;
    }
    mixer_close(mixer);

    const size_t baselineBytes = static_cast<size_t>(eld[2]) * 4;
    const size_t mnl = eld[kEldMnlOffset] & 0x1f;
    const size_t sadCount = eld[kEldSadCountOffset] >> 4;
    const size_t end = std::min<size_t>(size, kEldHeaderSize + baselineBytes);
    size_t offset = kEldMonitorNameOffset + mnl;
    for (size_t i = 0; i < sadCount && offset + 3 <= end; ++i, offset += 3) {
        sads.push_back(Sad{.format = (eld[offset] >> 3) & 0xf,
                           .maxChannels = (eld[offset] & 0x7) + 1,
                           .rateMask = eld[offset + 1] & 0x7fu,
                           .byte2 = eld[offset + 2]});
    }
    std::string name(reinterpret_cast<const char*>(&eld[kEldMonitorNameOffset]),
                     std::min(mnl, size - kEldMonitorNameOffset));
    LOG(INFO) << "HDMI sink \"" << name << "\": " << sads.size() << " audio descriptors";
    return sads;
}

}  // namespace

std::vector<AudioProfile> HdmiCapabilities::all() const {
    std::vector<AudioProfile> result = pcm;
    result.insert(result.end(), encoded.begin(), encoded.end());
    result.insert(result.end(), iecCarrier.begin(), iecCarrier.end());
    return result;
}

HdmiCapabilities readHdmiCapabilities(int card) {
    unsigned stereoRates = 1u << 2;  // 48 kHz always
    unsigned rates6 = 0, rates8 = 0;
    unsigned ac3Rates = 0, dtsRates = 0, eac3Rates = 0;
    bool joc = false;
    constexpr unsigned kBaseRates = 0x7;  // 32, 44.1, 48 kHz

    for (const auto& sad : card >= 0 ? readSads(card) : std::vector<Sad>{}) {
        LOG(INFO) << "  SAD format " << sad.format << ", " << sad.maxChannels
                  << " ch, rates 0x" << std::hex << sad.rateMask << ", byte 2 0x" << sad.byte2;
        switch (sad.format) {
            case kSadLpcm:
                stereoRates |= sad.rateMask;
                if (sad.maxChannels >= 6) rates6 |= sad.rateMask;
                if (sad.maxChannels >= 8) rates8 |= sad.rateMask;
                break;
            case kSadAc3:
                ac3Rates |= sad.rateMask & kBaseRates;
                break;
            case kSadDts:
                dtsRates |= sad.rateMask & kBaseRates;
                break;
            case kSadEac3:
                eac3Rates |= sad.rateMask & kBaseRates;
                joc |= (sad.byte2 & 0x1) != 0;  // Joint Object Coding (Dolby Atmos)
                break;
            default:
                break;
        }
    }

    const std::string formats = ::android::base::GetProperty(kFormatsProperty, "auto");
    if (formats == "stereo" || ::android::base::StartsWith(formats, "manual:")) {
        rates6 = rates8 = ac3Rates = dtsRates = eac3Rates = 0;
        joc = false;
    }
    if (::android::base::StartsWith(formats, "manual:")) {
        constexpr unsigned kPcmRates = 0x6;  // 44.1, 48 kHz
        for (const auto& item : ::android::base::Split(formats.substr(7), ",")) {
            if (item == "pcm51") {
                rates6 = kPcmRates;
            } else if (item == "pcm71") {
                rates6 = rates8 = kPcmRates;  // a 7.1 sink takes 5.1 too
            } else if (item == "ac3") {
                ac3Rates = kBaseRates;
            } else if (item == "eac3") {
                eac3Rates = kBaseRates;
            } else if (item == "eac3_joc") {
                eac3Rates = kBaseRates;  // Atmos is carried in E-AC-3
                joc = true;
            } else if (item == "dts") {
                dtsRates = kBaseRates;
            } else if (!item.empty()) {
                LOG(WARNING) << kFormatsProperty << ": unknown format \"" << item << "\"";
            }
        }
    }
    LOG(INFO) << "HDMI audio formats: " << formats;

    HdmiCapabilities caps;
    caps.pcm.push_back(AudioProfile{.format = pcm16(),
                                    .channelMasks = {layout(AudioChannelLayout::LAYOUT_STEREO)},
                                    .sampleRates = ratesFromMask(stereoRates)});
    if (rates6 != 0) {
        caps.pcm.push_back(AudioProfile{.format = pcm16(),
                                        .channelMasks = {layout(AudioChannelLayout::LAYOUT_5POINT1)},
                                        .sampleRates = ratesFromMask(rates6)});
    }
    if (rates8 != 0) {
        caps.pcm.push_back(AudioProfile{.format = pcm16(),
                                        .channelMasks = {layout(AudioChannelLayout::LAYOUT_7POINT1)},
                                        .sampleRates = ratesFromMask(rates8)});
    }

    // Channel masks the decoder in the sink handles; the stream itself is
    // always the 2-channel IEC 61937 carrier.
    const std::vector<AudioChannelLayout> upTo51 = {layout(AudioChannelLayout::LAYOUT_MONO),
                                                    layout(AudioChannelLayout::LAYOUT_STEREO),
                                                    layout(AudioChannelLayout::LAYOUT_5POINT1)};
    std::vector<AudioChannelLayout> upTo71 = upTo51;
    upTo71.push_back(layout(AudioChannelLayout::LAYOUT_7POINT1));

    std::set<int> carrierRates;
    auto addEncoded = [&](const char* mime, unsigned mask,
                          const std::vector<AudioChannelLayout>& masks, int multiplier) {
        if (mask == 0) return;
        const auto rates = ratesFromMask(mask);
        caps.encoded.push_back(
                AudioProfile{.format = encoded(mime), .channelMasks = masks, .sampleRates = rates});
        for (int rate : rates) carrierRates.insert(rate * multiplier);
    };
    addEncoded(::android::MEDIA_MIMETYPE_AUDIO_AC3, ac3Rates, upTo51, 1);
    addEncoded(::android::MEDIA_MIMETYPE_AUDIO_EAC3, eac3Rates, upTo71, 4);
    if (joc) addEncoded(::android::MEDIA_MIMETYPE_AUDIO_EAC3_JOC, eac3Rates, upTo71, 4);
    addEncoded(::android::MEDIA_MIMETYPE_AUDIO_DTS, dtsRates, upTo51, 1);

    if (!carrierRates.empty()) {
        caps.iecCarrier.push_back(
                AudioProfile{.format = pcm16(),
                             .channelMasks = {layout(AudioChannelLayout::LAYOUT_STEREO)},
                             .sampleRates = {carrierRates.begin(), carrierRates.end()}});
    }

    std::ostringstream summary;
    for (const auto& p : caps.all()) summary << "\n  " << p.toString();
    LOG(INFO) << "HDMI profiles:" << summary.str();
    return caps;
}

bool setHdmiNonAudio(int card, bool nonAudio) {
    struct mixer* mixer = mixer_open(card);
    if (mixer == nullptr) return false;
    bool ok = false;
    if (struct mixer_ctl* ctl = mixer_get_ctl_by_name(mixer, "IEC958 Playback Default");
        ctl != nullptr) {
        struct snd_aes_iec958 iec{};
        if (mixer_ctl_get_array(ctl, &iec, 1) == 0) {
            const unsigned char status0 =
                    nonAudio ? (iec.status[0] | kIec958Aes0NonAudio)
                             : (iec.status[0] & ~kIec958Aes0NonAudio);
            if (status0 == iec.status[0]) {
                ok = true;
            } else {
                iec.status[0] = status0;
                ok = mixer_ctl_set_array(ctl, &iec, 1) == 0;
            }
        }
    }
    mixer_close(mixer);
    if (!ok) LOG(ERROR) << "cannot set the HDMI channel status non-audio bit to " << nonAudio;
    return ok;
}

std::vector<int> hdmiChannelOrder(int card, int channelLayoutMask, int channels) {
    if (channels <= 2) return {};

    // Android channels of this layout, in buffer order.
    std::vector<int> androidBits;
    for (int bit = 0; bit < 32; ++bit) {
        if (channelLayoutMask & (1 << bit)) androidBits.push_back(1 << bit);
    }
    if (static_cast<int>(androidBits.size()) != channels) return {};

    // ALSA channel map of the open stream (hdmi-codec picks the CEA-861
    // speaker allocation from the ELD in hw_params).
    std::vector<int> positions;
    if (struct mixer* mixer = mixer_open(card); mixer != nullptr) {
        if (struct mixer_ctl* ctl = mixer_get_ctl_by_name(mixer, "Playback Channel Map");
            ctl != nullptr && static_cast<int>(mixer_ctl_get_num_values(ctl)) >= channels) {
            for (int i = 0; i < channels; ++i) positions.push_back(mixer_ctl_get_value(ctl, i));
        }
        mixer_close(mixer);
    }
    if (std::all_of(positions.begin(), positions.end(),
                    [](int p) { return p == SNDRV_CHMAP_UNKNOWN; })) {
        // CEA-861 allocations 0x0b (5.1) and 0x13 (7.1).
        positions = {SNDRV_CHMAP_FL, SNDRV_CHMAP_FR, SNDRV_CHMAP_LFE, SNDRV_CHMAP_FC,
                     SNDRV_CHMAP_RL, SNDRV_CHMAP_RR, SNDRV_CHMAP_RLC, SNDRV_CHMAP_RRC};
        positions.resize(channels);
    }

    using L = AudioChannelLayout;
    const bool hasSide = channelLayoutMask & L::CHANNEL_SIDE_LEFT;
    const bool hasBack = channelLayoutMask & L::CHANNEL_BACK_LEFT;
    // CEA RL/RR is the surround pair: Android's back pair in 5.1, its side
    // pair in 7.1 (where the back pair goes to RLC/RRC).
    auto candidates = [&](int position) -> std::vector<int> {
        switch (position) {
            case SNDRV_CHMAP_FL: return {L::CHANNEL_FRONT_LEFT};
            case SNDRV_CHMAP_FR: return {L::CHANNEL_FRONT_RIGHT};
            case SNDRV_CHMAP_FC: return {L::CHANNEL_FRONT_CENTER};
            case SNDRV_CHMAP_LFE: return {L::CHANNEL_LOW_FREQUENCY};
            case SNDRV_CHMAP_RL:
                return hasSide && hasBack ? std::vector<int>{L::CHANNEL_SIDE_LEFT}
                                          : std::vector<int>{L::CHANNEL_BACK_LEFT,
                                                             L::CHANNEL_SIDE_LEFT};
            case SNDRV_CHMAP_RR:
                return hasSide && hasBack ? std::vector<int>{L::CHANNEL_SIDE_RIGHT}
                                          : std::vector<int>{L::CHANNEL_BACK_RIGHT,
                                                             L::CHANNEL_SIDE_RIGHT};
            case SNDRV_CHMAP_RLC: return {L::CHANNEL_BACK_LEFT, L::CHANNEL_SIDE_LEFT};
            case SNDRV_CHMAP_RRC: return {L::CHANNEL_BACK_RIGHT, L::CHANNEL_SIDE_RIGHT};
            case SNDRV_CHMAP_SL: return {L::CHANNEL_SIDE_LEFT, L::CHANNEL_BACK_LEFT};
            case SNDRV_CHMAP_SR: return {L::CHANNEL_SIDE_RIGHT, L::CHANNEL_BACK_RIGHT};
            case SNDRV_CHMAP_RC: return {L::CHANNEL_BACK_CENTER};
            case SNDRV_CHMAP_FLC: return {L::CHANNEL_FRONT_LEFT_OF_CENTER};
            case SNDRV_CHMAP_FRC: return {L::CHANNEL_FRONT_RIGHT_OF_CENTER};
            default: return {};
        }
    };

    std::vector<int> order(channels, -1);
    std::set<int> used;
    for (int slot = 0; slot < channels; ++slot) {
        for (int bit : candidates(positions[slot])) {
            auto it = std::find(androidBits.begin(), androidBits.end(), bit);
            if (it != androidBits.end() && used.insert(bit).second) {
                order[slot] = static_cast<int>(it - androidBits.begin());
                break;
            }
        }
    }
    std::ostringstream log;
    for (int slot = 0; slot < channels; ++slot) {
        log << " " << positions[slot] << "<-" << order[slot];
    }
    LOG(INFO) << "HDMI channel map (ALSA position <- Android channel):" << log.str();

    bool identity = true;
    for (int slot = 0; slot < channels; ++slot) identity &= order[slot] == slot;
    return identity ? std::vector<int>{} : order;
}

}  // namespace aidl::android::hardware::audio::core::max3pro
