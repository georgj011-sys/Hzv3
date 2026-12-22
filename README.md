# Glizzarine Harmonizer

Live-Harmonizer: Du singst ins Mikro und spielst auf dem Keyboard Akkorde. Jede gedrückte Taste wird zu einer eigenen Stimme aus deiner Stimme, genau auf der Tonhöhe der Taste (wie bei Jacob Collier).

## Bauen (GitHub Actions)

1. Neues GitHub-Repository anlegen, z. B. `GlizzarineHarmonizer`.
2. Alle Dateien hochladen. `build.yml` muss in `.github/workflows/build.yml` liegen.
3. Unter **Actions** läuft der Build automatisch. Am Ende bei **Artifacts** `GlizzarineHarmonizer-Windows` herunterladen.
4. Darin sind zwei Sachen:
   - `VST3/Glizzarine Harmonizer.vst3`: nach `C:\Program Files\Common Files\VST3\` kopieren
   - `Standalone/Glizzarine Harmonizer.exe`: läuft ohne DAW

## Schnellster Test: Standalone

1. `Glizzarine Harmonizer.exe` starten, oben auf **Options → Audio/MIDI Settings**.
2. Audio-Gerät: dein Interface (am besten **ASIO**), Eingang = Mikro-Kanal, Ausgang = Kopfhörer.
3. Unter **Active MIDI inputs** die KeyLab anhaken.
4. Singen und Akkorde spielen.

## In Cakewalk Sonar

1. **Treiber:** Edit → Preferences → Audio → Playback and Recording → Driver Mode **ASIO**. Notfalls WASAPI Exclusive, nicht Shared (zu viel Verzögerung). Puffer klein (64–128 Samples).
2. **Gesangsspur:** Audiospur anlegen, Eingang = Mikro, **Input Echo** (Monitoring) an.
3. In die FX-Box dieser Spur **Glizzarine Harmonizer** einfügen.
4. **Keyboard-Spur:** MIDI-Spur anlegen, Eingang = KeyLab.
5. Den **Ausgang** der MIDI-Spur auf **Glizzarine Harmonizer** stellen. MIDI-fähige Effekte erscheinen dort in der Ausgangs-Liste.
6. Auch bei der MIDI-Spur **Input Echo** an, dann singen und spielen.

## Neu in v3.0

- **Neuer Look, gleiche Anordnung.** Alles sitzt, wo es war, aber flach und modern: klare Schrift, Werte als Bogen um den Regler, warmes Anthrazit, ein Goldton.
- **Weniger Schwellen: Regler Steady** (Seite MIX, erste Box). Gleicht laute und leise Momente deines Gesangs aus. Leises bleibt leiser, nur nicht mehr so extrem. 0 = wie früher.
- **Ausklang steht zuerst und sinkt dann**, statt sofort abzufallen.
- **Weniger Roboter:** Jede Stimme spricht einen Moment (4 bis 24 ms) später als die nächste, folgt mehr deiner eigenen Tonbewegung und wiederholt keinen Zyklus mehr exakt gleich.
- **Deine Stimme leiser:** My Voice ist bei jeder Reglerstellung leiser als vorher. S-Laute und Atem (Consonants) sind ab Werk weniger, die Stimmen klingen weniger nach dir (Character).
- **Wichtig bei alten Projekten:** Sie behalten ihre gespeicherten Werte. Für die neuen Einstellungen das Preset neu laden und My Voice auf 0 stellen.

## Neu in v2.9

- **Eine Taste = genau dieser Ton.** Voicing, Octave Down, Swell und Shimmer kommen erst ab zwei verschiedenen Tönen dazu. Wer es auch bei einer Taste groß will: PLAY → You play → **One key** → Big (auch auf MIX). Beim Arp gilt das nicht.
- **Töne bauen sich auf.** Was klingt, klingt weiter, wenn du Töne dazuspielst. Chord Glide nimmt einem gehaltenen Ton nicht mehr die Stimme weg, mit Pedal bleibt alles stehen. Klingt noch etwas nach, spielt eine neue Taste mit demselben Klang mit, auch ohne Singen. Klingt nichts mehr, bleibt sie stumm.
- **Neue Seite MIX.** Oben: Attack, Ring Time, Release und Glide mit einer Kurve. Unten die ganze Endkette von links nach rechts: Voices, Space, EQ, Smooth (nimmt Schärfe weg), Glue (hält alles zusammen), Stereo, Output mit Anzeige.
- **Pad Rise neu.** Gedrückt halten: Aus dem, was du gerade singst und spielst, wird ein Anstieg (zwei Takte bis oben). Loslassen: Der Klang zerplatzt im Songtempo in Stücke: ganz, rückwärts, wiederholt, langsamer werdend, eine Oktave höher. Kein Rauschen mehr. Je länger gehalten, desto größer.
- **Stereo schmaler:** Es soll ein Instrument neben anderen sein. Der Bass bleibt immer in der Mitte.
- **Ausklang ruhiger**, Ring Time steht jetzt auf 6 s.

## Neu in v2.8

- **Akkorde klingen sauber aus.** Losgelassene Tasten hören das Mikro nicht mehr: Atem, das nächste Wort oder Raumgeräusch laufen nicht mehr durch den ausklingenden Akkord. Er behält seinen eigenen Klang, wird leiser und dabei etwas weicher.
- **Ring Out ist bei neuen Instanzen an** („Held notes“). Gehaltene Akkorde klingen weiter, wenn du aufhörst zu singen; nur ein echter gesungener Ton übernimmt wieder. **Ring Time** ganz auf = der Akkord bleibt stehen, bis du loslässt. Alte Projekte behalten ihre Einstellung (VOICE → Ring Out).
- **Ausklang lebendiger:** Er wandert langsam durch das zuletzt Gesungene, statt eine Schwingung zu wiederholen. Kommt ein neuer Akkord, macht der alte schneller Platz.
- **Stereo:** Tiefe Töne bleiben in der Mitte, egal welche Taste zuerst kommt. Höhere öffnen sich zu den Seiten.
- **EQ:** weniger Mulm um 330 Hz, etwas mehr Deutlichkeit um 1,8 kHz. Chorus ist im Grundklang fast aus.

## Neu in v2.7

- **Klarere Stimmen:** Deine Stimmzyklen werden genau aufeinander ausgerichtet, und am Wortende blendet der Klang weich aus, statt zwischen Live-Stimme und gehaltenem Klang hin- und herzuschalten (das war der "Shutter"). Jede Stimme bewegt sich eigenständig. Tiefe Noten behalten ihren Bass.
- **Atem und S-Laute** sind weicher, längere Atemgeräusche treten zurück.
- **Dynamik bleibt:** Voice Clean und Leveling (neuer Standard 15 %) gleichen viel weniger aus. Leise bleibt leise.
- **Eine Taste = ein Ton:** Harmony Swell fügt bei einer oder zwei Tasten nur noch Oktaven hinzu. None und Septime kommen erst ab einem Dreiklang, passend zum echten Grundton.
- **MIDI-Learn bleibt:** Zuweisungen (Regler und Pads) gelten in jeder neuen Instanz und bei jedem Preset, und werden in eigenen Presets mitgespeichert. Datei: `Dokumente/Glizzarine Presets/MIDI Learn.xml`.
- **Räder** (Seite AT & VEL): Pitch-Bend 1 bis 12 Halbtöne, Mod-Rad wahlweise Vibrato, Chorus, Filter oder Space. Die Anzeige zeigt, ob die Räder ankommen.

## Neu in v2.6

- **Neue Oberfläche "Kette":** dunkles Braun und Gold, klassische Schrift. Die neue erste Seite **PLAY** zeigt das ganze Plugin als eine Leitung: links das Mikro und **You sing** (Pegel, Gate-Marke, Ton, Stimmung), rechts **You play** (Akkordname, Tasten), in der Mitte das **G** (Hauptregler Harmonies, leuchtet mit Pegel und jedem neuen Akkord). Danach laufen die Stationen bis **Out**: die 8 WEIRD-Effekte als Elfenbein-Züge 1–8, Echo, Reverb, Output.
- **Bedienung:** Zug anklicken = an/aus, hoch/runter ziehen = wie viel, Rechtsklick = MIDI-Learn. Jede Station (auch You sing, You play und das G) zeigt darunter ihre Einstellungen. Unten steht immer eine Hilfe-Zeile zu dem, was unter der Maus ist.
- **Live**-Knopf oben = Low Latency an/aus. Die alte MAIN-Seite heißt jetzt **KEYLAB**, alle anderen Seiten sind geblieben. Alle Regler, Presets und MIDI-Learn-Zuweisungen bleiben gleich.
- `logo.png` muss neben `CMakeLists.txt` liegen (wird ins Plugin eingebaut).

## Neu in v2.5

- **Voice Clean** (VOICE, Standard 60 %): macht deine Stimme gleichmäßig und aufgeräumt, bevor die Harmonien daraus gebaut werden. Findet deinen Pegel selbst, gleicht laute und leise Silben an, nimmt Mulm um 300 Hz heraus. Geräusche, die viel leiser sind als dein Singen, zählen nicht mehr als Gesang. Gilt für alle Presets, 0 % = aus.
- **Nichts Altes kommt zurück:** Echo, Reverb, Chorus, Phaser, Filter, Vocoder, die WEIRD-Effekte und die Pads Cloud, Robot und Riser hoben Klangreste auf und spielten sie beim nächsten Einschalten ab. Jetzt starten alle leer, Echo klingt beim Ausschalten natürlich aus.
- **Kein Knistern beim Drehen:** Harmonies, My Voice, Vocoder-Mischung, Echo und Reverb gleiten.
- **Arp umschalten:** Gehaltene Tasten spielen im neuen Modus weiter, auch beim Presetwechsel.
- Stutter bleibt stabil, wenn sich das Tempo ändert. Aftertouch und Mod-Rad bleiben nicht mehr hängen. Projekte laden die Zuweisungen der Regler jetzt sicher.

## Neu in v2.4

- **Pitch Bend:** Das Rad biegt alle Harmonien (auch den Vocoder). Umfang unter AT & VEL → Pitch bend (1 bis 12 Halbtöne, Standard 2).
- **Modulation:** Das Mod-Rad (CC 1) gibt Vibrato dazu. Stärke unter AT & VEL → Modulation. Hast du CC 1 per MIDI Learn auf einen Regler gelegt, gilt weiter der Regler.
- **Freeze-Pad neu:** Tippen = der Akkord bleibt stehen, nochmal tippen = er blendet aus. Er liegt als eigene Schicht darunter, du kannst darüber weiter singen und spielen. Es sucht sich das letzte volle Stück Klang statt des Ausklangs und hält es gleichmäßig. Ist gerade nichts zu hören, friert es den nächsten Klang ein.
- **Pads behoben:** Freeze, Stutter, Reverse und Cloud kannten den Ton von vor dem Drücken nicht und griffen auf alte Reste zu.
- **Keine Löcher bei S, T, K:** Kurze Lücken im Gesang (bis 120 ms) werden überbrückt.
- Pedal hängt nach „alle Noten aus“ nicht mehr. MIDI-Learn-Zuweisungen werden nach Namen gespeichert.

## Neu in v2.3

- **Kein Gesang = kein Ton.** Der Harmonizer spielt nicht mehr von selbst mit deiner zuletzt gesungenen Stimme weiter. Wer das Nachklingen will: VOICE → **Ring Out** (Off / Held notes / Held + Arp), Länge = **Ring Time** (früher „Pedal Sustain“). Presets verstellen Ring Out nicht. Achtung: Auch der Arp verstummt jetzt, wenn du aufhörst zu singen, außer bei „Held + Arp“.
- **Slapback behoben:** Nach dem Singen war der Ton etwa 100 ms weg und kam dann laut zurück.
- **Noise Gate neu:** Unter der Schwelle zählt nichts mehr als Gesang, und der Eingang geht ganz zu. Ganz links = wirklich aus.
- **Low Cut** (VOICE, Standard 80 Hz): nimmt Rumpeln, Tritt- und Tastengeräusche vor der Tonerkennung weg. 20 Hz = aus.
- **Akkorde bleiben gestimmt:** Follow Pitch übernimmt nur noch Vibrato und Bends, nicht mehr, wie schief du zum nächsten Halbton singst.
- **Chord Glide:** Leicht versetzt gegriffene Akkorde verlieren keine Töne mehr. Tasten, die du weiter hältst, bekommen ihre Stimme zurück.
- Beim Loslassen wird der Akkord nicht mehr kurz lauter, Zusatzstimmen springen nicht mehr. Aftertouch pro Taste geht sauber auf 0, seltene hängende Töne behoben.

## Neu in v2.2

- **KeyLab-Fader (MAIN, unten):** 9 Fader, zuweisen mit Rechtsklick → MIDI Learn → Fader bewegen.
  - **F1 Harmony Swell:** Beim Hochziehen wächst der Akkord, eine Stimme nach der anderen: Bass darunter, nächster Akkordton oben drauf, None, Septime, Grundton eine Oktave höher. Erkennt Dur/Moll.
  - **F2–F9 Intensity** der 8 WEIRD-Effekte. Der Fader macht den Effekt nicht lauter, sondern verändert ihn: Er wird in Stufen immer wilder. Fader eines Effekts, der aus ist, sind abgedunkelt.
- **WEIRD-Bank neu (MAIN, Knobs E1–E8):** Knob = Mix (0 = aus), Fader = Intensity. Alles mit Rhythmus läuft im Songtempo (im Takt des Hosts, wenn er spielt).
  - E1 **Grain Cloud:** feine Körner → Körner in Oktaven, teils rückwärts → zerrissene, fliegende Wolke
  - E2 **Warp:** Band-Leiern → taucht auf jedem Beat ab → schmilzt in andere Töne (Oktaven, Quinten)
  - E3 **Stutter:** Wiederholungen auf dem Beat → schneller und fallend → ein singender Summton auf dem Grundton deines Akkords
  - E4 **Reverse Space:** rückwärts gespielte Stücke → rückwärts anschwellend in einen Hall → endlos, eine Oktave höher
  - E5 **Black Hole:** fallende Echos → jedes Echo eine Oktave tiefer → in einen riesigen dunklen Raum gesogen
  - E6 **Resonator:** dein Akkord schwingt mit → singendes Metall → fremde Glocken
  - E7 **Ghost Choir:** wandernde Vokale → Flüstern → Geisterchor eine Oktave höher und tiefer
  - E8 **Freeze:** friert jeden Takt neu ein → treibende Wolke → endlos, mit Oktaven
- **My Voice** (MAIN links und VOICE, früher „Solo Voice“): wie viel von deiner echten Stimme rauskommt. 0 = nur die Harmonien (100 % wet). Hörst du dich bei 0 trotzdem, kommt das vom Direct Monitoring (Hardware-Mithören) deines Interfaces, nicht vom Plugin. Nur die S/T-Laute auf den Harmonien (Regler Consonants) stammen weiter aus deiner Stimme.
- **Neuer Tab CHOIR:** Voicing, Chord Glide und Harmony Swell (vorher unten auf MAIN), Humanize, dazu:
  - **Voice Character** (an, 40 %): Jede Harmonie-Stimme klingt wie ein anderer Sänger. Tiefere Stimmen bekommen tiefere Formanten und eine dunklere Farbe, höhere eine hellere. Nimmt auch die Härte raus. Zum Vergleichen ausschalten.
  - **Breath** (aus, zum Testen): weiche Luft auf den Harmonien, wie nah am Mikro gesungen. Das Rauschen folgt der Schwingung jeder Stimme.
- **Weniger harsch:** Ein neuer Filter nimmt den Bereich 2–5 kHz dynamisch zurück, wenn er heraussticht (bis −6 dB, sonst nur −1,5 dB). Gemessen: 2–5 kHz etwa −1,5 bis −2 dB, über 8 kHz −3 dB, künstliche Nebengeräusche −1 bis −2 dB. Wirkt nur auf die Harmonien.
- **Shimmer Decay** ist mit dem neuen Hall wieder deutlich hörbar. Größe und Decay des Halls lassen sich jetzt ohne Knacksen verändern.
- **16 neue Presets** statt der alten 6: Clear Close, Bedroom Double, Collier Stack, Cluster Choir, Ethereal Air, Deep Octaves, Glass Vocoder, Pyramid Steps, Arp Sparkle, Tape Memory, Ghost Choir, Black Hole, Frozen Cloud, Glitch Stutter, Metal Bells, Reverse Dream.
- Ältere Projekte und MIDI-Learn-Zuweisungen bleiben gültig. Die neuen Regler hängen hinten an.

## Neu in v2.1

- **WEIRD-Knobs** (MAIN): Über den 8 großen Reglern schaltest du zwischen **SOUND** (wie bisher) und **WEIRD** um. Die KeyLab-Encoder wechseln automatisch mit, also nur einmal lernen.
  - Jeder WEIRD-Regler: 0 = aus, aufdrehen = mehr. Kombinieren geht.
  - E1 **Grain Cloud** (Stimme in schwebende Körner, mehr = auch Oktav-Körner), E2 **Warp** (leiernde Kassette), E3 **Stutter** (im Tempo: 1/8 → 1/16 → 1/32), E4 **Reverse** (rückwärts), E5 **Spiral** (Echos, die in Oktaven nach oben steigen), E6 **Ring Mod** (metallischer Roboter), E7 **Sweep** (resonanter Filter, ein Takt hoch und runter), E8 **Freeze** (hält den Moment fest, in dem du aufdrehst).
  - (In v2.2 ersetzt durch die neue WEIRD-Bank, siehe oben.)
- **Arp repariert:**
  - Läuft weiter, solange du den Akkord hältst, auch wenn du zwischendurch aufhörst zu singen. Er spielt dann mit deiner zuletzt gesungenen Stimme weiter.
  - Oktaven 2 und 3 sind jetzt gleich laut wie die Grundoktave. Vorher waren sie 10–20 dB leiser, die 3. Oktave fast stumm.
- **Sauberer Klang:**
  - Neuer Hall: dicht, sanft moduliert und nicht mehr metallisch. Er ersetzt den alten Standard-Hall, der auf Stimmen geklirrt hat.
  - Ein De-Esser und eine leichte Höhenabsenkung über 7,5 kHz auf den Harmonien. „S“ und „T“ werden nicht mehr zischig, wenn sie sich stapeln.
  - Konsonanten liegen als eine weiche Stereo-Schicht auf den Harmonien statt als Kopie auf jeder Stimme (das hat gekämmt und gezischelt).
  - Haas-Breite pro Stimme maximal 8 ms statt 12 ms: weniger Phasing, besser in Mono.
  - Warmth-Standard 0.25 statt 0.15: etwas mehr Körper.
- **Nachklingen (Pedal Sustain):** Beim Aufhören verliert der Klang nicht mehr sofort 19 dB, und er springt nach dem Ausklingen nicht mehr wieder hoch.

## Neu in v2.0

- **Chord Glide** (MAIN, unten): Beim Akkordwechsel gleitet jede Stimme zum nächstliegenden Ton des neuen Akkords (kleinste Gesamtbewegung). Überzählige Stimmen blenden aus oder ein. Glide Time 0 = aus, bis 2 s.
  - **Legato:** gleitet nur, wenn du den neuen Akkord greifst, bevor du den alten loslässt (oder mit Pedal).
  - **Always:** gleitet auch aus ausklingenden Stimmen heraus.
  - Einen einzelnen Ton zu einem gehaltenen Akkord dazunehmen (z. B. die 7) klaut keine Stimme.
  - Gemeinsame Töne einfach liegen lassen, dann bleiben sie stehen.
  - Funktioniert mit Pedal, Pyramide und Vocoder. Beim Arp ist es bewusst aus.
- **Voicing** (MAIN): Close, Bass ↓ (tiefster Ton eine Oktave tiefer dazu), Top ↑ (höchster eine Oktave höher dazu), Bass + Top, Spread (jede 2. Stimme von oben eine Oktave tiefer). Die zusätzlichen Stimmen sind leiser und breiter.
- **Humanize** (VOICE): Jede Stimme driftet leicht in der Tonhöhe, kommt bis zu 30 ms versetzt, hat ihr eigenes Vibrato und einen etwas anderen Pegel. Klingt nach Chor statt nach Kopie.
- **Konsonanten & Atem** neu: S/T/K und Atem (Anteil über 3 kHz) liegen jetzt auf allen Stimmen, jede mit eigenem kleinen Versatz und Stereo-Platz, auch während du singst. Regler: Consonants.
- **6 Werks-Presets**, pegelmäßig abgeglichen: Harmonizer Clean, Collier Choir, Wide Choir, Pyramid, Vocoder Pad, Shimmer Cathedral.
- **Eigene Presets:** SAVE oben rechts → Name → Datei in `Dokumente\Glizzarine Presets\*.glzpreset`. In der Preset-Liste stehen Werks- und eigene Presets getrennt. Gleicher Name = überschreiben (mit Rückfrage). Löschen und „Open preset folder“ ganz unten in der Liste. Dein Setup (Input, Gate, Sensitivity, Lowest Note, Latency, MIDI Out, My Voice, Output) gehört nicht zum Preset.
- **MIDI Out** (VOICE): Off / Melody / + Harmonies. Melodie = dein gesungener Ton als MIDI-Note auf **Kanal 1** (ohne Flattern, Note-Off in Pausen). Harmonien = die Töne der Stimmen auf **Kanal 2**.
- **Latency** (VOICE): Normal / Low. Low: bei Lowest Note A2 ca. 11 ms, bei E2 ca. 14 ms (statt 17/23 ms).
- **Stabilität:** Mit AddressSanitizer, UBSan und ThreadSanitizer getestet (Fuzz, Export-Simulation bis 32768er Blöcke und 192 kHz, 2-Minuten-Soak mit offenem Editor). Behoben: Filter wurden bei niedrigen Samplerates instabil, Robot-Pad lief nach Stunden über, Latenz wird nicht mehr aus dem Audio-Thread gemeldet, Engine liest nie mehr Samples, die noch nicht da sind.

### MIDI Out in Sonar
1. Im Plugin-Fenster oben im **VST3**-Menü **„Enable MIDI Output“** anhaken (bei Effekten ist es standardmäßig aus; falls ausgegraut: Plugin neu scannen).
2. Neue MIDI-Spur → **Input = Glizzarine Harmonizer** (Kanal 1 = Melodie, Kanal 2 = Harmonien, oder Omni).
3. Ausgang der MIDI-Spur auf einen Synth → aufnehmen oder live mitspielen.

## Neu in v1.2

- Komplett neues Design „Dark Clean“ (alles auf Englisch): 7 Tabs MAIN, VOICE, VOCODER, ARP, EFFECTS, PADS, AT & VEL.
- Regler gleiten weich zum Wert, ziehen eine dezente Spur und leuchten kurz auf – auch wenn du an der KeyLab drehst. Rechtsklick = MIDI Learn.
- MAIN: 8 große Regler (E1–E8) zum Zuweisen an die 8 KeyLab-Encoder, Anzeige der klingenden Stimmen, Eingang und Aftertouch.
- Neue Klangregler: Filter Resonance + On/Off, Tremolo Shape, Lo-Fi Bandwidth, Reverb Damping + Pre-delay, Shimmer Interval (+12/+7/+19/+24/-12), Decay, Tone, Velocity Curve.
- KeyLab-Encoder verbinden: Rechtsklick auf E1 → MIDI Learn → Encoder 1 drehen. Für alle 8 einmal machen, wird im Projekt gespeichert.

## Neu in v1.1

- Stabiler: Die Tonerkennung braucht nur noch ein Zehntel der Rechenzeit (keine Lastspitzen mehr, die in Sonar Aussetzer auslösen). Dazu Selbstheilung: Ein kaputter Wert kann den Sound nicht mehr abwürgen; links steht dann orange „repaired: Nx“.
- My Voice (damals „Solo Voice“) steht standardmäßig auf 0 und wird von Presets nicht mehr verändert.
- Sensitivity neu (0–100 %): höher = leises, hauchiges Singen wird erkannt. Deutlich hörbar.
- Noise Gate neu: ganz links = aus, aufdrehen bis das Raumrauschen zwischen den Phrasen weg ist.
- Weniger Leveling, mehr Konsonanten als Standard: mehr Details in den Stimmen.
- Arp: Loop Length steht auf „All“, das Muster läuft durch alle Oktaven. Eine Zahl = Schleifenlänge.

## Neu in v1.0

- Versionsnummer oben links.
- Klicks beim Anschlagen und Ausklingen behoben (Hauptursache: alte Grain-Reste kamen 0,19 s später wieder hoch; dazu ein Sprung im Stereo-Delay bei Arp/Pyramide).
- Abstürze: alle Effekte bekommen das Audio jetzt in festen Stücken von max. 1024 Samples, egal welche Puffergröße Sonar schickt. Zwei Instanzen parallel laufen getrennt.
- Eingang empfindlicher (Sensitivity bis -85 dB, Soft Gate bis -90 dB, nachsichtigere Tonerkennung).
- Vocoder-Schicht mit 5 Klängen, stufenlos mit dem Harmonizer mischbar.
- Arp/Pyramide: 9 Reihenfolgen, eigener Klang pro Note (Pluck/Legato/Swell), eigenes Release, damit der Akkord-Release nichts zuschmiert. Betonung und Stereo-Platz pro Stimme, damit man jeden Einsatz hört.
- 12 Pad-Effekte für die KeyLab-Pads (mit Learn).
- MIDI-Learn: Rechtsklick auf jeden Regler.

## Seiten

**Links (immer):** Pegel, Gesang erkannt, Ton, Tasten, Latenz, Tempo, Aftertouch-Balken, TAP.

- **PLAY:** die Kette (siehe v2.6).
- **MIX:** Attack, Ring Time, Release, Glide und die Endkette (EQ, Smooth, Glue, Stereo, Output).
- **KEYLAB:** Klingende Stimmen, Input/Aftertouch, My Voice, 8 Regler E1–E8 für die KeyLab-Encoder (SOUND: Blend, Harmonies, Env Filter, Filter, Motion, Delay, Reverb, Shimmer / WEIRD: die 8 Effekte), darunter die 9 Fader (F1 Harmony Swell, F2–F9 Intensity).
- **VOICE:** Input Gain, Sensitivity, Noise Gate, Low Cut, Voice Clean, tiefster Ton, My Voice Timing, MIDI Out, Latency. Rechts Formant, Consonants, Follow Pitch, Leveling, Warmth, Width, Octave Down, Humanize, Attack, Release, Ring Time, My Voice, Output, Ring Out.
- **CHOIR:** Voicing, Chord Glide, Harmony Swell, Humanize, Voice Character, Breath.
- **VOCODER:** Klang (Saw Pad, Strings, Glass, Hollow Pulse, Noise Choir), Formant, S/T-Laute, Glätte, Breite.
- **ARP:** Mode (Off/Pyramid/Arp), Order (Up, Down, Up-Down, Down-Up, Crawl, Outside-In, Inside-Out, Random, As played), Rate, Steps, Octaves, Note Length, Style, Arp Release, Stereo Spread, Tempo.
- **EFFECTS:** Envelope Filter, Lowpass, Tremolo, Lo-Fi, Chorus, Phaser, Delay, Reverb, Shimmer. Alles außer Delay/Reverb nur auf den Harmonien.
- **PADS:** Freeze, Stutter 1/8, Stutter 1/16, Reverse, Tape Stop, Octave Up, Octave Down, Granular Cloud, Robot, Rise, Glide, Chaos. Standard: Pads auf MIDI-Kanal 10 ab C1 (Note 36). Sonst LEARN klicken und Pad drücken. LATCH = einmal tippen an, nochmal aus.
- **AT & VEL:** Aftertouch (Druck nach dem Anschlag: lauter, Shimmer, Hall, Filter, Vibrato, Detune, Formant) und Velocity (Lautstärke, Helligkeit, weicher Einsatz, Echo-Send).

## Aufnehmen in Sonar

Am besten die trockene Stimme und die MIDI-Spur aufnehmen, den Harmonizer als Effekt drauflassen. Dann kannst du später Akkorde und Sound noch ändern. Wenn es fertig ist: Spur einfrieren (Freeze) oder bouncen.

## Zwei Harmonizer parallel

Gesangsspur → zwei Sends auf zwei Busse. Auf jeden Bus einen Glizzarine Harmonizer. Für jeden eine eigene MIDI-Spur, deren Ausgang auf die jeweilige Instanz zeigt. Bei der Gesangsspur selbst den Ausgang leise oder My Voice in einer Instanz auf 0, sonst ist die Stimme doppelt.

## Presets

Clear Close · Bedroom Double · Collier Stack · Cluster Choir · Ethereal Air · Deep Octaves · Glass Vocoder · Pyramid Steps · Arp Sparkle · Tape Memory · Ghost Choir · Black Hole · Frozen Cloud · Glitch Stutter · Metal Bells · Reverse Dream, dazu deine eigenen.

## Tests (für Entwickler)

```
cmake -B build-tests -DGLZH_TESTS=ON -DCMAKE_BUILD_TYPE=Release
cmake --build build-tests --target qa glide bounce fuzz soak screenshots
cmake -B build-asan -DGLZH_TESTS=ON -DGLZH_SANITIZE=ON -DCMAKE_BUILD_TYPE=RelWithDebInfo   # ASan + UBSan
```
`glide` (V2-Engine), `qa` (jeder Regler, Presets, MIDI Out, Samplerates/Blockgrößen), `bounce [s]` (Export-Simulation), `fuzz <s> <seed>`, `soak [s]` (Audio + Editor parallel), `screenshots`. Die GitHub-Action baut das Plugin und lässt glide, qa, bounce und fuzz auch unter Windows laufen.
