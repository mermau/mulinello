# Collateral Effects MULINELLO: looper a quattro testine (VST3 / AU / Standalone)

Plugin in C++17 con JUCE 8. Un nastro registra un loop, quattro testine lo rileggono ciascuna alla sua
velocità e intonazione; una seconda pagina, il **Telaio**, parte da due secondi di suono e ne intreccia
un loop che cambia a ogni giro. Nasce da *F:Loop · Time Sampler*, un'app web ideata da un amico.

![MULINELLO](screenshot.png)

Il manuale d'uso è in [docs/manuale/MULINELLO-Manuale-d-uso.pdf](docs/manuale/MULINELLO-Manuale-d-uso.pdf)
ed è incluso nello zip di ogni release (si rigenera con `python3 docs/manuale/build.py`).

## Installazione (macOS 11 o successivo, Apple Silicon e Intel)

1. Scarica `MULINELLO-macOS.zip` dalle release del repository ed estrailo.
2. La build è firmata ad-hoc, non notarizzata. Togli la quarantena:

   ```bash
   xattr -dr com.apple.quarantine ~/Downloads/MULINELLO
   ```
3. Doppio clic su **Installa MULINELLO.command** (chiede la password di amministratore).
4. Riavvia la DAW. In Logic Pro è tra gli **Audio FX** Audio Units di Collateral Effects; in Ableton Live
   è un effetto audio. L'applicazione autonoma è in `/Applications`.

Al primo avvio dell'applicazione macOS chiede il permesso per il microfono: serve per registrare.

## F:Loop

- **Registra** (cerchio rosso): il primo passaggio crea il loop, i successivi sovraincidono. Premuto di
  nuovo durante la ripresa, la annulla.
- **Lunghezza** (prima della prima registrazione): 3, 6, 9, 15, 30, 60 secondi oppure 1, 2, 4, 8, 16 battute
  sul tempo della DAW. In battute, con la DAW in movimento, la ripresa parte sulla battuta successiva.
- **Importa** un file (anche trascinandolo sulla finestra) o scegli uno dei **12 campioni**.
- **Piatto**: trascinalo per fare scratch.
- **Quattro testine**: direzione (avanti o ping-pong), mute, velocità (0,125–3×), livello, pan, pitch
  (±12 semitoni), delay con tempo libero o a figure musicali e feedback.
- **Master**: livello, reverb, shimmer, glitch, filtro (a sinistra passa-basso, a destra passa-alto),
  reverse, freeze (tenuto premuto), drift.
- **Scene A e B**: un tocco richiama, una pressione lunga salva, il cursore sfuma da una all'altra.
- **Random** (le carte) rimescola testine ed effetti. **Annulla** riporta indietro.
- **"30"** salva in WAV gli ultimi 30 secondi di quello che è uscito.

Doppio clic su un cursore per il valore di fabbrica; Cmd + trascinamento per regolarlo fine.

## Telaio

Scegli la sorgente (ingresso, file, suono dimostrativo, campione o il loop di F:Loop) e gira la manopola:
ogni giro è un nuovo intreccio. Tutta a sinistra cancella; uscendo dallo zero registra 2 secondi.
**Texture** dà un loop di 8 secondi, **Rhythm** 4 battute sul tempo della DAW, del clock MIDI o del
cursore Tempo. **Send to F:Loop** porta un giro sul nastro.

Aprendo il Telaio si ferma F:Loop, e viceversa.

## Opzioni (ingranaggio)

- **Ingresso in uscita (Thru)**: acceso nel plugin, spento nell'applicazione per evitare i fischi.
- **Segui Play e Stop della DAW**: spento di serie.
- **Ingresso MIDI**: *Dalla DAW*, oppure una porta che il plugin apre da sé (se c'è una KeyLab viene
  scelta da sola).

## MIDI

Clic destro su un comando, **MIDI Learn**, poi muovi il controllo. Esc annulla. Di fabbrica:

| CC | Comando |
|---|---|
| 74, 71, 76, 77 | livello delle testine I, II, III, IV |
| 93 | reverb |
| 18 | shimmer |
| 19 | filtro |
| 16 | drift |
| 64 (pedale) | freeze, finché è premuto |

Loop, sorgente del Telaio, scene e mappature MIDI si salvano nel progetto della DAW.

## Compilare

```bash
cmake -B build -G Xcode
```

```bash
cmake --build build --config Release --parallel
```

Senza `-DJUCE_DIR=...` JUCE 8.0.4 viene scaricato. Test del motore: `./build/Release/dsp_test`. Test del
processore: configura con `-DMUL_BUILD_PROCESSOR_TEST=ON`. Screenshot e icona: `-DMUL_BUILD_SNAPSHOT=ON`,
poi `mul_snapshot <cartella>`.

La release si crea da sola quando si fa push su `main` con una versione in `CMakeLists.txt` che non ha
ancora un tag.
