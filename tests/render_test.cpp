// Offline test host: loads MidiSinger.clap, plays a melody, writes a WAV.
// Build: g++ -std=c++17 -I third_party/dpf/distrho/src tests/render_test.cpp -ldl -o render_test
#include "clap/entry.h"
#include "clap/plugin-factory.h"
#include "clap/ext/params.h"
#include "clap/events.h"
#include <dlfcn.h>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <thread>
#include <vector>

static const void* hostGetExt(const clap_host*, const char*) { return nullptr; }
static void hostNoop(const clap_host*) {}

struct EvList { std::vector<clap_event_note> ev; clap_event_param_value param {}; bool hasParam = false; };
static uint32_t inSize(const clap_input_events* l) { auto* e = (EvList*)l->ctx; return e->ev.size() + (e->hasParam ? 1 : 0); }
static const clap_event_header* inGet(const clap_input_events* l, uint32_t i)
{
    auto* e = (EvList*)l->ctx;
    if (e->hasParam) { if (i == 0) return &e->param.header; --i; }
    return &e->ev[i].header;
}
static bool outPush(const clap_output_events*, const clap_event_header*) { return true; }

static void writeWav(const char* path, const std::vector<float>& s, int sr)
{
    FILE* f = std::fopen(path, "wb");
    const uint32_t dataBytes = s.size() * 2, riff = 36 + dataBytes, fmtLen = 16, rate = sr, byteRate = sr * 2;
    const uint16_t pcm = 1, ch = 1, align = 2, bits = 16;
    std::fwrite("RIFF", 1, 4, f); std::fwrite(&riff, 4, 1, f); std::fwrite("WAVEfmt ", 1, 8, f);
    std::fwrite(&fmtLen, 4, 1, f); std::fwrite(&pcm, 2, 1, f); std::fwrite(&ch, 2, 1, f);
    std::fwrite(&rate, 4, 1, f); std::fwrite(&byteRate, 4, 1, f); std::fwrite(&align, 2, 1, f);
    std::fwrite(&bits, 2, 1, f); std::fwrite("data", 1, 4, f); std::fwrite(&dataBytes, 4, 1, f);
    for (float x : s) { int16_t v = (int16_t)std::lround(std::fmax(-1.f, std::fmin(1.f, x)) * 32767); std::fwrite(&v, 2, 1, f); }
    std::fclose(f);
}

int main(int argc, char** argv)
{
    if (argc < 3) { std::printf("usage: %s plugin.clap out.wav\n", argv[0]); return 1; }
    void* lib = dlopen(argv[1], RTLD_NOW);
    if (!lib) { std::printf("dlopen: %s\n", dlerror()); return 1; }
    auto* entry = (const clap_plugin_entry*)dlsym(lib, "clap_entry");
    entry->init(argv[1]);
    auto* factory = (const clap_plugin_factory*)entry->get_factory(CLAP_PLUGIN_FACTORY_ID);
    const clap_plugin_descriptor* desc = factory->get_plugin_descriptor(factory, 0);
    std::printf("plugin: %s\n", desc->name);

    clap_host host {};
    host.clap_version = CLAP_VERSION;
    host.name = "render_test"; host.vendor = "test"; host.url = ""; host.version = "1";
    host.get_extension = hostGetExt;
    host.request_restart = hostNoop; host.request_process = hostNoop; host.request_callback = hostNoop;

    const clap_plugin* p = factory->create_plugin(factory, &host, desc->id);
    p->init(p);
    const int sr = 48000, block = 256;
    p->activate(p, sr, 1, block);
    p->start_processing(p);
    auto* params = (const clap_plugin_params*)p->get_extension(p, CLAP_EXT_PARAMS);

    std::vector<float> L(block), R(block);
    float* chans[2] = { L.data(), R.data() };
    clap_audio_buffer out {}; out.data32 = chans; out.channel_count = 2;
    EvList evs; clap_input_events in { &evs, inSize, inGet }; clap_output_events outEv { nullptr, outPush };
    clap_process proc {}; proc.frames_count = block; proc.audio_outputs = &out; proc.audio_outputs_count = 1;
    proc.in_events = &in; proc.out_events = &outEv; proc.steady_time = -1;

    auto statusOf = [&]() {
        double v = -1;
        for (uint32_t i = 0; i < params->count(p); ++i) {
            clap_param_info info; params->get_info(p, i, &info);
            if (std::strcmp(info.name, "Status") == 0) params->get_value(p, info.id, &v);
        }
        return v;
    };

    if (argc > 3) {
        for (uint32_t i = 0; i < params->count(p); ++i) {
            clap_param_info info; params->get_info(p, i, &info);
            if (std::strcmp(info.name, "Voice") == 0) {
                evs.param.header.size = sizeof(evs.param); evs.param.header.type = CLAP_EVENT_PARAM_VALUE;
                evs.param.header.space_id = CLAP_CORE_EVENT_SPACE_ID;
                evs.param.param_id = info.id; evs.param.note_id = -1; evs.param.port_index = -1;
                evs.param.channel = -1; evs.param.key = -1; evs.param.value = std::atof(argv[3]);
                evs.hasParam = true;
            }
        }
        p->process(p, &proc);
        evs.hasParam = false;
    }
    for (int t = 0; t < 200; ++t) {
        p->process(p, &proc);
        if (statusOf() == 1 || statusOf() == 2) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    std::printf("status: %.0f (1 = ready, 2 = missing files)\n", statusOf());
    p->process(p, &proc); // pick up compiled lyrics

    // Melody: (midi note, start beat, length beats) at 100 bpm
    const int mel[][3] = { {60,0,1},{62,1,1},{64,2,1},{65,3,1},{67,4,2},{65,6,1},{64,7,1},{62,8,1},{60,9,1},
                           {64,10,1},{67,11,2},{72,13,2} };
    const int n = sizeof(mel) / sizeof(mel[0]);
    const double spb = 60.0 / 100.0;
    const long total = (long)((16) * spb * sr);
    std::vector<float> render;
    struct E { long t; bool on; int key; };
    std::vector<E> events;
    for (int i = 0; i < n; ++i) {
        events.push_back({ (long)(mel[i][1] * spb * sr), true, mel[i][0] });
        events.push_back({ (long)((mel[i][1] + mel[i][2]) * spb * sr) - sr / 50, false, mel[i][0] });
    }
    for (long pos = 0; pos < total; pos += block) {
        evs.ev.clear();
        for (auto& e : events) {
            if (e.t >= pos && e.t < pos + block) {
                clap_event_note ne {};
                ne.header.size = sizeof(ne); ne.header.time = (uint32_t)(e.t - pos);
                ne.header.space_id = CLAP_CORE_EVENT_SPACE_ID;
                ne.header.type = e.on ? CLAP_EVENT_NOTE_ON : CLAP_EVENT_NOTE_OFF;
                ne.note_id = -1; ne.port_index = 0; ne.channel = 0; ne.key = e.key; ne.velocity = 0.8;
                evs.ev.push_back(ne);
            }
        }
        p->process(p, &proc);
        render.insert(render.end(), L.begin(), L.end());
    }
    float peak = 0; double rms = 0;
    for (float x : render) { peak = std::fmax(peak, std::fabs(x)); rms += x * x; }
    std::printf("samples: %zu peak: %.3f rms: %.4f\n", render.size(), peak, std::sqrt(rms / render.size()));
    writeWav(argv[2], render, sr);
    p->stop_processing(p); p->deactivate(p); p->destroy(p); entry->deinit();
    return 0;
}
