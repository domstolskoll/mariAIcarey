// Midi Singer - sings lyrics on incoming MIDI notes.
// DSP side: wraps the OddVoices singing synthesizer (Apache-2.0, CC0 voices).
// SPDX-License-Identifier: Apache-2.0

#include "DistrhoPlugin.hpp"
#include "DistrhoPluginUtils.hpp"
#include "extra/String.hpp"

#include "liboddvoices.hpp"
#include "g2p.hpp"

#include <algorithm>
#include <chrono>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <memory>
#include <mutex>
#include <new>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

START_NAMESPACE_DISTRHO

// --------------------------------------------------------------------------------------------------------------------

static const char* const kVoiceFiles[MIDISINGER_NUM_VOICES] = {
    "air.voice",    // soft, breathy alto
    "cicada.voice", // bright baritone
    "quake.voice",  // deep bass
};

static const char* const kDefaultLyrics =
    "Hello world, I am a singing robot. Type your own words here!";

static bool fileExists(const std::string& path)
{
    std::ifstream f(path, std::ios::binary);
    return f.good();
}

static std::string dirName(const std::string& path)
{
    const size_t pos = path.find_last_of("/\\");
    return pos == std::string::npos ? std::string(".") : path.substr(0, pos);
}

// Find the folder that holds cmudict-0.7b and the .voice files.
static std::string findResourceDir()
{
    std::vector<std::string> candidates;
    const char* const binary = getBinaryFilename();

    if (binary != nullptr && binary[0] != '\0')
    {
        if (const char* const res = getResourcePath(binary))
            candidates.push_back(res);

        const std::string dir = dirName(binary);
        candidates.push_back(dir + "/MidiSinger-resources");
        candidates.push_back(dir + "/../Resources");
        candidates.push_back(dir + "/../../Resources");
    }

    for (const std::string& c : candidates)
        if (fileExists(c + "/cmudict-0.7b"))
            return c;

    return std::string();
}

// Voices are big (60-95 MB each), so they are loaded on demand and shared by all plugin instances.
class SharedResources {
public:
    static SharedResources& get()
    {
        static SharedResources instance;
        return instance;
    }

    std::shared_ptr<oddvoices::g2p::G2P> g2p(const std::string& dir)
    {
        const std::lock_guard<std::mutex> lg(fMutex);
        std::shared_ptr<oddvoices::g2p::G2P> p = fG2P.lock();
        if (!p)
        {
            try {
                p = std::make_shared<oddvoices::g2p::G2P>(dir + "/cmudict-0.7b");
            } catch (...) {
                return nullptr;
            }
            fG2P = p;
        }
        return p;
    }

    std::shared_ptr<oddvoices::Voice> voice(const std::string& dir, int v)
    {
        const std::lock_guard<std::mutex> lg(fMutex);
        std::shared_ptr<oddvoices::Voice> p = fVoices[v].lock();
        if (!p)
        {
            const std::string path = dir + "/voices/" + kVoiceFiles[v];
            if (!fileExists(path))
                return nullptr;
            p = std::make_shared<oddvoices::Voice>();
            p->initFromFile(path);
            if (!p->hasInitFinished())
                return nullptr;
            fVoices[v] = p;
        }
        return p;
    }

private:
    std::mutex fMutex;
    std::weak_ptr<oddvoices::g2p::G2P> fG2P;
    std::weak_ptr<oddvoices::Voice> fVoices[MIDISINGER_NUM_VOICES];
};

// One compiled set of lyrics for one voice, ready for the audio thread.
struct LyricsData {
    std::shared_ptr<oddvoices::Voice> voice;
    int voiceIndex = -1;
    std::vector<int> segments;
    std::vector<int> work; // queue memory used by the running Synth
    // One entry per note the lyrics cover: the word it shows, and whether it is a
    // tenuto note ("-" in the text) that holds the previous vowel instead of
    // starting a new syllable.
    std::vector<int> stepToWord;
    std::vector<uint8_t> stepIsTenuto;
};

