// Midi Singer - UI (Dear ImGui via DPF-Widgets)
// SPDX-License-Identifier: Apache-2.0

#include "DistrhoUI.hpp"
#include "ResizeHandle.hpp"

#include <cstdio>
#include <cstring>
#include <sstream>
#include <string>
#include <vector>

START_NAMESPACE_DISTRHO

class MidiSingerUI : public UI
{
public:
    MidiSingerUI()
        : UI(),
          fResizeHandle(this)
    {
        const double scale = getScaleFactor();
        setGeometryConstraints(DISTRHO_UI_DEFAULT_WIDTH * scale, DISTRHO_UI_DEFAULT_HEIGHT * scale);
        if (isResizable())
            fResizeHandle.hide();

        for (uint32_t i = 0; i < kParamCount; ++i)
            fParams[i] = 0.f;
        fParams[kParamVoice] = 1.f;
        fParams[kParamFormant] = 1.f;
        fParams[kParamPhonemeSpeed] = 1.f;
        fParams[kParamVibratoDepth] = 33.f;
        fParams[kParamVibratoRate] = 5.f;
        fParams[kParamPortamento] = 0.1f;
        fParams[kParamLegato] = 1.f;
        fParams[kParamResetOnPlay] = 1.f;
        fParams[kParamOutWord] = -1.f;
        std::memset(fLyrics, 0, sizeof(fLyrics));
    }

protected:
    void parameterChanged(uint32_t index, float value) override
    {
        if (index < kParamCount)
            fParams[index] = value;
        repaint();
    }

    void stateChanged(const char* key, const char* value) override
    {
        if (std::strcmp(key, "lyrics") == 0)
        {
            std::snprintf(fLyrics, sizeof(fLyrics), "%s", value);
            splitWords();
            repaint();
        }
    }

    void onImGuiDisplay() override
    {
        const float width = getWidth();
        const float height = getHeight();
        const float scale = getScaleFactor();

        ImGui::SetNextWindowPos(ImVec2(0, 0));
        ImGui::SetNextWindowSize(ImVec2(width, height));

        if (ImGui::Begin("Midi Singer", nullptr,
                         ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse))
        {
            // Status
            const int status = (int)(fParams[kParamOutStatus] + 0.5f);
            if (status == kStatusReady)
                ImGui::TextColored(ImVec4(0.4f, 0.9f, 0.4f, 1.f), "Redo att sjunga");
            else if (status == kStatusMissingFiles)
                ImGui::TextColored(ImVec4(1.f, 0.4f, 0.4f, 1.f),
                                   "Hittar inte röstfilerna. Lägg mappen Resources i MidiSinger.vst3/Contents/.");
            else
                ImGui::TextColored(ImVec4(1.f, 0.8f, 0.3f, 1.f), "Laddar röster ...");

            // Lyrics editor
            ImGui::Text("Sångtext (engelskt uttal, en stavelse per not):");
            ImGui::InputTextMultiline("##lyrics", fLyrics, sizeof(fLyrics),
                                      ImVec2(-1.f, 120.f * scale));
            const bool edited = ImGui::IsItemDeactivatedAfterEdit();
            if (edited || ImGui::Button("Använd texten"))
            {
                setState("lyrics", fLyrics);
                splitWords();
            }
            ImGui::SameLine();
            if (ImGui::Button("Börja om från första stavelsen"))
            {
                editParameter(kParamRestart, true);
                setParameterValue(kParamRestart, 1.f);
                editParameter(kParamRestart, false);
            }

            ImGui::Text("Stavelse %d av %d", (int)fParams[kParamOutSyllable], (int)fParams[kParamOutSyllableCount]);

            // Lyrics preview with the current word highlighted
            ImGui::BeginChild("##preview", ImVec2(-1.f, 70.f * scale), true);
            {
                const int current = (int)(fParams[kParamOutWord] + (fParams[kParamOutWord] >= 0 ? 0.5f : -0.5f));
                const float maxX = ImGui::GetContentRegionAvail().x;
                float x = 0.f;
                const float space = ImGui::CalcTextSize(" ").x;
                for (size_t i = 0; i < fWords.size(); ++i)
                {
                    const float w = ImGui::CalcTextSize(fWords[i].c_str()).x;
                    if (i > 0)
                    {
                        if (x + space + w <= maxX)
                        {
                            ImGui::SameLine(0.f, space);
                            x += space;
                        }
                        else
                        {
                            x = 0.f;
                        }
                    }
                    if ((int)i == current)
                        ImGui::TextColored(ImVec4(1.f, 0.85f, 0.2f, 1.f), "%s", fWords[i].c_str());
                    else
                        ImGui::TextUnformatted(fWords[i].c_str());
                    x += w;
                }
            }
            ImGui::EndChild();

            ImGui::Separator();

            // Voice
            static const char* const voices[] = { "Air (alt, mjuk)", "Cicada (baryton)", "Quake (bas)" };
            int voice = (int)(fParams[kParamVoice] + 0.5f);
            if (ImGui::Combo("Röst", &voice, voices, MIDISINGER_NUM_VOICES))
                setParam(kParamVoice, (float)voice);

            slider(kParamGain, "Volym (dB)", -40.f, 12.f, "%.1f");
            slider(kParamFormant, "Formant (klangfärg)", 0.7f, 1.4f, "%.2f");
            slider(kParamPhonemeSpeed, "Konsonanttempo", 0.5f, 2.f, "%.2f");
            slider(kParamVibratoDepth, "Vibrato djup (%)", 0.f, 100.f, "%.0f");
            slider(kParamVibratoRate, "Vibrato hastighet (Hz)", 2.f, 9.f, "%.1f");
            slider(kParamPortamento, "Glidtid (s)", 0.01f, 0.5f, "%.2f");

            checkbox(kParamLegato, "Överlappande noter = samma stavelse glider (melisma)");
            checkbox(kParamResetOnPlay, "Börja om texten när uppspelningen startar");

            ImGui::Separator();
            ImGui::TextWrapped("Tips: ett fristående - håller kvar vokalen på nästa not, t.ex. \"love - -\". Skriv egna uttal inom snedstreck, t.ex. /hEloU/ (X-SAMPA, utan mellanslag). Å, ä och ö ignoreras, så stava svenska ord fonetiskt. "
                               "Röster: OddVoices (CC0, public domain).");
        }
        ImGui::End();
    }

private:
    void setParam(uint32_t index, float value)
    {
        fParams[index] = value;
        editParameter(index, true);
        setParameterValue(index, value);
        editParameter(index, false);
    }

    void slider(uint32_t index, const char* label, float min, float max, const char* fmt)
    {
        if (ImGui::SliderFloat(label, &fParams[index], min, max, fmt))
        {
            if (ImGui::IsItemActivated())
                editParameter(index, true);
            setParameterValue(index, fParams[index]);
        }
        if (ImGui::IsItemDeactivated())
            editParameter(index, false);
    }

    void checkbox(uint32_t index, const char* label)
    {
        bool v = fParams[index] > 0.5f;
        if (ImGui::Checkbox(label, &v))
            setParam(index, v ? 1.f : 0.f);
    }

    void splitWords()
    {
        fWords.clear();
        std::istringstream in(fLyrics);
        std::string w;
        while (in >> w)
            fWords.push_back(w);
    }

    float fParams[kParamCount];
    char fLyrics[16384];
    std::vector<std::string> fWords;
    ResizeHandle fResizeHandle;

    DISTRHO_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MidiSingerUI)
};

UI* createUI()
{
    return new MidiSingerUI();
}

END_NAMESPACE_DISTRHO
