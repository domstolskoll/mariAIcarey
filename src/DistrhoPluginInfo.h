// Midi Singer - sings lyrics on incoming MIDI notes.
// SPDX-License-Identifier: Apache-2.0

#ifndef DISTRHO_PLUGIN_INFO_H_INCLUDED
#define DISTRHO_PLUGIN_INFO_H_INCLUDED

#define DISTRHO_PLUGIN_BRAND   "MidiSinger"
#define DISTRHO_PLUGIN_NAME    "Midi Singer"
#define DISTRHO_PLUGIN_URI     "urn:midisinger:singer"
#define DISTRHO_PLUGIN_CLAP_ID "se.midisinger.singer"
#define DISTRHO_PLUGIN_BRAND_ID Mdsg
#define DISTRHO_PLUGIN_UNIQUE_ID MdSi

#define DISTRHO_PLUGIN_NUM_INPUTS  0
#define DISTRHO_PLUGIN_NUM_OUTPUTS 2

#ifdef MIDISINGER_HEADLESS
#define DISTRHO_PLUGIN_HAS_UI          0
#else
#define DISTRHO_PLUGIN_HAS_UI          1
#endif
#define DISTRHO_PLUGIN_IS_RT_SAFE      1
#define DISTRHO_PLUGIN_IS_SYNTH        1
#define DISTRHO_PLUGIN_WANT_STATE      1
#define DISTRHO_PLUGIN_WANT_FULL_STATE 0
#define DISTRHO_PLUGIN_WANT_TIMEPOS    1
#define DISTRHO_PLUGIN_WANT_DIRECT_ACCESS 0

#define DISTRHO_UI_USE_CUSTOM          1
#define DISTRHO_UI_CUSTOM_INCLUDE_PATH "DearImGui.hpp"
#define DISTRHO_UI_CUSTOM_WIDGET_TYPE  DGL_NAMESPACE::ImGuiTopLevelWidget
#define DISTRHO_UI_DEFAULT_WIDTH       640
#define DISTRHO_UI_DEFAULT_HEIGHT      520
#define DISTRHO_UI_USER_RESIZABLE      1
#define DISTRHO_UI_USE_NANOVG          0

#define DISTRHO_PLUGIN_LV2_CATEGORY    "lv2:InstrumentPlugin"
#define DISTRHO_PLUGIN_VST3_CATEGORIES "Instrument|Synth|Stereo"
#define DISTRHO_PLUGIN_CLAP_FEATURES   "instrument", "synthesizer", "stereo"

enum Parameters {
    kParamVoice = 0,
    kParamGain,
    kParamFormant,
    kParamPhonemeSpeed,
    kParamVibratoDepth,
    kParamVibratoRate,
    kParamPortamento,
    kParamLegato,
    kParamResetOnPlay,
    kParamRestart,
    // outputs
    kParamOutSyllable,
    kParamOutSyllableCount,
    kParamOutWord,
    kParamOutStatus,
    kParamCount
};

enum States {
    kStateLyrics = 0,
    kStateCount
};

// kParamOutStatus values
enum EngineStatus {
    kStatusLoading = 0,
    kStatusReady = 1,
    kStatusMissingFiles = 2
};

#define MIDISINGER_NUM_VOICES 3

#endif