// A lyric token made only of '-' characters: each '-' holds the previous vowel for one more note.
static int tenutoCount(const std::string& word)
{
    for (char c : word)
        if (c != '-')
            return 0;
    return (int)word.size();
}

// --------------------------------------------------------------------------------------------------------------------

class MidiSingerPlugin : public Plugin
{
public:
    MidiSingerPlugin()
        : Plugin(kParamCount, 0, kStateCount),
          fLyricsText(kDefaultLyrics)
    {
        std::memset(fParams, 0, sizeof(fParams));
        for (uint32_t i = 0; i < kParamCount; ++i)
        {
            Parameter p;
            initParameter(i, p);
            fParams[i] = p.ranges.def;
        }

        // Hosts create a short-lived "dummy" instance while scanning: don't load anything for it.
        if (!isDummyInstance())
            fWorker = std::thread([this] { workerLoop(); });
    }

    ~MidiSingerPlugin() override
    {
        fQuit = true;
        if (fWorker.joinable())
            fWorker.join();
        destroySynth();
        delete fActive;
        delete fPending;
        delete fTrash;
    }

protected:
    // ----------------------------------------------------------------------------------------------------------------
    // Information

    const char* getLabel() const override { return "MidiSinger"; }
    const char* getDescription() const override
    {
        return "Sings typed lyrics on MIDI notes, one syllable per note. Voices: OddVoices (CC0).";
    }
    const char* getMaker() const override { return "Midi Singer"; }
    const char* getHomePage() const override { return "https://gitlab.com/oddvoices/oddvoices"; }
    const char* getLicense() const override { return "Apache-2.0"; }
    uint32_t getVersion() const override { return d_version(0, 1, 0); }

    // ----------------------------------------------------------------------------------------------------------------
    // Init

    void initParameter(uint32_t index, Parameter& p) override
    {
        p.hints = kParameterIsAutomatable;

        switch (index)
        {
        case kParamVoice:
            p.name = "Voice";
            p.symbol = "voice";
            p.hints |= kParameterIsInteger;
            p.ranges.min = 0; p.ranges.max = MIDISINGER_NUM_VOICES - 1; p.ranges.def = 1;
            p.enumValues.count = MIDISINGER_NUM_VOICES;
            p.enumValues.restrictedMode = true;
            {
                ParameterEnumerationValue* const v = new ParameterEnumerationValue[MIDISINGER_NUM_VOICES];
                v[0].label = "Air (alto)";     v[0].value = 0;
                v[1].label = "Cicada (baritone)"; v[1].value = 1;
                v[2].label = "Quake (bass)";   v[2].value = 2;
                p.enumValues.values = v;
            }
            break;
        case kParamGain:
            p.name = "Volume"; p.symbol = "gain"; p.unit = "dB";
            p.ranges.min = -40.f; p.ranges.max = 12.f; p.ranges.def = 0.f;
            break;
        case kParamFormant:
            p.name = "Formant shift"; p.symbol = "formant";
            p.ranges.min = 0.7f; p.ranges.max = 1.4f; p.ranges.def = 1.f;
            break;
        case kParamPhonemeSpeed:
            p.name = "Consonant speed"; p.symbol = "phonemespeed";
            p.ranges.min = 0.5f; p.ranges.max = 2.f; p.ranges.def = 1.f;
            break;
        case kParamVibratoDepth:
            p.name = "Vibrato depth"; p.symbol = "vibdepth"; p.unit = "%";
            p.ranges.min = 0.f; p.ranges.max = 100.f; p.ranges.def = 33.f;
            break;
        case kParamVibratoRate:
            p.name = "Vibrato rate"; p.symbol = "vibrate"; p.unit = "Hz";
            p.ranges.min = 2.f; p.ranges.max = 9.f; p.ranges.def = 5.f;
            break;
        case kParamPortamento:
            p.name = "Glide time"; p.symbol = "portamento"; p.unit = "s";
            p.ranges.min = 0.01f; p.ranges.max = 0.5f; p.ranges.def = 0.1f;
            break;
        case kParamLegato:
            p.name = "Overlapping notes = melisma"; p.symbol = "legato";
            p.hints |= kParameterIsBoolean | kParameterIsInteger;
            p.ranges.min = 0; p.ranges.max = 1; p.ranges.def = 1;
            break;
        case kParamResetOnPlay:
            p.name = "Restart lyrics on play"; p.symbol = "resetonplay";
            p.hints |= kParameterIsBoolean | kParameterIsInteger;
            p.ranges.min = 0; p.ranges.max = 1; p.ranges.def = 1;
            break;
        case kParamRestart:
            p.name = "Restart lyrics"; p.symbol = "restart";
            p.hints = kParameterIsAutomatable | kParameterIsTrigger | kParameterIsBoolean | kParameterIsInteger;
            p.ranges.min = 0; p.ranges.max = 1; p.ranges.def = 0;
            break;
        case kParamOutSyllable:
            p.name = "Syllable"; p.symbol = "outsyllable";
            p.hints = kParameterIsOutput | kParameterIsInteger;
            p.ranges.min = 0; p.ranges.max = 100000; p.ranges.def = 0;
            break;
        case kParamOutSyllableCount:
            p.name = "Syllable count"; p.symbol = "outsyllablecount";
            p.hints = kParameterIsOutput | kParameterIsInteger;
            p.ranges.min = 0; p.ranges.max = 100000; p.ranges.def = 0;
            break;
        case kParamOutWord:
            p.name = "Word"; p.symbol = "outword";
            p.hints = kParameterIsOutput | kParameterIsInteger;
            p.ranges.min = -1; p.ranges.max = 100000; p.ranges.def = -1;
            break;
        case kParamOutStatus:
            p.name = "Status"; p.symbol = "outstatus";
            p.hints = kParameterIsOutput | kParameterIsInteger;
            p.ranges.min = 0; p.ranges.max = 2; p.ranges.def = 0;
            break;
        }
    }

