# Mulinello: documento di progetto

Nome provvisorio. Effetto audio Collateral Effects tratto dall'app web "F:Loop · Time Sampler" (versione 1.17), ideata da un amico. Proposta approvata il 1° gennaio 2027. I punti segnati **(scelta mia)** sono decisioni prese scrivendo questo documento: vanno controllati.

## Scopo

Portare F:Loop nella DAW e sul telefono, fedele nel suono, con quello che a un plugin serve e alla versione web manca.

## Obiettivi

- VST3, AU e applicazione standalone per macOS (universal), distribuiti come i progetti precedenti: release su GitHub, installatore, manuale PDF.
- App per iPhone per uso personale, senza App Store.
- Le due pagine dell'originale, F:Loop e Weaver, con lo stesso comportamento.
- Audio e impostazioni salvati nel progetto.

## Non obiettivi

- App Store, TestFlight pubblico, Windows, Linux (come rilascio), Android.

## Da evitare

- Un suono che non si riconosce come quello dell'originale.
- Una release pubblica con nomi o materiale di terzi senza permesso. "Weaver" è il nome di un prodotto Fieldtone: nel plugin la seconda pagina avrà un altro nome **(scelta mia: "Telaio")**.

## Vincoli

- JUCE 8, CMake, C++17; `FORMATS VST3 AU Standalone` (più AUv3 per iOS).
- Come CARTILAGINE: GitHub Actions su macOS, test del DSP senza JUCE, `pluginval` livello 7, `auval`, firma ad-hoc, `Installa <NOME>.command`.
- Nessuna allocazione, blocco o accesso a file nel thread audio.

## Approcci considerati

1. **Riscrittura nativa in C++/JUCE (scelto).** DSP e interfaccia rifatti. Più lavoro, ma automazione, sincronia, salvataggio nel progetto e AUv3 funzionano come ci si aspetta.
2. **La pagina web dentro una WebView.** Rapido e identico alla vista, ma l'audio della DAW andrebbe fatto passare tra JUCE e Web Audio, con latenza e fragilità, soprattutto in AUv3.
3. **Solo app web aggiunta alla Home dell'iPhone.** Esiste già, ma non dà plugin.

## Comportamento dell'originale da riprodurre

### F:Loop

**Campioni.** I 12 campioni dell'originale si possono includere e pubblicare (confermato il 1° gennaio 2027).

**Nastro.** Loop stereo di 3, 6 o 9 s. Registrazione, poi sovraincisioni allineate alla lancetta, con dissolvenze di 5 ms; se la somma supera il fondo scala il loop viene normalizzato. Importazione di file. Cancella, annulla.

**Quattro testine.**

| Parametro | Campo | Predefinito (testine 1, 2, 3, 4) |
|---|---|---|
| Speed | 0,125 a 3× (passo 0,005) | 0,75; 0,4; 0,5; 1 |
| Level | 0 a 1 | 0,72; 0,48; 0,42; 0,34 |
| Pan | −1 a 1 | 0 |
| Pitch | −12 a +12 semitoni | 0 |
| Ping-pong | acceso/spento | solo la 4 |
| Mute | acceso/spento | spento |
| Delay | acceso/spento | spento |
| Delay Time | 20 a 1500 ms (passo 5) | 375 |
| Feedback | 0 a 0,85 | 0,35 |

- Delay: dopo il pitch, prima del livello, ritorno a 0,4; al cambio di tempo si fa una dissolvenza di 10 ms tra le due letture, senza piegare il tono.
- Pitch: due letture in un grano di 100 ms, sfasate di mezzo grano, finestra di Hann, ritardo minimo 3 ms.

**Master.**
- Level 0 a 1 (0,75).
- Reverb 0 a 1: ritorno ×1,35; convoluzione con rumore di 3,5 s, attacco 40 ms, inviluppo (1 − t/T)³.
- Shimmer 0 a 1: ritorno ×0,65; una copia di ogni testina al doppio della velocità dentro un riverbero di 2,4 s.
- Glitch 0 a 1: grani di 62,5 ms a gruppi di 8; gli ultimi 1 + ⌊5·g⌋ ripetono, mix g, bordi di 4 ms.
- Filter da −100 a +100: a sinistra passa-basso da 20 kHz a 120 Hz, a destra passa-alto da 30 Hz a 6,5 kHz, legge esponenziale.
- Reverse.
- Ordine: testine e riverberi, filtro, freeze, livello, glitch, compressore (soglia −24 dB, ginocchio 30, rapporto 12, attacco 3 ms, rilascio 250 ms), +3 dB con ginocchio morbido (0,85, tetto 0,98). Il compressore del browser non è documentato al campione: va tarato a confronto.

