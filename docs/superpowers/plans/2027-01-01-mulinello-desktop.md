# Mulinello desktop (VST3, AU, Standalone) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task.

**Goal:** VST3, AU e Standalone per macOS che riproducono F:Loop e la sua seconda pagina (Telaio), rilasciati come i progetti precedenti.

**Architecture:** DSP in C++ puro sotto `Source/dsp` (testabile senza JUCE); processore JUCE per parametri, trasporto, stato e MIDI; editor JUCE a componenti. Il nastro è immutabile e viene scambiato col thread audio senza allocazioni.

**Tech Stack:** C++17, JUCE 8.0.4, CMake, GitHub Actions (macos-15), pluginval 1.0.4, auval.

**Spec:** `docs/superpowers/specs/2027-01-01-mulinello-design.md` (i valori numerici stanno lì).

## Global Constraints

- `FORMATS VST3 AU Standalone`, `arm64;x86_64`, macOS 11.0, `COMPANY_NAME "Collateral Effects"`, codici `Clfx`/`Muli`, `aufx`.
- Nessuna allocazione, lock bloccante o accesso a file nel thread audio.
- Loop e file importati: al massimo 60 s.
- Release su push a `main` quando la versione in `CMakeLists.txt` non ha ancora un tag.

## Review Focus

1. Progetto riaperto a un'altra frequenza di campionamento: il loop deve suonare alla stessa intonazione e durata.
2. Ingresso mono (traccia mono): si registra e si sente su entrambi i canali.
3. Record, Clear o un campione premuti mentre si sta registrando: niente blocchi, vince l'ultima azione.
4. File importato cortissimo, vuoto o non audio: messaggio, nessun crash né NaN.
5. Blocchi della DAW di 0, 1 o più campioni di quanti dichiarati: nessun crash.

## Review Focus: test

- 1: `stato: loop a 48k ricaricato a 96k, stessa durata` (Task 4)
- 2: `bus mono->stereo registra e suona` (Task 4)
- 3: `clear durante la registrazione lascia il nastro vuoto` (Task 2)
- 4: `nastro di 1 campione: uscita finita` (Task 2), `file non valido rifiutato` (Task 4)
- 5: `blocchi 0, 1, 4096 dopo prepare(512)` (Task 4)

## Tasks

### Task 1: Scheletro e build
**Files:** `CMakeLists.txt`, `.gitignore`, `README.md`, `.github/workflows/build-macos.yml`
**Produces:** target `Mulinello`, `dsp_test`, `processor_test`, `mul_snapshot` (opzioni `MUL_BUILD_*` come in CARTILAGINE, `JUCE_DIR` opzionale).
- [ ] CMake e workflow ricalcati su CARTILAGINE; commit.

### Task 2: Motore del looper
**Files:** `Source/dsp/Tape.h`, `Source/dsp/Looper.h`, `tests/dsp_test.cpp`
**Produces:** `mul::Tape { std::vector<float> l, r; double rate; bool mono; }`; `mul::mixOverdub(const Tape* previous, const Tape& take, size_t offset) -> Tape`; `mul::Looper::prepare(double)`, `setTape(const Tape*, bool keepPhases)`, `setHead(int, const HeadParams&)`, `play()`, `stop()`, `render(Buses&, int n)`, `headFraction(int)`, `needleFraction()`.
- [ ] Test rossi: testina a 1× ripete il nastro identico; reverse legge al contrario; ping-pong ha periodo 2×; speed 0,5 dimezza il passo; pan mono segue la legge a potenza costante; overdub a metà loop somma in posizione e normalizza oltre 1; `nastro di 1 campione: uscita finita`; `clear durante la registrazione lascia il nastro vuoto`.
- [ ] Implementare; test verdi; commit.

### Task 3: Effetti
**Files:** `Source/dsp/{Effects.h,Convolver.h,Scratch.h,Engine.h}`, `tests/dsp_test.cpp`
**Produces:** `PitchShifter`, `HeadDelay`, `Freeze`, `Glitch`, `MasterFilter`, `OutputStage`, `Convolver::setImpulse(const std::vector<float>&)`, `Scratch`; `mul::Engine { prepare(rate, maxBlock); setParams(const Params&); process(const float* inL, const float* inR, float* outL, float* outR, int n); startRecord(size_t frames); ... }`.
- [ ] Test rossi: delay restituisce l'impulso dopo `time` e poi × feedback; pitch +12 raddoppia la frequenza di un seno (±2%); convolutore uguale alla convoluzione diretta (errore < 1e-5); glitch 0 trasparente; filtro a −100 attenua 5 kHz di oltre 40 dB; freeze mantiene il suono dopo che l'ingresso tace; uscita sempre entro ±0,98; drift 0 non cambia i parametri.
- [ ] Portare dai worklet dell'originale con le costanti della spec; verdi; commit.

### Task 4: Processore
**Files:** `Source/PluginProcessor.{h,cpp}`, `Source/Parameters.h`, `tools/processor_test.cpp`
**Produces:** `MulinelloProcessor` con `apvts`; azioni `togglePlay()`, `record()`, `clearLoop()`, `undo()`, `randomize()`, `resetSettings()`, `storeScene(int)`, `recallScene(int)`, `importFile(const juce::File&) -> bool`, `loadSample(int)`, `saveMemory(const juce::File&) -> bool`, MIDI Learn come in CARTILAGINE.
- [ ] Test rossi: record di 3 s poi playback; overdub; undo; morph 0/100 = scene A/B; CC appreso comanda un parametro e Play; stato salvato e ricaricato; `stato: loop a 48k ricaricato a 96k, stessa durata`; `bus mono->stereo registra e suona`; `blocchi 0, 1, 4096 dopo prepare(512)`; `file non valido rifiutato`; in battute la registrazione parte sulla battuta.
- [ ] Implementare; verdi; commit.

### Task 5: Telaio
**Files:** `Source/dsp/Weave.h`, `Source/TelaioPlayer.{h,cpp}`, `tests/weave_ref.h`, `tools/make_refs.js`, `resources/weave/*.wav`
**Produces:** `mul::weave(const std::vector<float>& mono, double rate, const WeavePatch&) -> std::array<std::vector<float>,2>`.
- [ ] Render di riferimento dall'originale con Node (6 casi, Texture e Rhythm); test rosso: differenza massima < 2e-4 sui campioni di controllo.
- [ ] Port riga per riga (chiamate casuali in sequenza esplicita); rendering su thread a parte, dissolvenze ed evoluzione per ciclo; test del processore: genera, suona, segue il tempo, invia al looper; commit.

### Task 6: Interfaccia
**Files:** `Source/ui/{Theme.h,Widgets.h,LoopPage.{h,cpp},TelaioPage.{h,cpp}}`, `Source/PluginEditor.{h,cpp}`, `tools/snapshot.cpp`
- [ ] Due pagine, grafica chiara a rilievo, ridimensionabile; screenshot delle due pagine controllati a occhio; commit.

### Task 7: Consegna
**Files:** `scripts/installa.command`, `README.md`, `docs/manuale/*`, `screenshot.png`
- [ ] README, installatore, manuale PDF; CI verde su GitHub (test, pluginval livello 7 VST3 e AU, auval); merge su `main` e release v1.0.0.