    void initState(uint32_t index, State& s) override
    {
        if (index == kStateLyrics)
        {
            s.key = "lyrics";
            s.label = "Lyrics";
            s.defaultValue = kDefaultLyrics;
            s.hints = kStateIsHostReadable;
        }
    }

    // ----------------------------------------------------------------------------------------------------------------
    // Parameters and state

    float getParameterValue(uint32_t index) const override
    {
        return fParams[index];
    }

    void setParameterValue(uint32_t index, float value) override
    {
        if (index == kParamVoice)
            fWantedVoice = std::max(0, std::min(MIDISINGER_NUM_VOICES - 1, (int)(value + 0.5f)));
        if (index == kParamRestart && value > 0.5f)
            fNeedsReset = true;
        fParams[index] = value;
    }

    void setState(const char* key, const char* value) override
    {
        if (std::strcmp(key, "lyrics") != 0)
            return;

        {
            const std::lock_guard<std::mutex> lg(fTextLock);
            fLyricsText = value;
        }

        fLyricsDirty = true;
    }

    // ----------------------------------------------------------------------------------------------------------------
    // Process

    void activate() override
    {
        fNeedsReset = true;
    }

    void sampleRateChanged(double) override
    {
        fNeedsReset = true;
    }

    void run(const float**, float** outputs, uint32_t frames,
             const MidiEvent* midiEvents, uint32_t midiEventCount) override
    {
        float* const outL = outputs[0];
        float* const outR = outputs[1];

        fParams[kParamOutStatus] = (float)fStatus.load();

        // Pick up newly compiled lyrics, without ever blocking the audio thread.
        if (fLock.try_lock())
        {
            if (fPending != nullptr && fTrash == nullptr)
            {
                destroySynth();
                fTrash = fActive;
                fActive = fPending;
                fPending = nullptr;
                fNeedsReset = true;
            }
            fLock.unlock();
        }

        // Transport: restart lyrics when playback starts or jumps backwards.
        const TimePosition& tp = getTimePosition();
        if (fParams[kParamResetOnPlay] > 0.5f)
        {
            if (tp.playing && !fWasPlaying)
                fNeedsReset = true;
            else if (tp.playing && tp.frame + frames < fLastFrame)
                fNeedsReset = true;
        }
        fWasPlaying = tp.playing;
        fLastFrame = tp.frame;

        if (fNeedsReset)
        {
            fNeedsReset = false;
            resetSynth();
        }

        oddvoices::Synth* const synth = fSynthAlive ? synthPtr() : nullptr;

        if (synth != nullptr)
        {
            synth->setFormantShift(fParams[kParamFormant]);
            synth->setPhonemeSpeed(fParams[kParamPhonemeSpeed]);
            oddvoices::Pitch& pitch = synth->getPitch();
            pitch.setVibratoMaxAmplitude(0.06f * fParams[kParamVibratoDepth] / 100.f);
            pitch.setVibratoFrequency(fParams[kParamVibratoRate]);
            pitch.setBasePortamentoTime(fParams[kParamPortamento]);
        }

        const float gain = std::pow(10.f, fParams[kParamGain] / 20.f) / 32768.f;
        const float ampCoef = 1.f - std::exp(-1.f / (0.01f * (float)getSampleRate()));

        uint32_t frame = 0;
        for (uint32_t i = 0; i <= midiEventCount; ++i)
        {
            const uint32_t until = i < midiEventCount ? std::min(midiEvents[i].frame, frames) : frames;

            for (; frame < until; ++frame)
            {
                if (fHolding && fHoldCountdown > 0 && --fHoldCountdown == 0)
                    fTargetAmp = 0.f; // long rest before the "-" note: hold the vowel silently
                fAmp += ampCoef * (fTargetAmp - fAmp);
                const float s = synth != nullptr ? (float)synth->process() * gain * fAmp : 0.f;
                outL[frame] = s;
                outR[frame] = s;
            }

            if (i < midiEventCount)
                handleMidi(synth, midiEvents[i]);
        }
    }

private:
    // ----------------------------------------------------------------------------------------------------------------

