# Midi Singer

En sångsyntes-plugin (VST3, AU och CLAP) för FL Studio. Du skriver en sångtext i pluginens fönster, ritar noter i Piano roll, och pluginen sjunger texten: en stavelse per not.

Ljudet kommer från [OddVoices](https://gitlab.com/oddvoices/oddvoices), en sångmotor under Apache-2.0 vars tre inspelade sångröster är public domain (CC0 1.0). Uttalet hämtas ur CMU Pronouncing Dictionary (BSD-2). Allt får användas fritt, även kommersiellt.

## Installera i FL Studio (Windows)

1. Kopiera hela mappen `MidiSinger.vst3` till `C:\Program Files\Common Files\VST3\`.
   Mappen innehåller både själva pluginen och mappen `Contents\Resources` med röster och ordbok. Flytta inte isär dem.
2. Öppna FL Studio och välj **Options > Manage plugins > Find installed plugins**.
3. Stjärnmärk **Midi Singer** i listan, så syns den under *Add* i Channel rack.
4. Lägg till Midi Singer i Channel rack och öppna pluginens fönster.

## Installera i FL Studio (Mac)

1. Kopiera `MidiSinger.vst3` till `~/Library/Audio/Plug-Ins/VST3/` (och gärna `MidiSinger.component` till `~/Library/Audio/Plug-Ins/Components/`).
   Mappen `~/Library` är dold: i Finder väljer du **Gå > Gå till mapp...** och klistrar in sökvägen.
2. Pluginen är inte signerad av Apple, så macOS kan blockera den. Öppna Terminal och kör:
   ```sh
   xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/VST3/MidiSinger.vst3 ~/Library/Audio/Plug-Ins/Components/MidiSinger.component
   ```
3. Öppna FL Studio och välj **Options > Manage plugins > Find installed plugins**, och stjärnmärk **Midi Singer**.

(CLAP-varianten `MidiSinger.clap` behöver en mapp `MidiSinger-resources` bredvid sig med samma innehåll som `Resources`.)

## Så använder du den

1. Skriv texten i textrutan och klicka **Använd texten** (eller klicka utanför rutan).
2. Rita noter i Piano roll. Varje ny not sjunger nästa stavelse. Ord med flera stavelser delas upp automatiskt, så "singing" tar två noter.
3. Skriv ett fristående **`-`** i texten för att hålla kvar föregående vokal på nästa not, utan ny stavelse. `love - -` sjunger "love" över tre noter och glider mellan tonhöjderna. Är pausen före en `-`-not lång hålls vokalen tyst tills noten kommer.
4. Låt två noter **överlappa** för att glida vidare på samma stavelse (melisma). Det går att stänga av.
5. Texten börjar om från början när du trycker Play. När texten tar slut börjar den om.
6. Ordet som sjungs just nu lyser gult i förhandsvisningen.

### Reglage

| Reglage | Vad det gör |
|---|---|
| Röst | Air (mjuk alt), Cicada (ljus baryton), Quake (djup bas) |
| Volym | Utnivå i dB |
| Formant | Klangfärg. Högre låter ljusare och mindre, lägre låter mörkare och större |
| Konsonanttempo | Hur snabbt konsonanterna uttalas |
| Vibrato djup / hastighet | Vibratots styrka och fart |
| Glidtid | Hur snabbt tonhöjden glider mellan noter |

Alla reglage kan automatiseras i FL Studio.

## Språk och uttal

Rösterna är inspelade på amerikansk engelska, så engelska texter fungerar bäst. Ord som saknas i ordboken gissas fram bokstav för bokstav. Å, ä och ö ignoreras.

För svenska ord eller exakt uttal skriver du ljuden inom snedstreck i X-SAMPA, utan mellanslag. Exempel: `/hEloU/` ger "hello" och `/jAg/` ger ungefär "jag". Vanliga tecken:

| X-SAMPA | Ljud som i |
|---|---|
| `A` | f**a**r |
| `E` | l**e**t |
| `I` | b**i**t |
| `i` | s**ee** |
| `u` | n**ew** |
| `U` | l**oo**k |
| `oU` | d**oe** |
| `eI` | h**ay** |
| `aI` | l**ie** |
| `@` | c**u**b |
| `S` | **sh** |
| `tS` | **ch** |
| `N` | si**ng** |

Hela tabellen finns i [OddVoices usage.md](https://gitlab.com/oddvoices/oddvoices/-/blob/develop/docs/usage.md#phonetic-entry).

## Begränsningar

- Pluginen är enstämmig (en röst åt gången). Lägg flera instanser för stämmor.
- Startar du uppspelning mitt i låten börjar texten ändå från första stavelsen. Klicka **Börja om från första stavelsen** eller starta från början av mönstret.
- Pitch bend används inte än.

## Bygga från källkod

Kräver CMake och en C++17-kompilator.

```sh
# Windows-version från Linux (MinGW-w64)
cmake -S . -B build-win -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-w64.cmake -DCMAKE_BUILD_TYPE=Release
cmake --build build-win -j

# Eller direkt på Windows med Visual Studio
cmake -S . -B build
cmake --build build --config Release
```

Röstfilerna (`resources/voices/*.voice`) skapas ur OddVoices inspelningar med deras verktyg `oddvoices-compile`.

## Licenser

- Midi Singer: Apache-2.0
- OddVoices (kod, `third_party/oddvoices`): Apache-2.0, Copyright (c) 2021 Nathan Ho. Ändring: `Synth::getPitch()` tillagd.
- OddVoices röster: CC0 1.0 (public domain)
- CMU Pronouncing Dictionary: BSD-2-Clause, Carnegie Mellon University
- DPF (DISTRHO Plugin Framework): ISC
- Dear ImGui: MIT