**Gesti.**
- Scratch trascinando il piatto. A mano ferma il nastro avanza a 0,22×; al rilascio torna in velocità in 0,5 s. Volume 0,8 × min(1, movimento), inseguimento 9 ms.
- Freeze tenuto premuto: storia di 0,42 s, grani di 124 ms ogni 62 ms, posizioni con la sezione aurea, attacco 36 ms, rilascio 180 ms.
- Drift 0 a 100: per la testina i (da 0), con d = drift/100: velocità ×(1 + 0,037·d·sin(t(0,31 + 0,037i) + 1,85i)); pan + 0,42·d·sin(t(0,49 − 0,043i) + 1,85i + 1,2); (l'originale aggiunge anche pitch + 0,21·d·sin(0,61t + 1,85i + 0,64): tolto nella 1.0.2, a tratti raddoppiava i colpi); reverb + 0,16·d·sin(0,28t + 0,85).
- Scene A e B: tenere premuto salva, toccare richiama, il cursore sfuma (i valori continui si interpolano, gli interruttori scattano a metà). La B iniziale: reverb 0,55, shimmer 0,33, glitch 0,09, filtro −18, drift 34; velocità 0,5/0,4/0,625/1; pan −0,6/0,58/−0,25/0,26; pitch 0/−12/+7/0; ping-pong sulle testine 2 e 4.
- Random: sceglie per ogni testina tra speed {.35 .4 .5 .625 .75 .875 1}, level {.36 .44 .53 .63 .72 .79}, pan {±.82 ±.6 ±.38 ±.16}, pitch {−12 −7 −5 −2 0 2 5 7 12}, direzioni; reverb {.15 .28 .42 .55 .7 .84}, glitch {0 .11 .2 .29 .41 .54}, shimmer {0 .13 .25 .38 .52 .65}. Annullabile (fino a 12 passi).
- "30": salva in WAV stereo gli ultimi 30 s dell'uscita.
- Reset, doppio clic per il valore predefinito, regolazione fine.

### Telaio (la pagina Weaver)

- Sorgente mono di 2 s: ingresso, file (con scelta del tratto) o campione.
- Genera un loop a tre voci. **Texture**: 8 s, grani allungati e sovrapposti più ping-pong. **Rhythm**: 4 battute, colpi tagliati, swing casuale.
- Manopola: ogni giro o tiro di dado è un nuovo intreccio (seme casuale, densità tra 0,14 e 0,91); tutta a sinistra cancella, uscendo dallo zero registra.
- Drift (54%), Space (36%), Level (75%). Il loop evolve a ogni giro. Dissolvenza tra un intreccio e l'altro.
- Salva WAV, invia un giro a F:Loop, riascolta l'originale.
- L'algoritmo si porta riga per riga, con lo stesso generatore casuale. I test confrontano il C++ con render di riferimento fatti dall'originale. Il rendering gira in un thread a parte.

## Quello che si aggiunge

**Nel plugin (scelte mie dove indicato).**
- Registra dall'ingresso della traccia.
- L'ingresso passa in uscita (Thru): acceso nel plugin, spento in standalone e iPhone per evitare il feedback **(scelta mia)**.
- Lunghezza del loop: secondi (3, 6, 9 e oltre, fino a 60) oppure battute (1, 2, 4, 8, 16) sul tempo della DAW; in battute la registrazione parte sulla battuta **(scelta mia)**.
- Delay Time anche in figure musicali. Telaio segue il tempo della DAW; in standalone resta il clock MIDI.
- Opzione per seguire Play e Stop della DAW, spenta di serie **(scelta mia)**.
- Tutti i comandi automatizzabili; MIDI Learn e scelta della porta MIDI come in CARTILAGINE.
- Loop, sorgente di Telaio, scene e mappature salvati nel progetto (audio compresso senza perdita) **(scelta mia)**.

**Suono, dopo la versione fedele.** Pitch shifter e riverberi più puliti, con un interruttore "originale" per tornare al suono di partenza **(scelta mia)**.

**Interfaccia.** Stessa grafica chiara a rilievo. Una colonna su iPhone; su computer piatto a sinistra, master e testine a destra. Le quattro testine possono stare tutte visibili su computer **(scelta mia)**.

## iPhone

**In attesa** (decisione del 1° gennaio 2027): per ora solo VST3, AU e standalone per macOS.

- Standalone iOS e AUv3 dallo stesso codice.
- Il committente non ha Xcode: l'`.ipa` non firmato lo compila GitHub Actions e si installa con SideStore (VPN WireGuard, prima installazione con iloader da computer).
- Firma con un secondo Apple ID gratuito: 7 giorni, 3 app attive compreso SideStore, 10 App ID a settimana.
- Nessun `.ipa` nelle release pubbliche **(scelta mia)**. Gli artefatti di Actions di un repository pubblico restano scaricabili da chi è collegato a GitHub.
- Da verificare: AUv3 con account gratuito e firma di SideStore.

## Ordine dei lavori **(scelta mia)**

1. F:Loop fedele: motore, test, interfaccia, salvataggio nel progetto, build e release.
2. Telaio.
3. Sincronia al tempo, loop lunghi, MIDI Learn.
4. Suono migliorato, manuale PDF.
5. iPhone.

## Aperto

- Il nome.

## Lasciato a chi costruisce

Struttura delle classi, disegno dei componenti grafici, interpolazione, formato interno dello stato, soglie dei test.

## Revisione 1.0.2: fedeltà al nastro

Richiesta dopo le prove su Mac: nessun artefatto, suono il più possibile vicino a nastri veri.
Dove questa sezione contraddice quanto sopra, vale questa.

- Pitch di una testina: velocità × 2^(semitoni/12), non più intonazione a grani (raddoppiava i colpi).
- Lettura del nastro a banda limitata (sinc finestrata), anche nello scratch e nello shimmer.
- La velocità raggiunge il valore voluto con una costante di tempo di 60 ms; a play parte già a regime.
- Drift: varia velocità, pan e reverb.