    void handleMidi(oddvoices::Synth* synth, const MidiEvent& ev)
    {
        if (ev.size < 3 || ev.size > MidiEvent::kDataSize)
            return;

        const uint8_t status = ev.data[0] & 0xF0;
        const uint8_t note = ev.data[1] & 0x7F;
        const uint8_t vel = ev.data[2] & 0x7F;

        if (status == 0x90 && vel > 0)
        {
            const bool legato = fHeldCount > 0 && fParams[kParamLegato] > 0.5f;
            pushHeld(note);
            fTargetAmp = 0.45f + 0.55f * (float)vel / 127.f;

            if (synth == nullptr)
                return;

            if (!legato)
            {
                if (fActive != nullptr && fStep >= (int)fActive->stepToWord.size())
                {
                    // End of the lyrics: loop back to the start.
                    resetSynth(false);
                    if (!fSynthAlive)
                        return;
                    synth = synthPtr();
                }
                const bool tenuto = fActive != nullptr && fStep < (int)fActive->stepIsTenuto.size()
                                    && fActive->stepIsTenuto[fStep] != 0;
                fHolding = false;
                if (!tenuto)
                {
                    // A "-" note keeps singing the held vowel on the new pitch instead.
                    synth->noteOn();
                    if (fActive != nullptr && fStep < (int)fActive->stepToWord.size())
                        fParams[kParamOutWord] = (float)fActive->stepToWord[fStep];
                }
                ++fStep;
                fParams[kParamOutSyllable] = (float)fStep;
            }
            synth->setTargetFrequency(midiToHz(note));
        }
        else if (status == 0x80 || (status == 0x90 && vel == 0))
        {
            const bool wasTop = fHeldCount > 0 && fHeld[fHeldCount - 1] == note;
            removeHeld(note);
            if (synth == nullptr)
                return;
            if (fHeldCount == 0)
            {
                if (nextStepIsTenuto())
                {
                    // The next note is "-": hold the vowel instead of ending the syllable.
                    fHolding = true;
                    fHoldCountdown = (uint32_t)(kTenutoGapSeconds * getSampleRate());
                }
                else
                {
                    synth->noteOff();
                }
            }
            else if (wasTop)
                synth->setTargetFrequency(midiToHz(fHeld[fHeldCount - 1]));
        }
        else if (status == 0xB0 && (note == 120 || note == 123))
        {
            fHeldCount = 0;
            fHolding = false;
            if (synth != nullptr)
                synth->noteOff();
        }
    }

    bool nextStepIsTenuto() const
    {
        return fActive != nullptr && fStep < (int)fActive->stepIsTenuto.size()
               && fActive->stepIsTenuto[fStep] != 0;
    }

    static float midiToHz(uint8_t note)
    {
        return 440.f * std::pow(2.f, ((float)note - 69.f) / 12.f);
    }

    void pushHeld(uint8_t note)
    {
        removeHeld(note);
        if (fHeldCount < 128)
            fHeld[fHeldCount++] = note;
    }

    void removeHeld(uint8_t note)
    {
        for (int i = 0; i < fHeldCount; ++i)
        {
            if (fHeld[i] == note)
            {
                for (int j = i; j + 1 < fHeldCount; ++j)
                    fHeld[j] = fHeld[j + 1];
                --fHeldCount;
                return;
            }
        }
    }

    // ----------------------------------------------------------------------------------------------------------------
    // Synth lifetime (audio thread). The Synth lives in raw storage so that it can be rebuilt without allocating.

    oddvoices::Synth* synthPtr()
    {
        return reinterpret_cast<oddvoices::Synth*>(fSynthStorage);
    }

    void destroySynth()
    {
        if (fSynthAlive)
        {
            synthPtr()->~Synth();
            fSynthAlive = false;
        }
    }

    void resetSynth(bool clearHeld = true)
    {
        destroySynth();
        fStep = 0;
        fHolding = false;
        if (clearHeld)
            fHeldCount = 0;
        fParams[kParamOutSyllable] = 0.f;
        fParams[kParamOutWord] = -1.f;

        if (fActive == nullptr || !fActive->voice)
        {
            fParams[kParamOutSyllableCount] = 0.f;
            return;
        }

        std::vector<int>& src = fActive->segments;
        std::vector<int>& work = fActive->work;
        std::copy(src.begin(), src.end(), work.begin());

        new (fSynthStorage) oddvoices::Synth(
            (float)getSampleRate(), fActive->voice.get(),
            work.data(), (int)work.size(), 0, (int)src.size());
        fSynthAlive = true;

        fParams[kParamOutSyllableCount] = (float)fActive->stepToWord.size();
    }

    // ----------------------------------------------------------------------------------------------------------------
    // Background work (never on the audio thread)

    void workerLoop()
    {
        const std::string dir = findResourceDir();
        if (std::getenv("MIDISINGER_DEBUG"))
            std::fprintf(stderr, "binary='%s' dir='%s'\n", getBinaryFilename(), dir.c_str());
        if (dir.empty())
        {
            fStatus = kStatusMissingFiles;
            return;
        }

        fG2P = SharedResources::get().g2p(dir);
        if (!fG2P)
        {
            fStatus = kStatusMissingFiles;
            return;
        }

        int builtVoice = -1;
        while (!fQuit.load())
        {
            const int wanted = fWantedVoice.load();
            if (wanted != builtVoice || fLyricsDirty.exchange(false))
            {
                if (wanted != builtVoice)
                {
                    fStatus = kStatusLoading;
                    fVoice = SharedResources::get().voice(dir, wanted);
                    builtVoice = wanted;
                }
                if (!fVoice)
                {
                    fStatus = kStatusMissingFiles;
                }
                else
                {
                    rebuildLyrics(wanted);
                    fStatus = kStatusReady;
                }
            }
            // Free lyrics (and possibly an unused voice) that the audio thread has let go of.
            LyricsData* trash;
            {
                const std::lock_guard<std::mutex> lg(fLock);
                trash = fTrash;
                fTrash = nullptr;
            }
            delete trash;

            std::this_thread::sleep_for(std::chrono::milliseconds(30));
        }
    }

    void rebuildLyrics(int voiceIndex)
    {

        std::string text;
        {
            const std::lock_guard<std::mutex> lg(fTextLock);
            text = fLyricsText;
        }

        std::unique_ptr<LyricsData> data(new LyricsData);
        std::vector<std::string> phonemes;

        std::istringstream words(text);
        std::string word;
        int wordIndex = 0;
        while (words >> word)
        {
            if (const int holds = tenutoCount(word))
            {
                // Tenuto: only meaningful after a syllable to hold.
                if (!data->stepToWord.empty())
                    for (int i = 0; i < holds; ++i)
                    {
                        const int heldWord = data->stepToWord.back();
                        data->stepToWord.push_back(heldWord);
                        data->stepIsTenuto.push_back(1);
                    }
                ++wordIndex;
                continue;
            }

            std::vector<std::string> ph;
            try {
                ph = fG2P->pronounce(word);
            } catch (...) {
                ph.clear();
            }
            for (const std::string& p : ph)
            {
                phonemes.push_back(p);
                if (std::find(oddvoices::g2p::k_vowels.begin(), oddvoices::g2p::k_vowels.end(), p)
                    != oddvoices::g2p::k_vowels.end())
                {
                    data->stepToWord.push_back(wordIndex);
                    data->stepIsTenuto.push_back(0);
                }
            }
            ++wordIndex;
        }

        if (data->stepToWord.empty())
        {
            // Nothing singable: fall back to "la".
            phonemes = fG2P->pronounce("la");
            data->stepToWord.assign(1, -1);
            data->stepIsTenuto.assign(1, 0);
        }

        data->voice = fVoice;
        data->voiceIndex = voiceIndex;
        data->segments = fVoice->convertPhonemesToSegmentIndices(phonemes);
        data->work.assign(data->segments.size() + 4, oddvoices::k_noSegment);

        LyricsData* oldTrash;
        LyricsData* oldPending;
        {
            const std::lock_guard<std::mutex> lg(fLock);
            oldTrash = fTrash;
            oldPending = fPending;
            fTrash = nullptr;
            fPending = data.release();
        }
        delete oldTrash;
        delete oldPending;
    }

    // ----------------------------------------------------------------------------------------------------------------

    float fParams[kParamCount];

    std::thread fWorker;
    std::atomic<bool> fQuit { false };
    std::atomic<bool> fLyricsDirty { true };
    std::atomic<int> fWantedVoice { 1 };
    std::atomic<int> fStatus { kStatusLoading };
    std::shared_ptr<oddvoices::Voice> fVoice;       // worker thread only
    std::shared_ptr<oddvoices::g2p::G2P> fG2P;      // worker thread only

    std::mutex fTextLock;
    std::string fLyricsText;

    std::mutex fLock;          // guards fPending / fTrash hand-over
    LyricsData* fPending = nullptr;
    LyricsData* fTrash = nullptr;
    LyricsData* fActive = nullptr; // audio thread only

    alignas(oddvoices::Synth) unsigned char fSynthStorage[sizeof(oddvoices::Synth)];
    bool fSynthAlive = false;
    std::atomic<bool> fNeedsReset { true };

    uint8_t fHeld[128];
    int fHeldCount = 0;
    int fStep = 0;                // next note's position in the lyrics
    bool fHolding = false;        // vowel held across a gap, waiting for a "-" note
    uint32_t fHoldCountdown = 0;  // samples of the gap that still sound before muting
    static constexpr float kTenutoGapSeconds = 0.12f;
    float fAmp = 0.f;
    float fTargetAmp = 0.f;

    bool fWasPlaying = false;
    uint64_t fLastFrame = 0;

    DISTRHO_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MidiSingerPlugin)
};

// --------------------------------------------------------------------------------------------------------------------

Plugin* createPlugin()
{
    return new MidiSingerPlugin();
}

END_NAMESPACE_DISTRHO
