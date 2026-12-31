# Offene Board-Tests TRX64 Ultimate (Stand 2026-10-07 abends, integ-m1 e2b2ca4, Lauf 514)

Eine Liste, eine Sitzung. Quellen: TODO.md (alle Zeilen), docs/specs/*, docs/*.md, die Test-Skripte unter tests/. Wo eine Spec
"board-getestet" sagt, zaehlt nur der Beleg in TODO/Spec (Alex' Bericht 2026-10-06 oder ein Messprotokoll), nicht die Prosa.

Wer: **A** = Alex am Board (Tasten, Stecker, Augen) · **C+A** = Claude per REST/JTAG, Alex schaut zu / bestaetigt Bild · **C** = Claude allein.
**Seit U49 (2026-12-25)** laufen die Skripte ueber die RPC (`tests/board.py`); C64RE vorher trennen, es kann nur einer das Board halten.
Entfernt sind `t16_session`, `t20_apply`, `t55_board`, `t62_board`, `t67_board`, `app_c64_test`, `ue2_*`; Zeilen, die sie nennen, sind Historie
([U49](todo/U49.md)).

JTAG und REST sind exklusiv: Lorenz, t16_session, t20_apply, freeze_raster, Regressionssuiten laufen nie gleichzeitig.

## Gesamtzeit

| Block | Alex dabei | Claude allein |
|---|---|---|
| 0 Vorarbeit (kein Board) | - | ca. 1,5 h (CI-Lauf auf HEAD, t16_session.py reparieren) |
| 1 Ohne externe Hardware | ca. 1,5 h | - |
| 2 Echte Carts am Port | 1,5 h nur lesen / **3,3 h (--quick) bis 4,3 h** mit Schreiben | - |
| 3 Laufwerk / IEC | ca. 0,5 h (mit echtem Laufwerk +0,5 h) | - |
| 4 Andere Hardware | heute nicht moeglich | - |
| 5 Lang / unbeaufsichtigt | nur Kaltstart-Einschalten (je 10 s) | ca. 7 h (Lorenz 3 Laeufe ca. 5 h, Regression 0,5 h, DDR2 warm 1 h) |

Alex am Board: rund **6,5 bis 7,5 h** inklusive Carts mit Schreiben (ca. 3 h ohne Schreib-Stages). Danach laeuft Gruppe 5 ohne ihn
(ueber Nacht). Alles sequentiell wegen JTAG: gut 13 h Wandzeit. Reihenfolge und Kaltstart: siehe "Ablauf".

**Lorenz-Policy (Memory: volle Suite nur vor RC oder bei echtem Verdacht): integ-m1 qualifiziert, beides.** Letzter voller Lauf 297/297
war 2026-10-02/04 auf dem T29-Bitstream; seitdem neu: eigener DDR2-Controller statt MIG, SLIM (Freeze-Pfad), Cycle Steal (T63),
Turbo-Engine in main, t16-complete. Der Tester-RC (T49) steht an. T29 hat dazu noch offen: Registers-Modus-Lorenz.

## Board-Session 2026-10-10: ERLEDIGT, RC1 installiert

Bestanden: T62 (Mensch), T16 EF1/MegaByter/GMod2/EF3, T57 B1-B11, T74 (MegaByter, Gideon gemessen), T49-RESTORE (Einstellungen NO und YES). R21 nach M2 (T76); RC1 installiert (T49). Details: [AlexTest101026.md](AlexTest101026.md) und die Spec-Historien.

Befunde abends (RC1, Claude beim Video-Mitschnitt): (1) `PUT /v1/streams/video:start?ip=192.0.2.111` (Unicast) antwortet "Network Host Resolve Error", Multicast `239.0.1.64` geht; nicht analysiert. (2) trxmon per RPC `bk` + `g` legt die App lahm (T55).

### Vorbereitung (Stand vom Morgen, erledigt)

**Abhakliste fuer Alex: [AlexTest101026.md](AlexTest101026.md).** Reihenfolge geaendert (Alex): zuerst das Update ueber `trx64_update.cfw` (Paket integ-m1-49847451, statt openFPGALoader), dann T62-HUMAN, T16/T57, zuletzt das Zurueckspielen des Backups (T49-RESTORE).

Stand: Skript `tests/cart/t16_session.py` auf Branch `t16-harden` gehaertet (nicht in integ-m1 gemergt; Merge vor dem Start). `selftest` (offline, 67 Faelle,
alle vier Carts, alle Stages, alle Fehlerpfade) ist gruen. Am Board lief nur: REST (Version, Item "Cartridge Port Writes" weg, Apps) und die neue
JTAG-Fehlermeldung. **Kein USB-Blaster am Mac erkannt (`ioreg -p IOUSB` leer) und ein Fremdprozess hielt die Maschine ("The debugger app owns
the machine state", HTTP 503):** vorher Blaster anstecken und `pgrep` leer. Die JTAG-Stages (pre, gate, port, dump ...) sind am Board **nicht** probegelaufen.
Neu zu wissen: `fresh_cpu` (Port-Stage) wartet zwei Capture-Snaps ab; steht die Zustandsbus-Kadenz am Board still, schlaegt `port` mit "state bus stale"
fehl (dann ist es der Zustandsbus, nicht das Cart).

**Vorher (Claude), einmal:**
```
cd ~/Development/TRX64-Ultimate-wt-t16h     # oder integ-m1 nach dem Merge
pgrep -fl "load.sh|trxdbg|_board.py|t16_session"      # muss leer sein
ioreg -p IOUSB | grep -i blaster                       # Blaster muss da sein
tests/cart/t16_session.sh selftest                     # 20 s, muss "all passed" sagen
export T16_VERSION=integ-m1-latest
U2A=<trex_crt.u2a, gebaut aus t57-validate-open>       # fehlt im Worktree (Submodul leer): vorher bauen
```
Erstes Backup: `~/.cache/trx64-t16/ef1/dump/t16_backup_ef1.crt` (Datei vom 2026-10-09 19:21, wohl von Hand zurueckkopiert) ist der Stand von 2026-10-04 bis 10-09 16:22
(5 Dumps gleich, sha d1466ddc..., 12 von 64 Banks mit Daten) und gilt ab jetzt als **erstes Backup**: wird nie ueberschrieben, jeder Restore schreibt es.
Weicht der Cart davon ab (Timo's Castle ist am 10-09 geloescht/geaendert worden), meldet `dump` WARN "differs from the FIRST backup" und die BACKUP-Runde
von `app_write` stellt den Original-Stand her (das ist der T57-Writer-Fix-Test, siehe Zeile unten).

**Pro Cart** (Alex: C64U AUS, Cart stecken, EIN; Claude danach `boot`, dann `run`; `boot` holt Core + App per JTAG in den SRAM, Lautsprecher aus):
```
tests/cart/t16_session.sh boot
tests/cart/t16_session.sh run --cart CART --stages full --write [--sram] --app-u2a $U2A --app-validates-open
```
`--sram` nur bei ef1 und gmod2 (Power-Cycle-Stage laedt Core + App neu). `--app-validates-open` nur mit der u2a aus t57-validate-open (sonst weglassen,
dann gelten Popup und alte Ablehnung). Einmal "Wirklich schreiben? j" (nicht bei `--yes-write`). Alex tippt nie einen Befehl: nur Enter, j/n, Tasten am C64U.

| Reihenfolge | Cart / Aufruf | Was Alex tut (Skript sagt es auf Deutsch, nummeriert) | Dauer |
|---|---|---|---|
| 1 | `--cart ef1` (Timo's Castle) | boot: Bild j/n. app_dump: Dumper per Tasten (Menu, F5 Tasks, C64 Machine, Dump Cartridge; erstes Mal Dateibrowser, `trex_crt.u2a`, Run App), F1, F3, Name, RUN/STOP; dann VERIFY nur F1+F5. app_pref: Dumper muss "port is not enabled" melden. app_write: TEST-CRT, dann BACKUP-CRT schreiben (Dateibrowser, "Write to Cartridge", F1, F3, F5 "verified OK", RUN/STOP), je j/n. app_err: leere CRT oeffnen: Popup (neu) oder Fehler im Writer (alt, nur F1), j/n/j/n. ingame: Highscore speichern. powercycle: C64U aus, 5 s, ein. soak/pause100/matrix/internal: Bild j/n. | ca. 85 min (10 min Soak; `--quick` ca. 65) |
| 2 | `--cart megabyter` (Lykia), ohne `--sram` | wie ef1, ohne Power-Cycle. Erstmals mit Q8 ($01=$35 verbirgt ROML). ingame nur, falls Lykia speichern kann. | ca. 65 min |
| 3 | `--cart gmod2` (Sam's Journey), mit `--sram` | wie ef1 plus `eeprom` (nichts zu tun); `write` bricht ab, wenn kein Flash-Sektor frei ist (dann laeuft `eeprom` trotzdem); app_write ist ein Rewrite des App-Dumps. ingame: Spiel speichern (EEPROM). Power-Cycle. | ca. 75 min |
| 4 | **EF3** (nicht im Skript: kein `--cart ef3`, keine Write-Stage) | wie "Zusatz EF3" in Gruppe 2 und T51 §7 Schritte 1-2: kompletter Dump als Typ 90 zweimal (`cmp`), `tools/ef3_image.py info`; Schritt 4 (Chip-Erase) nur auf Alex' Go. **Luecke:** EF3 hat im T16-Skript keinen Eintrag; Entscheidung mit Alex, ob das Skript das bekommt (sonst bleibt es manuell). | ca. 30 min |
| 5 | T57 B3 | trex_crt aus dem Freeze-Menue **und** per REST (`PUT /v1/apps/trex_crt:run`, kein Bildschirm). | 10 min |
| 6 | **T49-RESTORE** (zuletzt: schreibt den Flash) | Nur auflisten, nicht von Claude getestet: neues `trx64_update.cfw` aus dem integ-m1-Paket auf den Stick, "Run Update", **YES** -> schreibt `TRXBKnnn.BIN` + `TRXBKnnn.CFW`; dann `TRXBKnnn.CFW` einmal mit "restore config: yes", einmal mit "no" starten (Zeile T49-RESTORE in Gruppe 1). | 30 min |

Hinweise: ein Stage-Fehler beendet die Stage, nicht den Lauf; die Write-Stages werden nach dem ersten harten Fehler uebersprungen (Report
`~/.cache/trx64-t16/<cart>/report-*.json`, Zusammenfassung der FAIL/WARN am Ende). Bei abweichender Karte steht der Restore-Weg in der Konsole
(`t16_backup_<cart>.crt` im Board-Verzeichnis, "Write to Cartridge"). Ctrl-C bricht nur die laufende Stage ab, ein zweites innerhalb von 3 s den Lauf.

## Vorarbeit (Claude, vor der Sitzung)

| ID | Was | Warum |
|---|---|---|
| V1 | CI-Lauf 504 auf integ-m1 88a5dc3 (EF3, reSID8 + Menues + Dag-Kurven, A08, Sampler, Timing-Fix), Paket laden, Lautsprecher aus, Claude testet jede neue Funktion vorab ueber den echten App-Pfad (REST/App) | Vorher: Lauf 500 (2db8a52) gruen, WNS +0,198; Lauf 502 (Dag-Kurven allein) gruen. | C | 15 min |
| V2 | **ERLEDIGT (2bbcfbf)** `tests/cart/t16_session.py` repariert (pre prüft Item weg + ROM_WR_EN=1, Stage policy -> gate, app_write ein Durchlauf) | **Blocker:** das Skript verlangt in `pre` hart das Firmware-Item "Cartridge Port Writes" (Zeile 650) und hat die Stages `policy`/`app_write --policies`. Die App hat das Item laut Code nicht mehr (app commit 8b7df77c "No write protection on the expansion port: ROM_WR_EN always on", `c64.cc:2137`; T57-Spec "Decision 2026-10-05"). Ohne Fix bricht `pre` bei jedem Cart ab. T16-board-session.md ist an den Stellen ebenfalls veraltet. |
| V3 | `trxmon.u2a` aus dem integ-m1-App-Stand bauen (80freeze + a13-trace) und per `trex_crt.u2a` dazu | Der Submodul-Zeiger von HEAD (3acdd9c3) ist im lokalen Checkout nicht vorhanden; ich konnte den App-Inhalt hier nicht pruefen. |

## 1. Ohne externe Hardware (nur C64U, HDMI, Tastatur)

"Neues Image" = braucht V1/V3 zuerst.

| ID | Was tun | Erwartet | Wer | Dauer |
|---|---|---|---|---|
| I2C-1V8 | (MultiCore T253 D1, 2026-11-21: Tastatur-Scan nur noch auf dem 1,8-V-Bus.) **HDMI-Teil bestanden** (Alex, 2026-11-22: Release 0.3.1 `main-d94aa68e`, `.cfw` per Softload; PAL, HDMI 1080p50, Fit: keine Bildaussetzer). **Offen:** C64-Tastatur an P7 (Gehaeuse auf), alle Tasten. Die C64U-Tastatur haengt an J8, nicht am I2C-Bus. Der Release-Bitstream hat seit T46 keinen JTAG-Debug-Master: Register 2 (Scanner-Status) ist auf ihm nicht lesbar. | P7-Tastatur geht. | A | 10 min |
| T21-80F | **Neues Image.** Interface Type = Freeze. Menu-Taste, F5 Tasks, TRX64 Monitor starten. `x` schliesst. 5x oeffnen/schliessen, einmal mit offenem `bk`-Stop. (T21 §8.11) | 80 x 40 auch im Freeze (Alex: "Freeze Overlay IST MEIN UI"), lesbar, Tasten gehen, nach `x` sofort das Freeze-Menue zurueck, Bild und Dimm-Still wieder da, keine haengenden Layer. Risiko laut Spec: Overlay erstmals in Freeze ueber schwarzem Bild; PX_CTRL mitten im Frame umgeschaltet. | A | 10 min | **Board 2026-10-07 (Lauf 500): Bug - im Assembler-Modus (`a c000`) beendet eine leere Zeile den Modus nicht: ui.c RETURN mit leerer Zeile ruft mon_exec nie auf (wiederholt nur last_step); Ausweg nur per RPC `monitor/exec` mit leerem Kommando. Fix: leere Zeile an mon_exec, wenn mon_asm_mode().** **Board 2026-10-07 abends (Lauf 514, Paket integ-m1-e2b2ca47, App 301ef8c3, trxmon wie integ-m1-app): BESTANDEN - eine leere Zeile beendet den `a`-Modus; RETURN wiederholt `d` und `m`. Wunsch (Alex): im Assembler-Modus den naechsten Prompt vorbelegen mit `.a c101 ` (VICE-Stil) statt nur `.` (offen, TODO T21). Freeze-Menue-Zeichensatz nach dem Monitor normal (Klein-/Grossschrift), der Fehler vom Nachmittag trat nicht mehr auf.**
| T21-80O | **Neues Image.** Dasselbe mit Interface Type = Overlay (§8.10, t21-80col). Optional Ausgabe 480p/720p (80-Spalten-Box 640 px, per sx verdoppelt, nie auf HDMI angesehen). | 80 x 40, Scrollback (F1/PageUp) geht, WASD-Cursor-Modus stoert nicht. **Uneindeutig:** TODO sagt "in main", Spec §8.10 sagt "Not tested on the board: all of it", Alex' Bericht nennt nur Freeze. Darum hier drin (kostet 3 min). | A | 5 min | **Board 2026-10-07 abends (Lauf 514, Paket integ-m1-e2b2ca47, App 301ef8c3, trxmon wie integ-m1-app): BESTANDEN (Overlay-Modus): 80 Spalten, Scrollback mit F1 geht.**
| T21-TR | **Neues Image.** Das Transparenz-Problem des Monitor-Hintergrunds (TODO T21 "may be solved by t21-80freeze, unverified"). Monitor in Overlay und Freeze oeffnen, auf Hintergrund achten. | Kein durchscheinender/falscher Hintergrund. Falls doch: Problem bleibt offen. | A | 2 min | **Board 2026-10-07 abends (Lauf 514, Paket integ-m1-e2b2ca47, App 301ef8c3, trxmon wie integ-m1-app): BESTANDEN: Hintergrund undurchsichtig (Overlay-Modus).**
| T25-RS8 | **reSID8-Menues (T25.5, App t25-resid8-dag-app, Filter-Kurve nur Dags Werte).** Audio > reSID8 Configuration, pro Engine 1/2: `Filter Curve` hat **8 Werte** (Chip Model, 6581 Follin, 6581 Galway, 6581 Average, 6581 Strong, 6581 Extreme, 6581 Custom, 8580), kein `8580 Lo` ... `U2 High`. Jeden Wert einstellen und ein SID-Stueck mit Filter hoeren (Default Chip Model = Original-reDIP-Klang); bei Custom `6581 Base` / `6581 Offset` aendern; `Filter` Off = Filter weg. REST: `PUT /v1/configs/UltiSID Configuration/UltiSID 1 Filter Curve?value=6581` muss den Fehler 'not a valid choice' liefern (alter Tabellenwert). Auf Gideons Bitstream: UltiSID-Menues mit allen 7 Tabellen unveraendert. | 8 Werte, jeder hoerbar anders, Off schaltet den Filter ab, alter Tabellenwert wird abgelehnt. | C+A | 10 min | **Board 2026-10-07 (Lauf 504): BESTANDEN - Menue zeigt genau Dags 8 Kurven (Alex, Foto), alter REST-Name `UltiSID 1 Filter Curve` geht, alter Tabellenwert `6581` = "not a valid choice", `6581 Galway` per Altname gesetzt. Hoertest 8 SIDs (The Tuneful Eight, $D400/$D480 je 1/4 (A5,A6) - FALSCHE Adressierung von Claude, nur Chips 0-3 richtig; korrekt ist $D400/$D420 1/4 (A7,A8) wie am 2026-10-07 frueh und wie Heartbeat; Hoertest wiederholen): Ton da, Master -30 dB peak 588 / -12 dB peak 4870 (Mixer-Untergrenze wirkt). Kosmetik: im offenen Werte-Popup werden die Item-Namen abgeschnitten ("Filter Resonanc").** **Board 2026-10-07 abends (Lauf 514, Paket integ-m1-e2b2ca47, App 301ef8c3, trxmon wie integ-m1-app): Tuneful Eight BESTANDEN: alle 8 SIDs hoerbar mit $D400/$D420 1/4 (A7,A8).**
| SID-UPSTREAM | **reSID-8 gegen die offenen Audio-Bugs aus GideonZ/1541ultimate (T25, Suite `tests/sid`, gebaut 2026-10-09, NICHT gelaufen).** Vorher `python3 tests/sid/fetch_media.py` (Testprogramme + csdb-Medien), dann `python3 tests/sid/resid8_board.py` (Board frei, kein Lorenz/JTAG-Lauf; setzt SID-Adressierung und Chip Model, merkt sich alles und stellt es zurueck, Speaker aus, speichert nichts im Flash). **Automatisch, je Chip-Modell 6581 und 8580:** (1) #954 Noise-LFSR: Rueckkopplung Bit 22^17, Ausgangsbits, Test-Bit fuellt das Register nicht sofort; (2) #954 Lock-up: Noise+Pulse(low) -> OSC3 = 00, Test-Bit fuellt langsam (fe fc fc fc f8 f8 f8 f0); (3) #951/#756/#352 OSC3-Verzoegerung: detectSidModel 6581 = 01, 8580 = 00, dazu VICE `waveforms-10/20/40` (Vergleich gegen aufgezeichnete echte Chips); (4) #702 ADSR: VICE `envelope` (00->FF-Flip, FF->00-Flip, ADSR-Delay-Bug, lft-adsr-test), gruener Rand = Pass. **Ohr (`--ear`, kein Pass/Fail):** Next Level `Insomnia.sid`, `InsomniaShort.sid`, `SkyBuster.sid` (#922), A Pig Quest 'Piggy 18', Planet Golf, BOZUMA, The Last V8 (#650), LAMENOTER Breadbox (nur das U64/PCM-Paar liegt vor; das 8-Bit-SID-Paar `lamenoter.prg` + `breadbox.reu` fehlt, `.reu` ladet Alex von Hand, `--ear-prepared`): je Chip eine WAV in `tests/sid/wav/` aus dem UDP-Audiostrom plus RMS/Peak/Clipping/Grundrauschen. `--engine ultisid` auf Gideons Core ist die Baseline (dort sollen die Bugs auftreten). `--selftest` laeuft offline gegen TRX64s reSID. | Automatisch: alle Checks PASS auf reDIP-Stand; ein FAIL ist ein Befund (die Suite laeuft durch). Bekannte Abweichung des Referenz-reSID (nicht des echten Chips): 8580-Test-Bit-Auffuellung nach 3,3 s. Ohr: Sprache/Digis sauber, kein Rauschen/Knirschen; Alex hoert die WAVs. | C (Skript) + A (Ohr) | ca. 5 min automatisch, Ohr ca. 15 min **2026-10-09 spaet (Claude, integ-m1-Stand geflasht): automatisch 24 PASS / 1 FAIL (8580 Test-Bit-Refill, wie reSID) / 3 ERROR (1x Timeout adsr, Rerun 3/3 PASS; wave80 Info). Hoer-Aufnahmen Next Level + Pig Quest (Crack mit Taste 3, Original-Dump) ok; D64-Spiele nicht erreicht (Planet Golf haengt im Triad-Entpacker), abgebrochen.** |
| T21-RUN | "Run App" aus Menue: Datei-Browser, `trxmon.u2a`, Run App, einmal bei laufendem C64, einmal bei laufender Hintergrund-App (T21 §7.6, "not verified built"). | C64 pausiert, App laeuft, danach Resume; laufende Hintergrund-App wird beendet (3 s), REST-Start bleibt 423. | A | 5 min | **Board 2026-10-07 (Lauf 500): (1) Run App bei laufendem C64 geht, aber nach `x` steht der BASIC-Cursor 2 Zeilen tiefer und ein Cursorblock bleibt stehen: die im Monitor getippten RETURNs kommen auch beim C64 an. (2) Run App bei laufendem Hintergrund-trxmon (REST `PUT /v1/apps/trxmon:run?action=serve`): Popup "TRX MONITOR ended", danach startet KEIN Monitor - Spec §7.6 sagt: beenden, dann starten. Beides Bug.** **Ursache (2) gefunden: `app_api_net.cc` setzt `s_stop_req = true` in app_resident_stop() und loescht es erst beim naechsten detach(); der vom Menue gestartete trxmon sieht stop_requested()=1 und endet sofort. Danach endet JEDER Menue-Start sofort ("Screen kurz, weg"), bis ein REST-serve (detach) das Flag zuruecksetzt. Fix: Flag am Ende von resident_entry() (oder vor jedem App-Start) loeschen.** **Fix gebaut (t21-monfix-app): Tasten gehoeren im Freeze dem Monitor, Stopp-Anforderung wird geloescht, Menue-Start beendet Hintergrund-App und startet dann. NACHTEST.** **Board 2026-10-07 abends (Lauf 514, Paket integ-m1-e2b2ca47, App 301ef8c3, trxmon wie integ-m1-app): BESTANDEN - Run App bei laufendem Hintergrund-trxmon: die Hintergrund-Instanz endet still (kein "ended"-Popup, mit dem Fix absichtlich entfernt), der Monitor oeffnet direkt; nach `x` steht der BASIC-Cursor wo er war, kein zusaetzlicher Cursorblock, kein ?SYNTAX ERROR (Tasten kommen nicht mehr beim C64 an).**
| T21-P4 | **Spur-Former (P4).** `trace on`, Programm laufen lassen, `chis`, `whowrote d020`, nach absichtlichem Absturz `triage`, `sd`, `rstep`. Dazu §9.3: `bk` im Raster-IRQ, `z` x100, `g` (Bild bleibt stabil); `n` ueber KERNAL-Call; `ret` aus IRQ; Watch auf $D020; `rb 100`. Aus der Ferne: `tests/trxmon_client.py HOST mon "..."`, `PUT /v1/apps/trxmon:run?args=bk c000;g`. | Verben liefern TRX64-Text, Stops exakt, Bild nach Resume locked. Nicht-M1: `tracering`, `.c64retrace` (muessen "unknown" sein, siehe A13). | C+A | 25 min | **Board 2026-10-07 (Lauf 500): `trace on`, `chis` OK; `whowrote 00a2` OK (8 Schreiber $F69D, alt->neu, INC doppelt = echt). Bug: `whowrote d020` (I/O) findet nie etwas und meldet faelschlich "ring_exhausted": trx_ring_trace_whowrote sucht nur in Stream 0 (RAM-Log), I/O-Schreibzugriffe stehen dort nicht. Fix: I/O-Schreiber aus der Spur selbst, oder klare Meldung "I/O-Register nicht im Schreib-Log". Bug: Tasten im Monitor gehen auch an den C64 (KERNAL liest sie bei laufender Maschine).** **rstep: 2x korrekt (C003->C000, C005->C003, Register stimmen), ab dem 3. "replay from the frame start did not come back to the recorded instruction": Frame-Replay setzt VIC-Interna nicht zurueck, Badline-Timing driftet. Befund fuer M2/T66 (VIC-Zustand in den Frame-Anfang).** **Rest bestanden: bk ea31 + z + ret (aus SCNKEY nach $EA7E, aus dem IRQ nach $C005), g mit stabilem Bild, n ueber JSR, Observer `obs .. when store d020 do break` haelt bei $C005.** **JAM-Test ($02 bei $C008 per REST): (a) `triage`/`sd` = "not available ... not in M1 (TODO T66)" - korrekt seit A13, Erwartung oben veraltet. (b) Bug: JAM wird nicht als Stopp erkannt, Monitor zeigt RUNNING/registers running; RUN/STOP haelt bei $C008. (c) Bug: der Monitor ging von selbst auf (Ursache offen). (d) Bug: das Freeze-Menue darunter erscheint im Grossbuchstaben/Grafik-Zeichensatz (Kleinbuchstaben-Codes falsch dargestellt), Verdacht: `rstep`-Replay der VIC-Register laesst $D018 falsch stehen - nicht belegt.** **Fix gebaut: whowrote d020 findet I/O-Schreiber aus der Spur (alter Wert $??), JAM = Stopp "jam" mit PC, Monitor oeffnet sich bei JAM mit Text. Zeichensatz-Wechsel im Freeze-Menue NICHT geloest: nach Monitor-Lauf Menue ansehen + UART-Log "[TRX] menu view/charset" holen. NACHTEST.** **Board 2026-10-07 abends (Lauf 514, Paket integ-m1-e2b2ca47, App 301ef8c3, trxmon wie integ-m1-app): `whowrote d020` BESTANDEN: Schleife bei $C000 (LDA $D020 / ADC #1 / STA $D020 / JMP), 8 Schreiber $C005 im Abstand 13 Zyklen, Werte inkl. $FF->$00->$F2 (Carry), alter Wert als $?? wie entworfen. JAM: (a) trxmon scharf (RPC `g`) + JAM $02 bei $C008 gepoket: Bildschirm oeffnet von selbst, "JAM at .C:c008" BESTANDEN. (b) Ein trxmon, der nur im Hintergrund dient, schaut nicht (erst nach g/bk/Observer) - laut Spec T21 8.5 kein Fehler, meine Erwartung war falsch. (c) NEUER kleiner Bug: Monitor aus dem Menue gestartet, waehrend die CPU schon JAM ist, zeigt "PAUSED mid $c008" statt "jam" (das Menue-Freeze hat die CPU gestoppt, bevor trxmon andockt; der Attach-Pfad ruft stop_is_jam nicht auf). Offen, Retest nach Fix. Nicht geprueft: `triage`, `sd`, `rstep`, Abschnitt 9.3.**
| T21-LENS | Linsen: `machine:readmem?lens=cpu\|cart` an $8000/$A000/$E000 mit emuliertem EF (Timo's Castle als CRT) laufend und mit Freeze-Menue. Skript `tests/cart/lens_board.py DIR`. (Echter Port: Gruppe 2.) | lens=cart = Bytes der aktuellen Bank, ohne `lens` wie frueher. | C | 5 min | **Board 2026-10-08 nachts (Claude allein, Lauf 514): BESTANDEN - lens_board.py mit easyflash und easyflash_xl, laufend und eingefroren, "all passed".**
| T55-MON | **Skript statt Handliste (2026-10-09): `tests/t55_board.py --package <Paket>` testet alles autonom** (Tasten des Monitor-Screens per REST-Input, Log live, Flood mit Screen, JAM beim Andocken, Keepalive, Dateien, Flow ...). Nur Menschliches: (1) `tests/t55_board.py --demo` laufen lassen und auf dem HDMI-Bild zusehen: Stufe A eine Zeile `exec $ea31` pro Frame live, Stufe B (INC-$d020-Schleife) hoechstens 60 Zeilen/s und etwa jede Sekunde `+K skipped`, Screen bleibt bedienbar. (2) Danach steht der Monitor-Screen offen: auf der echten C64-Tastatur `ob` tippen und **CTRL allein** kurz antippen: die Zeile wird `obs `. (3) Zeile loeschen, `ob` und **CTRL+I**: wieder `obs `. Beenden mit `/quit`. | Skript: alle Items PASS; Mensch: (1)-(3) wie beschrieben. | A | 5 min | | **Board 2026-10-09 (Paket integ-m1-1532e60e, Lauf 586): Skript 16/16 PASS; Demo + CTRL/CTRL+I an echter Tastatur BESTANDEN (Alex: "klappt alles ... Perfekt").**
| T62-HUMAN | **Drei Punkte, die nur Alex sehen/druecken kann (T62, Paket `t62-gaps-158da0a1`, Bitstream per `tools/load.sh`, App per `tools/trxdbg.sh boot staged ultimate.app`; seit T46 nur mit einem Dev-Bitstream, `TRX_FEATURES=jtag`).** (1) **Safe Mode (G04):** C64U-RESTORE-Taste (oder die RESTORE-Taste der angeschlossenen Tastatur) **gedrueckt halten**, waehrend die App startet (`boot staged` abschicken und die Taste bis zum Menue halten; oder Einschalten mit gehaltener Taste auf dem installierten Paket). Erwartet: Konsole `SAFE MODE ENABLED. Loading defaults...`, Einstellungen auf Standard, kein `/flash`-Laufwerk im Datei-Browser; ohne gehaltene Taste normal. (2) **HDMI-Scanlines (G09):** Menue "Video Configuration" -> "HDMI Scan lines" von Disabled auf Enabled: im HDMI-Bild wird je C64-Zeile (4 HDMI-Zeilen) die letzte Zeile deutlich dunkler (25 %), Rand/Menue-Overlay unveraendert; Disabled: aus. Danach wieder auf den alten Wert (nicht speichern). (3) **Link-LED (G19):** das gelbe Ethernet-LED an der Buchse leuchtet mit Kabel und Verkehr (Approximation: an, solange in den letzten 2,7 s ein Frame ankam); Kabel ziehen: nach ca. 3 s aus, stecken: wieder an. | (1) Safe Mode nur mit gehaltener Taste. (2) Zeilen sichtbar dunkler. (3) LED folgt dem Kabel. | A | 15 min | **2026-10-10 morgens (Alex, Paket integ-m1-49847451 per .cfw installiert): alle drei BESTANDEN** (Safe Mode -> ROM-Willkommensbild, /flash nicht offen; Scanlines sichtbar, "echt haesslich"; LED folgt dem Kabel). |
| T49-RESTORE | **Restore-Bundle (T49, ADR-0050), neuer Updater (Manifest `TRXPKG02`, Blobs ueber Offsets; nur im Emulator getestet, 2026-10-09).** Ein **neues** `trx64_update.cfw` auf einen Stick (mit Platz fuer ca. 8 MB), auf der C64U "Run Update". (1) Normales Update, YES: Bildschirm "Backing up", danach liegen **zwei** Dateien `TRXBKnnn.BIN` und `TRXBKnnn.CFW` (mit gueltiger App-Uhrzeit heissen sie `TRXBK_YYYYMMDD_nnn.*`, und der Updater-Bildschirm zeigt das aktuelle Datum statt 1970) (gleiche Nummer, ca. 4,3 MB und 3,7-3,9 MB) auf dem Stick; "Update OK", Maschine schaltet aus, Einschalten: neuer Core/Stand laeuft. (2) Eine Einstellung im Menue aendern (z. B. eine Farbe), dann `TRXBKnnn.CFW` vom Stick: File browser -> Run Update: Titel "Restore backup TRXBKnnn", YES, auf "Restore your settings from the backup?" **NO** (Vorauswahl): "Restore OK", aus, ein: der alte Core/Stand laeuft, **die geaenderte Einstellung ist noch da**. (3) Nochmal ein Update (1), Einstellung aendern, `.CFW` aus (1) mit **YES** bei den Einstellungen: "Writing settings", "Restore OK ... with settings"; nach dem Einschalten ist die Einstellung wieder die vom Backup. (4) Optional: `.CFW` mit einem Byte geaendert: "Package damaged. Nothing written.". Dazu vorher ein JTAG-Dump (Vorsicht wie B3). | (1) zwei Dateien, Update OK. (2) Restore ohne Einstellungen, Einstellung bleibt. (3) Einstellung zurueck. (4) nichts geschrieben. Das `.CFW` stellt ohne JTAG nur her, wenn die Maschine noch bis zum File browser bootet; auf dem Stick liegt das Netzwerk-Passwort im Klartext. | A | 30 min | |
| A13 | **Neues Image.** Rausnahme pruefen: im Menue kein "Save Timewarp Ring"; REST `timewarp:dump`, `ringdump`, `load` = Fehler/404; trxmon `dump`, `undump`, `ringdump`, `ringload`, `tracering`, `trace/build_from_ring` unbekannt; `chis`, `whowrote`, `triage` gehen noch. | Alles raus, Rest intakt. | C+A | 10 min | **Board 2026-10-07 (Lauf 500): BESTANDEN - REST 404, trxmon-Verben unbekannt, -32601 fuer trace/build_from_ring, chis/whowrote gehen, kein "Save Timewarp Ring" im Menue (Alex).**
| T20-A | Timewarp A/B: `tests/t20_apply.py HOST 20 --full` (SLIM §6.5 fuehrt es als offen; Alex' Handtest "klappt SUPER" ersetzt das Skript nicht). | PASS wie am 2026-10-04. | C | 10 min | **Board 2026-10-08 frueh (Claude allein, Lauf 514): FAIL - reproduzierbar 1 Byte Unterschied an $01F2 (Stack, Low-Byte der IRQ-Ruecksprungadresse in der KERNAL-Warteschleife $E5CD-$E5D4) in 6 von 8 Paaren (8 Paare, ohne --full; --full lief nach 5 Paaren in den Timeout, gleicher Befund). Nachmessung: CPU-Weg liefert immer $D4, Engine-Weg je nach Ziel/Herkunft $D1/$CD/$D4. Am 2026-10-04 alles gleich. Vermutung (unbelegt): nach dem Landen laeuft ein Frame, CIA/VIC-Timerzustand nicht zurueckgesetzt (wie rstep-Befund). Ganzer Ring (1100 zurueck) gleich. Ohne BASIC-Testprogramm (Maschine in READY).** **Ursache 2026-10-08 (Simulation `tb_ring scrub`): der CPU-Weg schrieb $0001 (KERNAL-IRQ) als Bus-Zyklus bei gesetztem C64_STOP, das Gate oeffnete eine Flanke am Halt; Fix in der App (Branch t20-fix-app, `put_back` gibt C64_STOP vor dem RAM frei). NACHTEST: neue App aufspielen, Maschine in READY, `tests/t20_apply.py HOST 20`, dann `--full`; erwartet PASS, kein Unterschied an $01F2.**
| T20-B | **Bank-Wechsel im Ring (T20 offen 2, Audit A08.3, M1).** Emuliertes EF (Timo's Castle) starten, spielen bis Bank-Wechsel, Timewarp zurueck ueber den Wechsel, weiter. Dann GMod2 / MegaByter als CRT. | Spiel konsistent (richtige Bank nach Scrub). Wenn nicht: Bug, der M1 blockiert (Audit sagt "M1, open"). | A | 15 min | **Board 2026-10-07 abends (Lauf 514, Paket integ-m1-e2b2ca47, App 301ef8c3, trxmon wie integ-m1-app): BESTANDEN: Timewarp zurueck ueber einen Bank-Wechsel mit emuliertem EF1 (timoscastle.crt), GMod2 (Sam's Journey CRT) und MegaByter (Lykia CRT): Spiel laeuft korrekt weiter.**
| T20-REU | **A08 (gebaut 2026-10-07, App a08-reu-timewarp-app):** (1) REU **Disabled**, Timewarp scrubben/Rewind geht wie bisher. (2) Im Setup REU auf **Enabled**: Freeze-Menue > Timewarp. (3) `curl -X PUT http://HOST/v1/timewarp:rewind?frames=50`, `:scrub?frames=5`, `:start`, `GET :frame`, `GET :status`. (4) trxmon: Monitor `frame -3`, `rstep`, RPC `checkpoint/list`. (5) REU wieder **Disabled**, 5 s warten, Timewarp oeffnen. (6) Cart mit `CART_MAXREU` (MOD-Player, falls Sampler da) oder `.reu` + Cart-Wechsel: REU geht von selbst an/aus, Ring folgt. | (2) Popup "Timewarp is off while the REU is enabled (A08)", Menue oeffnet keine Leiste. (3) HTTP 409 mit demselben Text bei start/frame/rewind/scrub; `status` = 200 mit `"on":false` und `"reason"`. (4) Fehler -32001 mit dem Text, Statuszeile `ring off(REU)`. (5) Ring faengt neu an (wenige Frames, nicht die von vorher), Scrub/Rewind gehen wieder. (6) Gleiche Meldung, solange die REU an ist; UART-Log zeigt `[RING] REU enabled: ring off` / `REU off: ring restarted`. Ein REU-Programm (Xanders Demo) laeuft waehrend (2) ungestoert weiter. | A | 10 min | **Board 2026-10-07 (Lauf 500): REST-Teil vorab bestanden (409 + Text, status on:false + reason, Neustart nach REU aus mit 304 Frames nach 6 s). Menue: Timewarp gesperrt (Alex). Bug: das Popup ist breiter als 40 Zeichen ("Timewarp is off while the REU is enabled (A08)" = 46 Zeichen) - eigener kurzer Popup-Text noetig, z. B. "Timewarp is off while REU is on".** **Fix gebaut: Popup-Text "Timewarp is off while REU is on" (31 Zeichen). NACHTEST.** **Board 2026-10-07 abends (Lauf 514, Paket integ-m1-e2b2ca47, App 301ef8c3, trxmon wie integ-m1-app): BESTANDEN (Teil Menue): Popup "Timewarp is off while REU is on" passt in 40 Spalten; mit REU aus geht Timewarp. REST/trxmon/Cart-Wechsel-Punkte (3)-(6) nicht berichtet.**
| SLIM-FR | `tests/freeze_raster/freeze_raster.py --freezes 10` und Monitor-Golden. SLIM §6.5 nennt beides offen; die Cycle-Exaktheit gilt nicht mehr, das Skript zeigt "was bleibt". | Keine verlorenen/doppelten IRQs; kein Pixelfehler im Bild nach Resume. **Uneindeutig:** welches Skript "monitor golden" auf dem Board ist, steht nirgends; T21 §9.2 meint Golden-Transkripte im Host-Test (`make -C apps/trxmon/host test`, Host, nicht Board). Ich nehme `trxmon_client.py` gegen dasselbe PRG wie TRX64 als Ersatz. | C | 10 min | **Board 2026-10-08 frueh (Claude allein, Lauf 514): 10 Freezes: IRQ-Records geprueft, Bild 0 Pixel Unterschied, Splits unveraendert = was zaehlt BESTANDEN. Skript meldet trotzdem FAIL "no freeze session": es erkennt den Slim-Core ueber TX_CTRL b31:24 (JTAG trx_read 0x60C0), das liest 0 statt 2 (RTL c64_text.v:98 liefert 2) - Skript/Adresse veraltet, kein Core-Fehler.**
| T63-HK | **Boot-Hotkeys** (Ctrl-P/N/B/S/F aus CIA1 beim Einschalten, `u64_config.cc` ca. 965). Gleichzeitig mit dem Kaltstart (T5-COLD): beim Einschalten die Taste halten. Nach SRAM-Load per JTAG ist der Pfad anders: **Test nur sinnvoll, wenn die App per Flash/Boot-ROM startet; sonst per Reset** | Jede Taste loest ihre Aktion aus. **Uneindeutig:** Flash haelt noch den alten Core c8753262 (T15), die Hotkeys laufen in der App beim Start, also mit JTAG-geladenem Stand testbar, aber der Power-on-Pfad ist ein anderer. Spec nennt: "needs the app's u64_config path". | A | 10 min | **Board 2026-10-07 abends (Lauf 514, Paket integ-m1-e2b2ca47, App 301ef8c3, trxmon wie integ-m1-app): BESTANDEN fuer CTRL-N -> System Mode NTSC und CTRL-P -> PAL (Hotkeys beim App-Start gelesen; App per trxdbg boot staged bei gehaltener Taste neu gestartet). CTRL-B/S/F setzen "C64U Model", das nur led_strip.cc/bling_board.cc lesen; Lichteffekte sind raus (OPT-bling) -> nicht relevant, nicht getestet. Power-on-Pfad (Flash-Boot) nicht getestet.** **2026-10-09 Einschalten mit C= + N (geflashter Core): NTSC aktiv, PASS.** **2026-10-09 spaet, One-Shot (Paket t63-oneshot-2574f05f geflasht, gespeichert PAL): mit C= + N current PAL / effective NTSC, danach ohne Taste PAL. BESTANDEN.**
| T63-HK1 | **Boot-Hotkey nur einmalig (T63, Branch t63-oneshot, neues Image).** (1) Mit C= + N einschalten: System Mode NTSC, im Menue steht "NTSC (boot key)". (2) Ohne Taste aus- und wieder einschalten: wieder der gespeicherte Modus (PAL, wenn so gespeichert). (3) Optional: nach (1) ein anderes Menue-Item aendern und speichern, erneut ohne Taste einschalten: gespeicherter Modus, nicht NTSC. | (1) NTSC nur dieses Mal; (2) gespeicherter Modus; (3) Hotkey-Wert wurde nicht mitgespeichert. REST `GET /v1/configs/...` zeigt `current` = gespeichert, `effective` = Hotkey-Wert. | A | 5 min | offen **2026-10-09 spaet (Paket t63-oneshot-2574f05f geflasht): (1) REST current PAL / effective NTSC, (2) PAL. BESTANDEN; Menue zeigt "NTSC (boot key)" (zweites Einschalten mit C= + N).** |
| T63-DMA | I/O-DMA ohne Pause: `readmem D020` laufend, `writemem D020=02` liest F2, `readmem DC00 4` = 7F FF FF 00, C64 laeuft weiter (G06 §9 Smoke, 2026-10-04 auf SRAM-Stand vor Merge). Plus Dauer-Schleife 100x readmem/writemem. | Wie 2026-10-04; Jiffy-Uhr zaehlt. Danach auf dem merged Core gar nicht berichtet (Alex' Test erwaehnt es nicht). | C | 3 min | **Board 2026-10-08 frueh (Claude allein, Lauf 514): BESTANDEN - readmem D020 laufend, writemem D020=02 liest F2, DC00 = 7F FF FF 00, Jiffy laeuft (64/s), 100/100 writemem/readmem-Schleife. (Erster Versuch ungueltig: Raster-Testprogramm schrieb noch D020.)**
| T63-REU | Gestohlenes Byte waehrend langem REU-Transfer (nur Sim, G06 Q2): `tests/run_reu_test.sh` waehrend REST `readmem $D000` in Schleife laeuft. | Transfer korrekt (DDR2 == Datei), keine Hänger. | C | 5 min | **Board 2026-10-08 frueh (Claude allein, Lauf 514): BESTANDEN - 3 REU-Roundtrips (run_reu_test.sh) korrekt, parallel 1199 REST readmem $D000 ohne Fehler/Haenger. "DDR2 holds it" FAIL nur, weil reu_test.py noch die alte REU-Adresse 0x2008000 prueft (seit T60 0x1000000).**
| T29-SPD | Geschwindigkeitstabelle: `tests/turbo-gideon/ours_speeds.py` (T29 offen 2: "5 % zu niedrig bei 64 MHz, Ursache offen"). | Dokumentieren: Tabelle 1..59,8 x vs. Gideon 1..63. Kein Pass/Fail, bekannte Luecke. | C | 10 min | **Board 2026-10-08 frueh (Claude allein, Lauf 514): gemessen, unveraendert: x 1,00 ... 15,85 (Gideon 16), 19,64 (20), 23,50 (24), 31,33 (32), 38,70 (40), 45,37 (47), 59,81 (63,01) - bekannte Luecke oberhalb 8x. Daten tests/turbo-gideon/data/ours/speeds_d031.jsonl.**
| T40-M | `tests/t40_modes.py` (PAL NTSC PAL-60 NTSC-50 PAL) auf dem neuen Core plus Alex' Blick auf HDMI in jedem Modus (Acer). TOD-Board-Check (Audit T40: fehlt): CIA-TOD pro Modus ueber das Skript pruefen. | Alle vier Modi, 50/60 Hz exakt, Bild/Overlay sauber. Till's Eyoyo nicht verfuegbar. | C+A | 10 min | **Board 2026-10-07 abends (Lauf 514, Paket integ-m1-e2b2ca47, App 301ef8c3, trxmon wie integ-m1-app): BESTANDEN: `tests/t40_modes.py` PAL NTSC PAL-60 NTSC-50 PAL alles PASS (CPU, Jiffies, VIC-Register, SID-Tonhoehe, Bildhoehe); der erste Lauf scheiterte nur, weil mandelbrot die IRQs aus hatte (Probe startete nie) - Testaufbau, kein Fehler. HDMI: kurz schwarz bei jedem Wechsel (Monitor-Relock), Alex: ok. Hinweis: "DRP read-back differed: register 0x28 = 0x9900" bei jedem Wechsel (kein Fehler). Nicht getestet: TOD pro Modus.**
| T28-UCI | UCI: Identify bei $DF1C ohne Cart und bei **$DE1C mit EF** (Commit "Keep the UCI at $DE1C for every EasyFlash", noch nie auf dem Board), Abbruch, Multi-Part. Xanders UBoot64/GeoUTools nutzen UCI mit TOD-Timeouts (T29 §8.2). | `ULTIMATE-II DOS V1.2` / `00,OK` an beiden Adressen. Bisher nur ein Identify (2026-10-02) am Board belegt. | C+A | 10 min |
| T29-XD | Xanders Programme auf dem neuen Core: mandelbrot-upic bei 64 MHz (vier Eckmarker), heartbeat-demo (Tempo), GeoUTools, UBoot64 (T29 §8.2). UltimateDemo2026 ist bestanden. | Vollstaendiges Bild, Tempo korrekt. | A | 15 min | **Board 2026-10-07 (Lauf 504): mandelbrot-upic laeuft (Alex); Farben ohne Custom-Palette, weil T59 (Paletten-Register, UCI $04 cmd $51-$54) nicht gebaut ist. heartbeat-demo laeuft (siehe SMP).**
| T59-PAL | **Paletten (T59, Branch t59-palette).** (1) mandelbrot-upic: Farben jetzt mit Custom-Palette (UCI $52). (2) Eine .vpl aus dem Dateibrowser und als Config-Item "Palette Definition" waehlen. (3) Bild mit Gideons Core bei gleicher Palette vergleichen. (4) Freeze-Menue und Time-Warp-Balken haben die Palette. (5) UCI $54 setzt die Standardpalette zurueck. (6) Ob der Wechsel sofort oder erst im naechsten Bild wirkt (wir: sofort). Standard-Blau jetzt 2C29B1 (ADR-0046). | Alle Farben laut Palette, kein Flackern ausser einmal beim Umschalten. | A | 10 min | **Board 2026-10-07 abends (Lauf 514, Paket integ-m1-e2b2ca47, App 301ef8c3, trxmon wie integ-m1-app): BESTANDEN (1, 2, 4, 5, 6): mandelbrot-upic zeigt seine eigene Palette; Freeze-Menue steht in der Custom-Palette; eine .vpl (/USB1/green.vpl, gruen mono) per Dateibrowser "Apply Palette" wirkt sofort inkl. Menue; "Palette Definition" auf Default zurueck = normale Farben. Noch nicht geprueft: Time-Warp-Balken in Custom-Palette (Claude allein, spaeter), Vergleich mit Gideons Core (3).**
| T29-FF00 | Timing-Fix 2026-10-07 (fix-timing-integ, Lauf 499): ein Turbo-Schreibzugriff auf `$FF00` landet jetzt sofort im RAM und geht trotzdem auf den Bus (REU-Trigger). Pruefen: REU-Transfer mit `$FF00`-Trigger (Kommando-Bit 4 = 0) bei 64 MHz, z. B. MOD-Player/Heartbeat aus dem REU oder ein kurzes Testprogramm. | Transfer startet, Daten stimmen; bei 1 MHz unveraendert. | C | 5 min | **Board 2026-10-08 frueh (Claude allein, Lauf 514): BESTANDEN - eigenes Testprogramm: REU stash und fetch je mit $FF00-Trigger (Kommando $80/$81), Seiten-Vergleich gleich, je 3 Laeufe bei 1 MHz (Turbo Off) und 64 MHz (Manual 64).**
| SMP | **Sampler / Ultimate Audio (T25.6, G14, neu integriert, nur Simulation).** Spec `docs/specs/T25.6-sampler.md` §9: (1) F2 C64-Menue "Map Ultimate Audio" = Enabled, Vol Sampler L/R pruefen. (2) UltimateDemo2026: Audio-Zeile "found", Musik stereo; **loopen Noten oder brechen sie ab** (Risiko Loop-Punkte absolut/relativ). (3) Heartbeat: Samples neben den SIDs, kein Klick bei Mute. (4) MOD aus dem Datei-Browser ("Play MOD") und `PUT /v1/runners:modplay`. (5) Pegel und Pan gegen SID beurteilen (Xanders Mitte 0x80 = hart links?). (6) REU-Laden waehrend Musik, Freeze-Menue waehrend Musik (Stille, dann weiter). | Alles hoerbar, keine Haenger; Loop/Pan notieren. | A | 25 min | **Board 2026-10-07 (Lauf 504, REU 16 MB + UCI + Map Ultimate Audio + Turbo Registers): UltimateDemo2026 spielt den MOD, Alex: "klingt sau gut auf den Kopfhoerern". Messung UDP-Stream (4 s): L rms 1428 / peak 5194, R rms 508 / peak 3907, Korrelation 0,95 - links ca. 3x lauter: passt zum Pan-Risiko (Xander schreibt Nibble x 17, Mitte 0x80 wird links). Offen: Heartbeat, MOD aus dem Browser, Loops bewusst pruefen.** **Heartbeat-Demo: maniac.reu klingt ok (Alex). Bug: "Knight Rider Theme.reu" - wo Drums usw. sind, rauscht es nur (Verdacht: Samples nicht gefunden / anderes Format, z. B. 8 bit statt 16 bit, oder andere Adressen; der Agent hat nur maniac.reu vermessen). Analyse spaeter (Alex: "nicht jetzt").** **Analyse 2026-10-07: NICHT der Sampler (KR-Samples gleiches Format wie maniac, Bench mit KR-Daten bit-exakt). Ursache: SID-Adressierung - KR spielt Drums/Brass auf SID-Chips 4-7 ($D500-$D5A0); Heartbeat erwartet reSID8 1 = $D400, reSID8 2 = $D420, Split 1/4 (A7,A8); auf dem Board stand noch Claudes Einstellung fuer The Tuneful Eight ($D400/$D480, 1/4 (A5,A6)), damit sind Chips 4-7 stumm. heartbeat-demo.cfg liegt nicht auf dem Stick (die alten UltiSID-Namen gelten ueber legacy names). Nachtest: Adressierung umstellen, KR neu. Randbefund Pan: trx_sampler.v nimmt nur die unteren 4 Bit; Xanders ultimate_audio_lib.h dokumentiert 0-255 mit 128 = Mitte (UltimateDemo links ~3x lauter); App-Cart/Heartbeat schreiben Nibbles - Quellen widersprechen sich, Entscheidung offen.** **CRT-Tests (T20-B, Gruppe 2, T28-UCI mit EF) auf den Abend verschoben (Alex 2026-10-07).**
| SMP-PAN | **Pan-Messung auf Gideons Core (Alex 2026-10-07, fuer heute Abend).** Ablauf: Blaster-USB ab, C64U aus/an (Alex) = Gideons Flash-Image; Claude: Ultimate Audio + REU an, ein kurzes Testprogramm spielt ein Sample auf einer Voice mit Pan-Byte 0x00, 0x08, 0x0F, 0x80, 0xF0, 0xFF; UDP-Audio-Stream L/R je Wert messen; dazu UltimateDemo2026 L/R wie auf unserem Core (L 1428 / R 508 rms). Danach Blaster wieder an, c64_basic (Lauf 504 oder neuer) per load.sh + boot staged. | Ergebnis entscheidet: Pan = Nibble (unteres 4 Bit, heute) oder volles Byte (128 = Mitte, Xanders Doku); Fix in trx_sampler.v:270. | C+A | 20 min | **Zusatz (Alex, Board 2026-10-07 abends): auf Gideons Core ausserdem (a) Knight Rider Theme.reu (SMP-KR: pfeift/rauscht bei uns) hoeren und vergleichen, (b) IEC-LOAD bei 4 MHz (T29-IEC: bei uns ?DEVICE NOT PRESENT, 64 MHz haengt) und (c) Lautsprecher-Pegel gegen unseren Core (AUD).** **Board 2026-10-08 (Paket t25-smp-pan-ccca98bd, Lauf 554, App 6f7ea03): Gideon-Messung gemacht (tests/sampler-ref), Pan-Gesetz und Pegel angeglichen; Hoertest Maniac + Knight Rider BESTANDEN (Alex: "klingt gut"). Nach integ-m1 und main gemergt; Einstellungen (SID $D400/$D420 Split A7,A8, Turbo Registers, UCI an, REU 16 MB) von Alex im Flash gespeichert. L/R-Sweep nach dem Fix auf unserem Core: **Board 2026-10-09 (Claude allein, Paket main-acbd9c35): GEMACHT, Mitte -0,2 %, Stufen innerhalb 3 %, aeusserste Fernseite +8,2 % (ADR-0049), Lautstaerke linear; vol-0-Rest = konstanter Gleichanteil 7-8 LSB hinter dem Mixer, nicht im Sampler (tests/sampler-ref/compare_2026-10-09.txt).**
| SMP-KR | **Knight Rider Nachtest:** SID Addressing reSID8 1 = $D400, reSID8 2 = $D420, Split 1/4 (A7,A8); heartbeat-demo mit `Knight Rider Theme.reu`. | Drums und Brass da, kein Rauschen. Rauscht es weiter: eigener Bug. | A | 5 min | **Board 2026-10-07 abends (Lauf 514, Paket integ-m1-e2b2ca47, App 301ef8c3, trxmon wie integ-m1-app): FEHLGESCHLAGEN: `Knight Rider Theme.reu` mit korrekter Adressierung ($D400/$D420, Split 1/4 A7,A8) pfeift/rauscht weiter neben einigen Samples. Nicht die Adressierung. Offen; Vergleich auf Gideons Core in SMP-PAN.**
| EF3-EMU | **EF3 in der Emulation (T51, generischer Decoder, nur Banking + EF-Flash).** `carts_board.py easyflash3` nach `carts.py --emit DIR easyflash3` (Programmieren, Boot-Sektor-Erase, 64-KiB-Erase, Chip-Erase = ganze 8 MB). Ein Spiel aus einem Slot als Typ-32-CRT starten. Kein Menue, kein $DE0F, startet Slot 0 (entschieden). | carts_board PASS; Spiel laeuft. | C | 10 min | **Board 2026-10-08 nachts (Claude allein, Lauf 514): carts_board.py easyflash3 PASS ("easyflash3 ok, all passed"). Spiel aus einem Slot als Typ-32-CRT nicht gemacht (REST run_crt vom Sicherheitsfilter blockiert). OFFEN.** **Board 2026-10-08 frueh (Claude allein, Lauf 514): siehe Nacht-Eintrag; Spiel aus Slot weiter offen.** **Board 2026-10-08 frueh (Claude allein, Lauf 514): carts_board.py erneut: easyflash, easyflash3, easyflash_xl ok.**
| DDR2-LOAD | Neuer DDR2-Controller unter Last (OPT-ddr2 §9.5: Video-/Ring-Latenz 2-Eintrag-Controller statt MIG 32): 30 min REU-DMA-Dauerlauf + Timewarp-Aufnahme + HDMI-Bild beobachten (Alex' Test "alle Teile stabil" war kurz). | Kein Flackern/Aussetzer im HDMI-Bild, kein Fehler im REU-Vergleich. | C+A | 30 min | **Board 2026-10-08 frueh (Claude allein, Lauf 514): BESTANDEN (Datenteil) - 30 min REU-Dauerlast bei 64 MHz (eigenes Programm: 256 B stash + fetch + Vergleich ueber 1 MB REU, ca. 1300 Durchlaeufe/s): 2.393.030 Durchlaeufe, ca. 1,2 GB, 0 Fehler. HDMI-Bild nicht beobachtet (niemand am Monitor); Ring dabei aus (A08: REU an = kein Timewarp).**
| LED | T08/T09: Case-LEDs an/aus und Polaritaet, Tastatur-LEDs, SHIFT-LOCK-LED amber bei Lock, sonst dunkel. Nicht in Alex' Bericht 2026-10-06. | Wie OPT-bling Spec §4; Lichteffekte sind absichtlich raus. | A | 5 min | **Board 2026-10-07 abends (Lauf 514, Paket integ-m1-e2b2ca47, App 301ef8c3, trxmon wie integ-m1-app): BESTANDEN: SHIFT-LOCK-LED amber bei Lock, dunkel beim Loslassen; Case-LEDs ok (T08/T09-Board-Punkte erledigt).**
| AUD | Audit-Reste, nicht in Alex' Bericht: T17 Lautsprecher (Pegel gegen Gideon), T03 SD schreiben + Hot-Plug + Card-Detect, T07 USB-Maus/Gamepad, T38 USB-Tastatur zusammen mit physischen Tasten, Reset-Byte (Ctrl+Shift+Alt+Win). | Je ok/nicht ok. **Uneindeutig:** das Audit ist vom 2026-10-04 und teils ueberholt (Tastatur, Freeze-Joystick liefen am 06.10.); ich liste nur, was dort als "untested" steht und seither nicht berichtet ist. Alex kann Punkte streichen. | A | 15 min | **Board 2026-10-07 abends (Lauf 514, Paket integ-m1-e2b2ca47, App 301ef8c3, trxmon wie integ-m1-app): USB-Maus im Menue BESTANDEN (Bewegen, Klick, Rad scrollt); als 1351 am C64 bleiben POTX/POTY $FF - erwartet, T47 nicht gebaut. SD schreiben per FTP + Zuruecklesen BESTANDEN; USB-Stick abziehen/stecken im Menue BESTANDEN; SD-Hot-Plug uebersprungen (Alex: SD nur bei offenem Gehaeuse erreichbar, USB deckt Hot-Plug ab). Lautsprecher-Pegel gegen Gideon: in SMP-PAN verschoben. USB-Tastatur/Gamepad/Reset-Kombi: heute keine Hardware.**

## 1b. T66/U8: Timewarp-Dateien (Stand 2026-11-07 nach der ersten Board-Sitzung)

**Board 2026-11-07 (Paket `t66-12e293fb`, App `0c0f5fc8`), Wasteland EasyFlash von `/SD/C64/`:**
T66-FILES schrieb alle drei Dateien - `.c64re` 2.987.081 B, `.c64rering` 60.828.557 B (21 Eintraege,
Minuten am Schreiben), `.trxring` **0 Bytes** mit "The file could not be written". Danach
`USB1 SanDisk 3.2Gen1 FAILED`: der Stick fiel waehrend des 59-MB-Schreibens vom Bus. T66-LOADSNAP
auf die `.c64re`: **"This file cannot be loaded: Out of memory"**. Die Dateien per FTP geholt und
ausgemessen: 93,7 % bzw. 96,7 % der Datei sind das Cartridge, zweimal bzw. 42-mal, und der
gzip-Mantel besteht nur aus stored-Bloecken (Verhaeltnis 1,000). Befund und Zahlen:
[U8 §1](specs/U8-c64re-v2-state-and-medium.md), Entscheidung [ADR-0067](adr/0067-c64re-format-2-binary-state-and-medium.md).

**T66-FILES, T66-LOADSNAP und T66-LOADRING sind damit erledigt und durch U8-* ersetzt**; das
Ring-Schreiben gibt es nicht mehr. T66-REST, T66-MON, T66-CART, T66-DRIVE, T66-TRX64 und T66-REFUSE
bleiben, pruefen aber jetzt `Save State` / `Load State` statt der drei alten Eintraege.

**Lauf 2026-11-07, 20:01 (Paket `u8dev`):** U8-SAVE **bestanden** -
`/SD/C64/wasteland_ef_v1.0.1-20261107-200156.c64re`, 1.183.369 B, neben dem Image, Datum im Namen,
Koerper-Digest gut, sechs Sektionen, Cartridge **einmal**. U8-LOAD **gescheitert**: "The file's chip
block is not this machine's". Ursache war kein Zustandsfehler, sondern der Textkopf - `%lu`/`%llu`
kennt `small_printf.cc` nicht, jedes Feld dahinter rutschte eins weiter, `blockWords` trug den Wert
von `caps2` (247 statt 58). `tools/c64re_read.py` meldete es beim ersten Lauf, also hat U8-CHECK die
Gegenprobe geleistet, fuer die es da ist. Behoben, neu gebaut als `u8dev2`; beide Zeilen sind damit
wieder offen und mit der neuen Firmware zu wiederholen. Hergang: [U8 §9](specs/U8-c64re-v2-state-and-medium.md).

| ID | Was tun | Erwartet | Wer | Dauer |
|---|---|---|---|---|
| U8-SAVE | Wasteland (oder ein anderes EasyFlash-CRT) von `/SD/C64/` starten, kurz spielen. Menue > C64 Machine > **Save State**. | Fortschrittsbox, dann `~1150 KB written to /SD/C64/wasteland_ef_v1.0.1-<datum>-<zeit>.c64re` - **neben dem Image**, nicht auf dem Stick, und mit Datum im Namen. Maschine laeuft weiter. | A | 10 min |
| U8-LOAD | Am C64 etwas aendern (POKE 53280,1), dann im Browser auf die Datei: **Load State**. | Maschine steht wieder auf dem Stand der Datei **und laeuft weiter** - weitertippen geht. Kein "Out of memory". | A | 10 min |
| U8-FLASH | Im Spiel einen Spielstand speichern (schreibt den EasyFlash), dann `Save State`. Weiterspielen, Spielstand ueberschreiben, dann die Datei laden. | Der Spielstand von der Aufnahme ist wieder da: das Cartridge kommt in der Fassung des Freezes zurueck. | A | 20 min |
| U8-CHECK | Die Datei per FTP holen, `python3 tools/c64re_read.py <datei>`. | `sha256 of the body matches`, Sektionen BLOCK/RAM/COLOR/CARTRAM/CARTROM/DRIVE mit den richtigen Laengen, Exit 0. Die unabhaengige Gegenprobe zum Schreiber. | C | 5 min |
| U8-HEAP | `System Info` vor dem Laden und direkt danach ansehen (Heap). | Die Spitze beim Laden bleibt unter 1,3 MB; der Heap ist danach wieder da, wo er vorher war. | C+A | 10 min |
| U8-OLD | Eine Datei von **vor** dieser Version laden (`rr.c64re` in `/SD/C64/`, 320K, aus trx64). | Laedt weiter - grob, mit `[C64RE] coarse load (no trx64Hw node): ...` auf der Konsole. Format 1 bleibt lesbar. | C+A | 10 min |
| U8-NOCART | Ohne Cartridge am BASIC-Prompt `Save State`, dann laden. | Datei etwa 70 KB (keine Medium-Sektion), laedt zurueck. Ablage: `timewarp/` auf dem ersten Volume, weil es kein laufendes Image gibt. | A | 10 min |
| U9-COLD | **BESTANDEN 2026-11-08** (Paket u9dev5, per Softload). Leerer C64 ohne Cartridge, State geladen: Cartridge aus der `.crt` eingelegt und aktiv, Spiel laeuft weiter, und der EasyFlash-Write-back landet danach in der echten `wasteland_ef_v1.0.1.crt`. Drei Anlaeufe: `set_cartridge()` allein aktiviert nichts (`cart_en` latcht nur unter Reset, cart_slot.v:149), und ein **gehaltener** Reset laesst den State-Bus die Worte ablehnen - der Reset muss ein Puls sein, festgehalten wird ueber `hard_stop()`. Zur Wiederholung: C64 aus/an (kein Cartridge drin), dann im Browser den gespeicherten State laden. | Das Cartridge wird aus seiner eigenen `.crt` eingelegt, der Flash-Inhalt kommt aus der Datei (Fassung des Freezes), die Maschine laeuft weiter. **Kein Reset** - das Intro startet nicht neu. | A | 15 min |
| U9-NOSRC | Die `.crt` wegschieben (umbenennen), dann den State laden, auf die Frage **NO** antworten. | Erst die Frage `This state needs '<name>.crt'. Look for it?`, nach NO klare Absage, **bevor** etwas angefasst wird; die Meldung nennt beide Namen - den Pfad aus der Datei und den daneben gesuchten Dateinamen. Die laufende Maschine bleibt unveraendert. Danach zurueckbenennen, laden geht wieder. | A | 10 min |
| U9-ASK | Die `.crt` in einen anderen Ordner verschieben, State laden, auf die Frage **YES**, im Picker in diesen Ordner navigieren und `<< This folder >>` nehmen. | Der Picker oeffnet im Ordner der `.c64re`, zeigt Ordner **und** `*.crt`-Dateien (Dateien ohne `>`), scrollt bei langen Listen. Nach der Wahl laedt der State, Konsole `[C64RE] '...' is used, from the chosen folder`, Cartridge aktiv. | A | 15 min |
| U9-ASK-FILE | Dasselbe, aber die `.crt` vorher **umbenennen** und im Picker die Datei selbst nehmen (RETURN auf dem Dateinamen). | Laedt mit der umbenannten Datei, Konsole `[C64RE] '...' is used, as chosen`. Zeigt, dass der Dateiname aus dem State nicht passen muss. | A | 10 min |
| U9-ASK-ESC | Frage mit YES, dann im Picker **RUN/STOP**. | Picker zu, Absage wie U9-NOSRC, Maschine unveraendert. Mit der Menue-Taste statt RUN/STOP dasselbe. | A | 5 min |
| U12-UA972 | Tonys Testprogramm aus GideonZ/1541ultimate#972 (`ua_972_check.prg`, sha256 `bc1e0806...`) laden und starten. Braucht nur die App, kein neues Bitstream. | **Erwartung heute: faellt durch** - roter Rand, das Programm bleibt in seiner Warteschleife haengen. Es liest `$DF20` und will Bit 0 **und** Bit 1 (beide Stimmen); unser Statusregister liefert nur das Bit der gelesenen Stimme (U12 Q5). Q5 ist entschieden und gebaut (Maske, ADR-0069, 2026-11-14, Branch `u12`); braucht einen Bitstream mit der Maske. Erwartung dann: gruen, das Programm laeuft durch. Bitte Randfarbe melden und ob es haengt. | A | 10 min |
| U13-MON | Braucht ein Bitstream mit U13 (CI-Lauf). Turbo Control "TurboEnable Bit", REU und Ultimate Audio an. Ein kleines Programm schreibt `$D030`=0, `$D031`=$70 und kopiert danach `$D000-$DFFF` byteweise mit der CPU nach `$4000-$4FFF`. Dann trxmon (C= O): `m d000 dfff` und `m 4000 4fff` vergleichen; `m dc0d dc0d` zweimal, danach weiterlaufen lassen. | `$D030` zeigt `FE`, `$D031` `70` (vorher `FF FF`). Die Bytes stimmen mit der CPU-Kopie ueberein bis auf die, die sich mit der Zeit aendern (Rasterzeile, Timer, OSC3/ENV3, offener Bus). `--` nur bei einem SID-Chip im Sockel oder einem Modul im Port. `$DC0D` zweimal gelesen: beide Male gleich (der Monitor loescht die Flags nicht). Kein Ruckeln nach dem Weiterlaufen. | A | 15 min |
| U11-HEAR | Braucht ein Bitstream mit U11 (CI-Lauf). Heartbeat-Demo (16-Bit-Samples) und eine MOD-Song der App laufen lassen, danach Maniac und Knight Rider wie bei T25.6. | Klingt wie vorher - kein neues Rauschen, keine Aussetzer, Loops und Release unveraendert. U11 aendert nur Samples an ungeraden Adressen, und die schreibt keiner der Player; diese Zeile ist die Regression, nicht der Nachweis. | A | 20 min |
| U9-BESIDE | Eine `.c64re` von TRX64 (voller Mac-Pfad in `source`, `/Users/...`) zusammen mit ihrer `.crt` in **einen** Ordner auf der SD legen, dann laden. | Laedt. Auf der Konsole `[C64RE] '/Users/...' is not there; '/SD/.../<name>.crt' is used instead`, Cartridge eingelegt und aktiv. Nur dieser eine Ordner wird geprueft - die `.crt` eine Ebene hoeher legen und es wird wieder abgelehnt. | A | 10 min |
| U9-TYPE | Ein anderes Cartridge stecken (anderer Typ), dann einen State von einem Typ laden, den dieser Build nicht zurueckholen kann - oder eine Datei von vor U9 auf die falsche Maschine. | Absage mit beiden Nummern: "The file is of cartridge type XX; this machine has YY". Nichts geschrieben. | A | 10 min |
| U9-DISK | Mit einem D64 in Laufwerk A speichern. Image auswerfen, dann den State laden. | Das Image ist wieder gemountet, mit demselben Modus (ro/rw), und der Laufwerks-Zustand sitzt **danach** drauf - das Laufwerk haengt nicht. | A | 15 min |
| U9-SET | UCI aus, State speichern. UCI an. State laden. | UCI ist wieder aus, im Menue steht `set by the loaded state`. **Reset C64**: bleibt aus (wie ein Cartridge). **Reboot C64**: deine eigene Einstellung ist zurueck, der Hinweis weg. Der Flash wurde nie beschrieben. | A | 15 min |
| U9-GATE | Ein Cartridge stecken, das nicht auf der Liste steht (Action Replay, Final Cartridge, Dinamic, C64MegaCart ...), dann `Save State`. | Absage **vor** dem Schreiben: "A state of this cartridge (type XX) cannot be loaded back yet". **Keine Datei** entsteht. | A | 10 min |
| U9-GMOD | GMod2-Spiel starten, im Spiel speichern (schreibt den EEPROM), `Save State`. Weiterspielen, anderen Stand speichern, dann die Datei laden. | Der Stand **von der Aufnahme** ist wieder da: der EEPROM reist als eigene Sektion mit (2048 Bytes). Datei enthaelt `EEPROM` laut `tools/c64re_read.py`. | A | 20 min |
| U9-REPORT | Einen State laden, bei dem etwas fehlt (z. B. D64 geloescht). | Maschine laeuft trotzdem, und ein Popup sagt, was nicht zurueckkam. Konsole hat die Details. | A | 10 min |
| U8-FAIL | Waehrend `Save State` schreibt den Stick ziehen (nur wenn du magst - der Fehlerpfad ist sonst schwer zu treffen). | Fehlermeldung, und **keine Datei** bleibt liegen. | A | 5 min |

### Die alten T66-Zeilen, soweit sie noch gelten

Die Host-Banken decken ab, was rein rechnerisch ist (Inflate gegen zlib, Knoten-Bauer gegen die
Bitpositionen der Gateware, Ring-/Alignment-Arithmetik, SHA-256, beide 6502-Stubs im Interpreter,
dazu U8/U9s siebzehn Formattests). Was hier steht, kann nur das Board beantworten. **U8-SAVE legt jetzt
die Datei an, die die folgenden brauchen**, nicht mehr T66-FILES.

| ID | Was tun | Erwartet | Wer | Dauer |
|---|---|---|---|---|
| T66-REST | `./run-tests -s timewarp-files <host>` (grosse Datei auf den Stick: `--dir /Usb0`). | Suite PASS. Sie prueft genau den Unterschied oben und nach jedem Laden, ob das Geraet noch antwortet und der Ring wieder laeuft. Ohne Engine oder mit eingeschaltetem REU ueberspringt sie sich selbst (A08). | C | 10 min |
| T66-MON | trxmon: `dump <p>.c64re` (schreibt jetzt Format 2), `undump <p>.c64re`, `ringdump /Usb0/a.c64rering 4 5`, `ringload /Usb0/a.c64rering #0`, `ringsave /Usb0/b.trxring`, `ringload /Usb0/b.trxring`. | Jeder Verb antwortet mit der TRX64-Textform; `ringload` einer `.trxring` sagt "the ring is back from ..." und Timewarp kann danach zurueck, `ringload` einer `.c64rering` sagt "restored 1 anchor(s)". | C+A | 10 min |
| T66-CART | EasyFlash-CRT laden (z. B. Timo's Castle), etwas spielen, `Save State`. Dann das Spiel weiterlaufen lassen (moeglichst mit einem Speicherstand, der den Flash beschreibt) und die Datei wieder laden. | Der Flash-Inhalt ist der von der Aufnahme - das ist der einzige Teil, den der Ring selbst nicht zurueckholen kann (im Log stehen keine Flash-Schreibzugriffe). Konsole zeigt keine Fehlzeile. Gegenprobe: dieselbe Datei mit einem **anderen** Cartridge-Typ gesteckt laden -> klare Absage "The file is of cartridge type XX; this machine has YY". | A | 20 min |
| T66-DRIVE | Laufwerk A an, ein Spiel mit Schnelllader von D64 starten. Waehrend es laedt: `Save State`. Konsole (UART) mitlesen. Danach die Datei laden. | Entweder "drive A runs in its ROM ..." (dann traegt die Datei nur das Laufwerks-RAM - kein Fehler) oder die Registerwerte sind drin und das Laufwerk laeuft nach dem Laden weiter. **Keinesfalls:** haengendes Laufwerk, Dauerleuchten der LED, Maschine steht. Wenn das Laufwerk haengt: Befund notieren (PC, was lief) - der Stub ist die einzige Stelle, die das Laufwerk anfassen kann. | A | 20 min |
| T66-TRX64 | Eine `.c64re`, die **TRX64** geschrieben hat (aus der TRX64-Sitzung), auf den Stick und laden. Vorher muss Timewarp gelaufen sein. | Grober Ladeweg: Maschine uebernimmt CPU, CIAs, VIC-Register, Farb-RAM und RAM; Konsole sagt "coarse load (no trx64Hw node): ..." und was nicht zurueckkommt (Rasterposition, Pixel-Pipeline, SID, Laufwerk). Ohne laufenden Ring: "No frame of this machine to build on: let Timewarp run first". Fremde Maschine: "The file is for machine ..., not c64-pal". | C+A | 15 min |
| T66-REFUSE | REU einschalten, dann Laden und Speichern versuchen (Menue und REST). Danach REU aus. | Ueberall die A08-Absage, nichts wird geschrieben, Maschine unveraendert. | C | 5 min |

## 1c. U24: C64RE steuert trx64u (braucht eine trx64u-`.cor` mit U24 und SDK 0.6.1)

**Replaced by 1d (U46, 2026-12-20).** C64RE no longer drives trx64u through REST, a bridge or the UDP ident
([U46](specs/U46-c64re-native-rpc.md) D1, D6): these rows are not run; 1d covers them, Wasteland included. U24-MON's
expectation no longer holds either: a connection without the token is refused at the handshake (-32010), there is no
refusal per method.

| ID | Was | Erwartung | Wer | Zeit |
|---|---|---|---|---|
| U24-SELECT | In C64RE `runtime_backend list`, dann `probe` ohne Token, dann `select` mit dem Token (`POST /v1/ui/grant`). | `list` findet das Board, `probe` ohne Token meldet, dass es einen will, `select` mit Token waehlt "monitor". | C+A | 5 min |
| U24-BASIC | `PRINT 1+1` in BASIC tippen lassen; PRG hochladen und starten; `load_prg` hochladen. | `2` auf dem Schirm; das PRG laeuft; nach `load_prg` steht READY, nichts gestartet. | C+A | 10 min |
| U24-MEDIA | EasyFlash-CRT hochladen und starten; D64 hochladen, mounten, `LOAD"$",8`. | CRT startet; Verzeichnis erscheint. | C+A | 10 min |
| U24-INPUT | In einem Spiel Joystick Port 2 per C64RE; ein Bild aus dem Video-Stream. | Figur bewegt sich; Screenshot zeigt den Schirm. | C+A | 10 min |
| U24-MACHINE | Reset, Reboot, Power off aus C64RE. | Laufen ohne Rueckfrage am Schirm (Token = Zustimmung, D4); `POST /v1/ops/...` fragt weiter. | C+A | 5 min |
| U24-MON | Monitor-Verbindung mit Token: Checkpoint setzen und zurueckspringen; dann ohne Token verbinden und dasselbe. | Mit Token geht es; ohne Token Absage mit `t=<token>` im Text. | C+A | 10 min |
| U24-WASTELAND | Wasteland-CRT: im Intro SPACE, auf dem Titel S und R, alles per C64RE. | Ein neuer Spielstand wird angelegt. | C+A | 10 min |

## 1e. T56: Laufwerk A als 1541, 1571 oder 1581 (CI-Build des Branch `t56-drive-1571-1581`)

**BESTANDEN 2026-12-24** (Alex: "board ok"), PR #73 gemerged.

Core: `/SD/cores/trx64u-t56.cor` (Lauf 51478849670, 6e47474d), ROMs samt `1571.bin` und `1581.bin` (je 32 KB) in `/SD/cores/trx64u-t56/roms/`; per FTP hochgeladen 2026-12-24. Spec: [T56](specs/T56-drive-1571-1581.md) §2.

| ID | Was | Erwartet | Wer | Dauer |
|---|---|---|---|---|
| T56-S1 | Drive model Auto, eine `.d71` mounten, `LOAD"$",8`, ein Programm von Seite 2 laden. | Das Laufwerk ist eine 1571, das Programm laeuft. | A | 5 min |
| T56-S2 | Eine `.d81` mounten, ein Programm laden, auswerfen. | 1581; nach dem Auswerfen wieder 1541. | A | 5 min |
| T56-S3 | Drive model der Reihe nach 1541, 1571, 1581; je `OPEN15,8,15,"UI"` und den Kanal lesen. | Die DOS-Zeile des gewaehlten Laufwerks; die Wahl bleibt beim Diskwechsel. | A | 5 min |
| T56-S4 | Ein Spiel mit 1541-Schnelllader. | Laedt wie mit 0.4.4. | A | 5 min |
| T56-S5 | `.c64re` speichern und laden, einmal mit `.d71`, einmal mit `.d81` im Laufwerk. | `.d71`: weiter wie vorher. `.d81`: Disk ist drin, die Meldung nennt "the 1581's own memory". | A | 5 min |

## 1d. U46: C64RE drives trx64u over the RPC (CI build of branch `u46-c64re-rpc`, C64RE after its change)

**PASSED 2026-12-20** (build 118e3958); the immediate re-select is C64RE's (spec 923, Alex: U46 done). Results in [U46](specs/U46-c64re-native-rpc.md) §9.

Alex and the C64RE session together. What is built and what each answer means: [U46](specs/U46-c64re-native-rpc.md) §3 and
the manual, [6. Connecting C64RE](manual/06-monitor.md#connecting-c64re).

**Before.** (1) The CI build of `u46-c64re-rpc` as `/SD/cores/trx64u-u46.cor`, its ROMs in `/SD/cores/trx64u-u46/roms/`;
start it from the MultiCore menu. (2) The core's folder is `/SD/cores/trx64u-u46/`, so this core has its own token: one
`POST /v1/ui/grant` to the board's address answers `{"token":"..."}`; once `/SD/cores/trx64u-u46/ui.token` exists the
grant is refused and the token is in that file. Uploads land in `/SD/cores/trx64u-u46/c64re/`. (3) C64RE with its U46
change (U46 §4 "C64RE"), given the board's address. The Mac running C64RE must receive UDP from the board (same subnet,
no firewall), else it has no picture. (4) Test media from C64RE's own test files, no game data in this repo: a D64 with
a directory, a BASIC PRG, a machine-code PRG, an 8 KiB CRT, an EasyFlash CRT, the 4 MB test CRT, and Wasteland's EasyFlash CRT for C64RE to upload.

| ID | What | Expected | Who | Time |
|---|---|---|---|---|
| U46-TOKEN | C64RE selects the board without a token, then with a wrong one, then with the right one. | No token: -32010 `token missing: connect with t=<token> (the UI service's token)`, close 1008. Wrong: -32011 `token refused: t= is not the UI service's token`, close 1008. Neither holds the board: the next try gets in. With the token: `ping` answers, C64RE has the board. | C+A | 5 min |
| U46-BUSY | While C64RE holds the board, a second client connects, with or without the token (a second C64RE session, or a WebSocket client). | -32001 `port 4312 is held by <C64RE's client name> (<address>:<port>) (trxmon serves one RPC connection at a time)`, data `{"port":4312}`, close 1013. The first session keeps working. | C+A | 5 min |
| U46-PING | Read `ping`. | `device`: `core` "TRX64U", `core_version` the CI build's, `firmware_version` and `firmware_git` the base's, `product` the board's name; `video` on a PAL machine `c64-pal`, `cpuHz` 985248, `canvas` 384 x 272. `limits`: `max_upload` 8454144, `max_chunk` 11904. `capabilities.methods` has the 21 device methods (`stream/`, `upload/`, `media/`, `runtime/run_prg`, `session/load_prg`, `session/drive_*`, `session/reset`, `session/power`, `session/type`, `session/key_*`, `session/release_keys`, `session/joystick_*`). | C | 5 min |
| U46-STREAMS | C64RE starts the video and the audio stream (`stream/start` to its own address), shows the screen (`runtime_render_screen`), plays something with sound; then `stream/stop` for both. | `message` "Streaming to <ip>:<port>"; the picture is the C64's screen, the sound comes. After the stop no more packets arrive. | C+A | 10 min |
| U46-DISK | Upload the D64 (`upload/begin`, `upload/chunk`, `upload/end`), `media/mount` it on unit 8, type `LOAD"$",8` and `LIST`. Then `session/drive_status`. | `upload/end` answers `/SD/cores/trx64u-u46/c64re/<n>-<name>.d64`. The directory lists. `drive_status`: `powered` true, `type` "1541", `disk` with that path and `format` "d64". | C+A | 10 min |
| U46-PRG | Upload the BASIC PRG, `runtime/run_prg`; then the machine-code PRG with `run` "$xxxx" (its entry). | BASIC: `action` "BASIC RUN", the program runs. Machine code: `action` "g $xxxx", it runs from there. Each `upload/begin` removes the PRGs uploaded before it (no medium holds them). | C+A | 10 min |
| U46-LOADPRG | Upload a PRG, `session/load_prg`; then type `RUN`. | `reset: true`, `endAddress` = load address + bytes - 1; READY, the program does not run until `RUN` is typed. | C+A | 5 min |
| U46-CRT | Upload the 8 KiB CRT, `media/mount`; one more `upload/begin` (then abort it); `media/unmount` with `role` "auto"; `upload/begin` again. Then the EasyFlash CRT and the 4 MB test CRT the same way. | The cartridge starts (cold start), `slot` "cartridge". The `upload/begin` while it runs keeps its file; after the unmount the machine is at READY without the cartridge, and the next `upload/begin` removes the file. Both large CRTs upload and start. | C+A | 20 min |
| U46-DRIVE | With the D64 mounted: `session/drive_power` `on` false, type `LOAD"$",8`; `on` true, `LOAD"$",8` again; `drive_power` without `on`; `session/drive_reset`; `LOAD"$",8`. | Off: `powered` false, the menu's **Drive** says Disabled, `?DEVICE NOT PRESENT ERROR`. On: `powered` true, Enabled, the directory loads (the disk stayed in). Without `on`: `reinitialized` true. After the reset the directory loads. | C+A | 10 min |
| U46-RESET | Type `POKE49152,77`, `session/reset` `mode` "soft"; `PRINT PEEK(49152)`. The same with `mode` "cold". | Both: READY, `77` (on trx64u both are the same reset; RAM stays), `c64Cycles` in the answer. | C+A | 5 min |
| U46-TYPE | `session/type` `?CHR$(147)` and `PRINT 6*7` with RETURN; then a text with `"`, `!`, `$`, `£`; then one with `{`. | Screen cleared, `42`, READY. The shifted characters and `£` appear as typed. `{`: -32602 naming the character, nothing typed. | C+A | 5 min |
| U46-KEYS | `session/key_down` CRSR_RT, wait 2 s, `session/key_up` CRSR_RT. Then `key_down` RUN_STOP, `key_down` RESTORE, `key_up` RUN_STOP. | The cursor runs right while the key is down and stops at the `key_up`; `pressed` is `["CRSR_RT"]`, then `[]`. RUN/STOP + RESTORE: the warm start (screen cleared, READY). | C+A | 5 min |
| U46-JOY | At READY: `session/joystick_set` port 2 `up`; read `$DC00` (`session/read_memory`, lens `io`) at once after the answer, then 20, 100 and 200 ms after it. The same with `fire`, then `session/joystick_clear`. Then port 1 `down`, read `$DC01`. Then in a game: joystick port 2. | The base writes the port register when the call comes, so the value should be in the first read: `$7E` for up, `$6F` for fire, `$7F` after the clear (the KERNAL leaves column 7 driven); port 1 down `$FD` (port 1 shares the keyboard's row lines: at READY the KERNAL may type a character for it). C64RE saw 100-200 ms of lag under the emulator: write down at which read the value appears. In the game the figure moves. | C+A | 15 min |
| U46-MON | A checkpoint captured, the machine run on, the checkpoint restored (the debugger over the same connection). | The machine is back at the checkpoint. | C+A | 5 min |
| U46-RESEL | C64RE releases the board and selects it again at once. | It gets the board back; no -32001 naming itself. | C+A | 5 min |
| U46-END | `key_down` SPACE, `joystick_set` port 2 `fire`, both streams started, an upload begun and not ended; then C64RE's connection ends (release, or the session closed). Connect again and read `$DC00`, `$DC01` and the folder (trxmon `ls`). Then: while connected, pull the network cable for 60 s, plug it in, connect another client. | After the end: no more spaces, `$DC00` `$7F`, `$DC01` `$FF`, no more stream packets, the open upload's file is gone from the folder; the machine and the mounted disk stay. Cable: the other client gets in after the first was dropped (50 s without a byte), and the first one's keys and streams are let go. | C+A | 15 min |
| U46-WASTELAND | Wasteland as U24-WASTELAND: upload the CRT, start it; in the intro SPACE, on the title S and R, all by C64RE. | A new save game is made. The running CRT stays in the folder over the next `upload/begin`. | C+A | 10 min |
| U46-POWER | Last: `session/power` `op` "on", then `op` "off". | "on": -32013 `the board cannot switch itself on`. "off": the answer arrives, the board switches off about 200 ms later. Alex switches it on again. | C+A | 5 min |

## 1f. U48: C64MegaCart mit trex_crt 1.2 (Issue #75, Mike)

**BESTANDEN 2026-12-25** (Mike, echte Karte mit 2 MB, Core 0.4.5-dev+77025d69 und trex_crt 1.2): Erkennung, FLASH aus dem Tool, und das Programm auf der
Karte beschreibt den Flash aus dem C64. Nicht einzeln gemeldet: Start der gedumpten `.crt` (S2) und Aus- und Einschalten nach dem Schreiben (S4).

`trex_crt.u2a` in `<Core-Ordner>/apps/` ersetzen, z. B. `/SD/cores/trx64u/apps/`, dann den Core neu starten. Details: [U48](todo/U48.md).

| ID | Was | Erwartet | Wer | Dauer |
|---|---|---|---|---|
| U48-S1 | Karte mit laufendem Programm, Dump Cartridge. | Keine Meldung "No cartridge"; "C64MegaCart", 256 Baenke. | Mike | 2 min |
| U48-S2 | F3, als Typ 88 dumpen, die `.crt` starten. | 256 Baenke gelesen; das Programm laeuft wie von der Karte. | Mike | 10 min |
| U48-S4 | **Neuer Bitstream** (Port-Fix), ohne Tool: das Programm auf der Karte in ihren Flash schreiben lassen, dann aus- und einschalten. | Schreiben laeuft durch, die Daten sind nach dem Einschalten noch da. | Mike | 5 min |
| U48-S3 | **Neuer Bitstream**, erst nach S2 und S4: die gedumpte `.crt` zurueckschreiben, F5. | "Write complete", "All banks verified OK"; die Karte startet. **Loescht die Karte**, der Dump muss vorher gesichert sein. | Mike | 30 min |

## 1k. U53: SID-Typ im Sockel bleibt gespeichert

Braucht eine `.cor` mit U53 und einen SID im Sockel; der Fall mit dem abgeschalteten Sockel nur mit einem 6581.

| ID | Was | Erwartet | Wer | Dauer |
|---|---|---|---|---|
| U53-S1 | Core starten, den Sockel des 6581 einschalten, Einstellungen speichern, Core neu starten. | Beim ersten Start "SID changed. Please review settings" und der Sockel ist aus. Beim zweiten Start keine Meldung, der Sockel bleibt an. | Alex | 5 min |

## 1g. U49: trx64u ohne Gideons REST-Routen (Issue #69, SDK 0.8.1)

Den Core des CI-Laufs starten. Details: [U49](todo/U49.md).

| ID | Was | Erwartet | Wer | Dauer |
|---|---|---|---|---|
| U49-S1 | Core starten, Menue oeffnen, ein Programm oder eine CRT starten, Reset aus dem Menue. | Alles wie vorher. | Alex | 3 min |
| U49-S2 | C64RE verbinden, ein Programm laden, Bild und Ton ansehen. | Alles wie vorher. | Alex | 3 min |
| U49-S4 | Die umgebauten Cartridge-Tests: `python3 designs/c64_basic/sim/cart/carts.py --emit DIR`, `python3 tests/cart/carts_board.py DIR`, `tests/run_cart_tests.sh`. Kein Cart im Port. | "all passed", dreimal PASS. Im Emulator nicht pruefbar. | Claude/Alex | 10 min |
| U49-S3 | Im Browser `http://<board>/v1/version?t=<token>` oeffnen. | 404 "No such route". | Alex | 1 min |

## 1h. U50: Snapshot- und Ring-Dateien ueber die RPC

Details: [U50](todo/U50.md). Dateien nicht in den Ordner `c64re` des Cores schreiben, der naechste Upload raeumt ihn.

| ID | Was | Erwartet | Wer | Dauer |
|---|---|---|---|---|
| U50-S1 | Ueber die RPC oder im Monitor (F4) `dump /SD/u50.c64re`, etwas am Bild aendern, `undump /SD/u50.c64re`; einmal ohne, einmal mit EasyFlash-CRT. | Kein "Out of memory"; die Maschine steht wieder wie beim Dump. | Claude/Alex | 5 min |
| U50-S2 | `ringdump /SD/u50.c64rering 2 25`, dann `ringload /SD/u50.c64rering`; `ringsave /SD/u50.trxring`, dann `ringload /SD/u50.trxring`. | Beide laden; nach der `.trxring` laesst sich Timewarp zurueckspulen. | Claude/Alex | 5 min |

## 1i. U51: Ring-Dateien fuer TRX64, Download ueber die RPC

Details: [U51](todo/U51.md).

| ID | Was | Erwartet | Wer | Dauer |
|---|---|---|---|---|
| U51-S1 | Mit EasyFlash-CRT `ringbuffer/dump`, die Datei mit `download/*` holen, in TRX64 laden. | TRX64 laedt sie, das Spiel laeuft dort weiter. | Claude/Alex | 5 min |
| U51-S2 | Dasselbe mit einer GMod2-CRT, die einen Spielstand hat. | Wie S1, der Spielstand ist in TRX64 da. Im Emulator nicht pruefbar. | Claude/Alex | 5 min |
| U51-S3 | Eine Ring-Datei von TRX64 mit EasyFlash-CRT hochladen, `ringbuffer/restore`. | Das Spiel laeuft auf dem Board weiter. | Claude/Alex | 5 min |

## 1l. U55: SDK 0.10.0, ein Zugangsschluessel fuers Board

Braucht den MultiCore-Host ab 0.4.0. Details: [U55](todo/U55.md).

| ID | Was | Erwartet | Wer | Dauer |
|---|---|---|---|---|
| U55-S1 | Im Host F8, Network, Access key: Schluessel machen. Core starten, C64RE mit dem Schluessel verbinden. | C64RE verbindet, Bild und Ton kommen. | Alex | 5 min |
| U55-S2 | F1: Reset, dann Restart Core. | Beide sind die ersten zwei Zeilen; Restart Core startet den Core neu, eingelegte Medien bleiben. | Alex | 2 min |
| U55-S3 | Im Browser `http://<board>/` oeffnen, PIN eingeben. | Menue, Laufwerke und Einstellungen des Cores. | Alex | 2 min |
| U55-S4 | Update ueber einen Core mit trex_crt 1.1, dann F7. | trex_crt meldet Version 1.2. | Alex | 2 min |

## 1m. U56: SIDKick und Webseite des Cores

Braucht eine `.cor` mit U56, S1 bis S3 einen SIDKick im Sockel. Details: [U56](todo/U56.md).

| ID | Was | Erwartet | Wer | Dauer |
|---|---|---|---|---|
| U56-S1 | Musik laufen lassen, im Menue "SID Socket n: SidKick", Emulation mode zwischen 6581 und 8580 wechseln. | Der Klang aendert sich. | Alex | 3 min |
| U56-S2 | Mit 6581 Reset im Menue, dann Reset am Board, dann eine CRT starten; jedes Mal Musik anhoeren. | Klingt jedes Mal nach 6581. | Alex | 5 min |
| U56-S3 | "As in the chip" waehlen, Reset. | Klingt wie vom Chip selbst eingestellt. | Alex | 2 min |
| U56-S4 | Webseite des Hosts im Browser offen lassen, trx64u starten; danach zurueck in den Host. | Die Seite wechselt von selbst zum Core und wieder zurueck. | Alex | 2 min |

## 1j. U52: C64RE auf dem Board wie im Emulator

Details: [U52](todo/U52.md).

| ID | Was | Erwartet | Wer | Dauer |
|---|---|---|---|---|
| U52-S1 | C64RE verbinden, Bild und Ton starten. | Beides kommt sofort. | Alex | 2 min |
| U52-S2 | Ein EasyFlash-CRT (1 MB) aus C64RE starten; `ms` von `upload/end` und `media/mount` notieren. | Das Spiel startet; die Zeiten stehen danach in der Spec (D8). | Claude/Alex | 5 min |
| U52-S3 | Im EasyFlash-Spiel speichern, dann in C64RE auswerfen. Dasselbe mit GMod2 (EEPROM). | Der Spielstand ist in der Datei auf dem Mac und nach erneutem Start da. | Alex | 10 min |
| U52-S4 | Diskette aus C64RE einlegen, im Spiel speichern, bei eingelegter Diskette holen. Einmal mit D81. | Der Spielstand ist in der Datei auf dem Mac, die Diskette bleibt drin. | Alex | 5 min |
| U52-S5 | Nach S4 den Core neu starten. | Laufwerk leer, keine Fehlermeldung. | Alex | 2 min |

## 2. Echte Carts am Port (T16 Abschlusssession, T57 B1-B10)

Skript: `tests/cart/t16_session.sh plan | all --write | run --cart X --stages full --write`, Doku T16-board-session.md ("Final session").
Version `T16_VERSION=integ-m1-latest` (nach V1). **V2 zuerst** (Skript kaputt). Alex: stecken, einschalten, Tasten, Ja/Nein-Fragen zum Bild,
einmal im Spiel speichern, Power-Cycle. Erfolg einer Stage = PASS im Report `~/.cache/trx64-t16/<cart>/`. Baseline-Hashes der Dumps
stammen aus Maerz 2026, Herkunft ungeprueft; Abweichung ist nur WARN. EF3 ist nicht Teil (Alex 2026-10-04). Gideon-Core-Vergleich entfaellt (Alex).

Reihenfolge: rom16, ef1, megabyter, gmod2. Wer: **C+A** (Skript fuehrt, Alex Tasten).

| Cart | Stages (`full`) | Was Alex macht | T57 | Dauer |
|---|---|---|---|---|
| rom16 C64anabalt (16K ROM) | pre boot port dump app_up app_dump app_pref soak pause100 matrix internal | stecken, Bild-Fragen; trex_crt per Tasten starten (Menu, F5 Tasks, C64 Machine, Dump Cartridge; erstes Mal Datei-Browser, `trex_crt.u2a`, Run App), F1/F3 dumpen, Datei mit "Write to Cartridge" oeffnen und nur F5 (Verify); Internal-Pref: Dumper muss "port is not enabled" melden | B1 B2 B3 B4 B5 | 45 min |
| ef1 Timo's Castle | pre boot port dump app_up app_dump app_pref write app_write app_err ingame powercycle persist soak pause100 matrix internal | wie oben plus: Test-CRT und dann Backup-CRT schreiben (Datei-Browser, "Write to Cartridge", F3, F5; Verify OK), CRT ohne Chips oeffnen (muss abgelehnt werden), im Spiel Highscore speichern, Power-Cycle | B1-B10 | 75 min |
| megabyter Lykia | pre boot port dump app_up app_dump app_pref write app_write app_err ingame soak pause100 matrix | wie ef1; im Spiel speichern, falls Lykia das kann. Erstmals mit Q8 ($01=$35 verbirgt ROML, Schreiben war am 2026-10-04 NICHT moeglich) | B2 B6-B10 | 65 min |
| gmod2 Sam's Journey | pre boot port dump app_up app_dump app_pref write eeprom app_write app_err ingame powercycle persist soak pause100 matrix | wie ef1; EEPROM-Wort-Test; Flash-Sektor evtl. keiner frei (dann bricht `write` ab, `eeprom` laeuft) | B1 B6-B10 | 75 min |

Summe 260 min bei vollen Soak-Zeiten, `--quick` ca. 200 min, nur lesen (ohne --write) ca. 90 min.

Was diese Session zusaetzlich belegt (alles bisher **nie** auf einem echten Port-Cart bestaetigt):
- Lens-Fix (Wurzel `trx_sys.v`, einzelne Bytes $00): bestaetigt erst durch den ersten langen `dump` (Pass 1 DMA gegen Pass 2 Lens, 0 Mismatches).
- Q8: DMA-Schreiben von `$00/$01` bei MegaByter/GMod2 (MegaByter-Schreiben war 2026-10-04 nicht moeglich).
- Freeze/Maschinenpause mit echtem Cart am Port (SLIM §6.5), `matrix`-Stage.
- T57 Writer-Fix (2026-10-09, Branch t57-crt-stream): `t16_backup_ef1.crt` (Kopie auf dem Stick, vollstaendige 1.050.688-Byte-CRT) mit dem reparierten Writer auf Alex' leeres Timo's Castle EF1 schreiben (Konsole: "CRT: 128 chips", Schreibanimation, "Write complete"), F5 muss "Verify OK" melden, das Spiel muss laufen. Das ist der Restore fuer die geloeschte Karte. Dazu CRT ohne Chips oeffnen: muss abgelehnt werden, ohne zu loeschen.
- T57 CRT-Pruefung beim Oeffnen (2026-10-10, Branch t57-validate-open): `trex_crt.u2a` liegt in /Flash/apps. Dateibrowser, `t16_bad_ef1.crt` (leere CRT), `t57_cut_ef1.crt` (abgeschnitten), `t57_type0.crt` (Typ 0) auf dem Stick: "Write to Cartridge" muss ein Popup mit Grund zeigen und zurueck in den Browser gehen, ohne Writer-Bildschirm, ohne RUN/STOP. Danach `timo_restore.crt` (gueltig): Writer oeffnet wie vorher, F3/F5 wie beim Writer-Test oben. **Am Board 2026-10-10 (Claude, per Telnet-Menue, Maschine per REST pausiert): die drei ungueltigen Dateien zeigen das Popup und gehen zurueck in den Browser; die gueltige 1-MB-CRT oeffnete den Writer nach 2,4 s. Das Cart war nicht zu sehen ("No cartridge on the pins"), das echte Schreiben ist ungetestet - NACHTEST.**
- T57 B3: App aus Freeze-Menue **und** per REST (`PUT /v1/apps/trex_crt:run`; Spec merkt: REST-App hat keinen Bildschirm).
- Spiel-Speichern auf der TRX64-Plattform mit dem ROM_WR_EN-Standard "immer an".
- T16 R21 (CIA_RSTn) und Port-RESET-Sense P20 mit Cart: nur beobachtet, nicht getrieben.

**Zusatz EF3 am Port fuer Alex' EAPI-Debug (2026-10-07, Ziel von Alex: "ich will meinen EAPI-Bug mit dem echten EF3 debuggen"):** **vorher T51 §7 Schritte 1-2: kompletter Dump als Typ 90 (zweimal, `cmp`), `tools/ef3_image.py info`; Schritt 4 (Chip-Erase der echten Karte) NUR auf Alex' ausdrueckliches Go.** Dann: echte EF3 stecken, Erkennung/Lens-Lesen pruefen (Slot 0 Menue sichtbar, Bank-Wechsel ueber $DE00/$DE01), trxmon: Observer auf Schreibzugriffe $DE00-$DE02 und auf die Flash-Befehlsfolgen ($AAA/$555 im ROML/ROMH-Fenster), Trace an, einen EAPI-Speichervorgang des betroffenen Spiels mitlaufen lassen, Breakpoint im EAPI-Code im RAM. Erwartet: jede Flash-Befehlsfolge im Log mit Bank/Slot, Spiel laeuft weiter. Bisher nur mit EasyFlash 1 board-getestet, EF3 war in der T16/T57-Sitzung ausgenommen (B11). Dauer ca. 20 min. Wer: A + C.

**Zusatz T60 x T16 (REU-Block und echtes Cart, 2026-10-06):** vor dem ersten Stecken eine .reu laden (z. B. `/USB1/idi8b/heartbeat-demo/maniac.reu`, Claude vergleicht DDR2 0x1000000 mit der Datei), REU Enabled. Mit Cart am Port: Erwartet REU aus (c64.cc:399, T33-Regel "ein Modul im Port"), $DF00 antwortet nicht als REU, die REU-Daten im Block bleiben **unangetastet** (Vergleich nach dem Cart wieder gleich; ein Port-Cart nutzt den Block nicht). Nach dem Abziehen: REU wieder an, Daten noch da. Dauer ca. 5 min, einmal mit dem ersten Cart.

**T72 (ADR-0053, Lauf siehe T72.md):** Alex' gespeicherte Einstellungen unveraendert (RAM Expansion Unit, Map Ultimate Audio, Command Interface alle Enabled), echtes Timo's Castle (EF1) im Port, Preference Auto: "Reset Highscore" funktioniert, danach System Info > Cartridge zeigt die drei unter "Incompatible:" und im Menue (Freeze und Overlay, C64 and Cartridge Settings) zeigen RAM Expansion Unit, Command Interface und Ultimate Audio "Disabled (cartridge)" grau; Enter/Links/Rechts darauf: Popup "Off while a cartridge runs.", Wert bleibt; ohne Cart zeigen sie wieder Enabled und lassen sich aendern (REST `GET /v1/configs/C64%20and%20Cartridge%20Settings/Command%20Interface`: current Enabled, effective nur mit Cart). Dazu `python3 tests/cart/t72_board.py` (C, braucht REST und optional JTAG): CPU-Routine ueber trxmon (lens=cart und REST-Read liefern dort nur RAM): mit Cart liest die CPU das Muster bei $DF80 zurueck (0 von 124 falsch), $DF1D ist nicht $C9; Einstellungen lesen weiter Enabled; Cart ziehen, aus/an: UCI-ID $DF1D = $C9, REU-Status, Audio antworten wieder. Zusaetzlich einmal eine .crt (EasyFlash) starten und dieselben Bereiche pruefen. Wer: C+A. **2026-10-09 nachts: tests/cart/t72_board.py BESTANDEN (Phase 1 mit EF1, Phase 2 ohne Cart; "all ok"). T72 erledigt.**

Nicht in dieser Session / nicht moeglich: B11 (EF3, entschieden raus), B12 (Gideon-Pfad, entschieden raus), RUN/STOP nach F3 (Schleifen haben keinen Key-Check, nur Host H4), EasyFlash-3-Freezer/USB/Menue-Emulation (T51: entschieden raus), GMod4 (keine Hardware), TwoMegabyter-Hardware (nicht unterstuetzt).

## 3. Laufwerk / IEC

| ID | Was tun | Erwartet | Wer | Dauer |
|---|---|---|---|---|
| T29-IEC | D64 auf dem **emulierten** Laufwerk A (kein externes Laufwerk noetig): `LOAD"$",8` und ein PRG-LOAD bei 1, 4, 16, 64 MHz (T29 §8.2). | 1 MHz geht; 4/16/64 war 2026-10-04 kaputt (`?DEVICE NOT PRESENT` bzw. SEARCHING FOR $ haengt). Ist das noch so: bekannt-offen, kein Neu-Fehler. Alex' 10-06-Test war "ohne Disk". | A | 10 min | **Board 2026-10-07 abends (Lauf 514, Paket integ-m1-e2b2ca47, App 301ef8c3, trxmon wie integ-m1-app): WEITER KAPUTT (bekannt, wie 2026-10-04): Turbo Control Manual 4 MHz: `LOAD"$",8` gibt sofort ?DEVICE NOT PRESENT; 64 MHz: haengt (keine Rueckkehr). Vergleich auf Gideons Core in SMP-PAN. 1 MHz geht (siehe T05-DISK).**
| T05-DISK | SAVE auf D64, G64 mounten, Run Disk (Audit T05: untested). Laufwerk aus Datei, USB-Stick. | Schreiben haelt, G64 laedt. | A | 10 min | **Board 2026-10-07 abends (Lauf 514, Paket integ-m1-e2b2ca47, App 301ef8c3, trxmon wie integ-m1-app): BESTANDEN: leere D64 angelegt (/USB1/t29.d64), SAVE"TEST",8 / LOAD"$",8 / LOAD"TEST",8 bei 1 MHz gehen. G64 mounten / Run Disk nicht berichtet.**
| T05-REAL | **Echtes Laufwerk am DIN-Port** (Audit T05, T16 R21). **Uneindeutig:** unbekannt, ob Alex heute ein 1541 am Tisch hat. Nur wenn ja: `LOAD"$",8` ueber die Hardware-IEC. IEC-Prozessor/CAPAB_HARDWARE_IEC ist nicht in M1 (G21, T62 offen). | Nicht in M1 gebaut: erwartet "nicht vorhanden", dokumentieren. | A | 10 min |
| T05-LOR | Lorenz-Platten brauchen kein Laufwerk (Skript injiziert), siehe 5. | - | - | - |

## 4. Andere Hardware (heute nicht moeglich)

| ID | Was | Warum nicht |
|---|---|---|
| T35 / T58 | Datasette, Tapecart, Userport, Freeze-Menue ohne HDMI | T58 (Tape-Port im Core) **nicht gebaut**; Mikes Tapecart kommt Mittwoch 2026-10-07. T35 ist zurueckgestellt. |
| T37 | SID-Sockets | Build-Trial t37-sockets (Lauf 834) am Board 2026-10-15: SIDKick Pico erkannt; Panorama per Gehoer erledigt (Klinke und HDMI links bei Sockel 1 "Left 3", wie Gideon). ADC-Zuordnung (SOCK_SWAP) mit dem Pico nicht messbar (gleiches Signal auf beiden Pins); braucht echten SID. |
| T47 | Paddles / Maus / WASD-Joystick / Port-Swap | Entfaellt bis auf weiteres (Alex 2026-10-09, Extra). |
| U54 | Board mit XC7A100T (C64C Ultimate, C77) | `trx64u_100T.cor` als `trx64u.cor` auf die Karte, MultiCore ab 0.4.0: startet, Bild, Ton, Laufwerk, Netzwerk. Kein solches Board hier. |
| T40 | Till's Eyoyo-Monitor | Nicht verfuegbar. |
| T16 | GMod4 | Keine Hardware. (EF3: siehe EF3-EMU in 1 und EF3-Zusatz in 2.) |
| T49 / T50 | Update-Pakete, T+R+X-Unlock | T49 gebaut, Board-Stufen B0-B3 und T49-RESTORE: siehe Gruppe 1; T50 mit offenem Gate nicht noetig. |
| T62 (G04, G09, G17, G19, IEC) | Safe Mode, Scanlines, Debugreg, Link-LED, IEC raus | **Board 2026-10-10 (Claude, Paket t62-gaps-158da0a1, `tests/t62_board.py`): 8/8 PASS.** Offen fuer Alex: Zeile T62-HUMAN. |
| T67 | App-Registry-Pfad | **Erledigt auf dem Board 2026-10-10 (Claude allein, Paket t67-refresh-03cc85dc = CI-Lauf 615, App 5bce2a4c, `tests/t67_board.py`): 14/14 PASS**, auch Refresh zur Laufzeit mit geaendertem Manifest (Fall 4b "Start nutzt die neue Datei", Board 10 s danach am Leben). Ursache des frueheren Absturzes (tasks.c:3112/Guru): Stack-Ueberlauf des HTTP-Listener-Tasks (1600 Woerter), behoben durch Manifest-Puffer auf dem Heap. Wartet auf Merge von t67-refresh. |

**Nacht 2026-10-08:** USB-Blaster am Mac nicht sichtbar (ioreg: kein USB-Geraet) - alle JTAG-Tests (T20-A, SLIM-FR, T63-REU, REG, load.sh) nicht moeglich; REST-Aktionen am Board (reboot, run_crt) vom Sicherheitsfilter blockiert. Board steht im Test-CRT easyflash_xl (C64 ohne IRQ). Vor dem naechsten Test: Blaster stecken, CRT abhaengen/Reboot.

## 5. Lang / unbeaufsichtigt (Claude allein, Alex nicht noetig)

Kein anderer JTAG/REST-Zugriff waehrend dessen; `tests/lorenz.py` laeuft sonst weiterhin exklusiv.

| ID | Was | Erwartet | Wer | Dauer |
|---|---|---|---|---|
| LOR-1 | Volle Lorenz-Suite, Turbo Off, PAL: `tests/run_lorenz.sh` (4 Platten, 297 Tests). | 297/297 (T10, T29). | C | ca. 1,7 h |
| LOR-2 | Volle Lorenz mit Turbo-Registers-Modus bei 1 MHz (Enable-Wort `$01`, Index 0), T29 §8.2 / offen (2). | 297/297; Abweichungen = Turbo-Bug. | C | ca. 1,7 h | **2026-10-09: abgebrochen nach 113 ok (letzter ok disk1 SBCB), danach Design weg (JTAG liest Müll, HDMI schwarz); Ursache offen, Wiederholung ab dem Test nach SBCB.**
| LOR-3 | Lorenz in NTSC (T40 B6, Audit "fehlt"), System Mode NTSC. | 297/297, sonst NTSC-Befund. Notfalls Teilmenge (`--only`). | C | ca. 1,7 h (Teilmenge 30 min) |
| REG | Regressionssuiten auf neuem Core: `tests/run_cart_tests.sh` (EAPI-Flash, AMD-Flash, GMod2-EEPROM; T60 verlangt Lauf mit REU Enabled, Image jetzt bei 0x1000000), `carts_board.py` (Soll 15/15), `tests/cart/vice_testprogs.py` (Soll 33 pass / 9 FAIL, Baseline 32/10), `tests/run_reu_test.sh`. Alles ueber FTP/REST/JTAG, CRTs aus DDR2, kein Cart am Port. | Keine neue Abweichung zur Baseline. | C | ca. 30 min | **Board 2026-10-08 frueh (Claude allein, Lauf 514): Teil: carts_board.py auf den 3 emittierten Typen (easyflash, easyflash3, easyflash_xl) ok; volle 15 Typen, run_cart_tests, VICE-Testprogs, App-Test offen (Blaster abgezogen).** **Board 2026-10-08 vormittags (Claude allein, Lauf 514): BESTANDEN - carts_board.py alle 16 Typen ok (15 + easyflash3); run_cart_tests.sh mit REU Enabled: EAPI/AMD-Flash/GMod2-EEPROM write-back alle PASS (easyflash, gmod2, c64megacart, megabyter); run_vice_testprogs.sh 34 pass / 8 FAIL / 7 judged / 14 manual / 15 unsupported (Soll 33/9, besser als Baseline; FAIL: rr-reu, nordicpower artest/arramwrite(.prg), aracidtest test-arramtest2, rr-writeonce, rr-allowbank0, ultimax-vic-rr); run_app_c64_test.sh 5/5 PASS. run_reu_test siehe T63-REU.**
| T60-G | **Gestrichen (Alex 2026-10-07): die unveraenderte Original-App laeuft NIE auf unserem Bitstream.** Kein Test. | - | - | - |
| T5-COLD | **Gestrichen (Alex 2026-10-07, "reicht"): OPT-ddr2 ist fertig, ADR-0045.** | - | - | - |
| T5-WARM | **Gestrichen (Alex 2026-10-07, "reicht"): OPT-ddr2 ist fertig, ADR-0045.** | - | - | - |

## Ablauf (Vorschlag, damit alles in einem Rutsch geht)

1. Kaltstart zuerst: Board aus lassen bis zum Start, V1/V2/V3 fertig. Erstes Einschalten = **Kaltstart 1** (T5-COLD), Hotkey-Test T63-HK im selben Zug.
2. Gruppe 1 (ca. 1,5 h), danach T5-COLD Einschaltungen 2-10 zwischen den Punkten verteilen.
3. Gruppe 3 (kurz, D64/IEC), dann Gruppe 2 Cart fuer Cart.
4. Alex geht. Claude: LOR-1, LOR-2, LOR-3, REG, T5-WARM. Wecker/Bericht in TODO.

## Schon bestanden 2026-10-06 (Alex am C64U, CI Lauf 458 + App d5c5d30e) - nicht mehr testen

- Freeze/SLIM inklusive Joystick im Freeze-Menue; Timewarp scrub/rewind/RUN-STOP ("klappt SUPER").
- REU 16 MB (Xanders UltimateDemo2026 erkennt REU 16 MB und Turbo 64 MHz, alle Teile stabil); REU Disabled = nichts bei $DF00.
- Eine .reu im REU ueberlebt Run PRG (8 x 256-Byte-Vergleich DDR2 gegen Datei).
- 16K-CRT (Canabalt) schaltet die REU ab und landet im Block; .reu laden mit CRT = abgelehnt (Popup).
- EasyFlash (Timo's Castle), GMod2 (Sam's Journey), MegaByter (Lykia) laufen mit REU Enabled (als CRT-Image aus DDR2, **nicht** am Port).
- Uhr (T61) richtig; Turbo 1-64 MHz ohne Disk.
- Eigener DDR2-Controller, OPT-pix (Freeze-Bild und Timewarp-Scrub), OPT-kb (Tastatur), OPT-rvmul (App-CPU) im Betrieb.
- Gescheitert/fehlt (kein Wiederholungstest, sondern Bau): trxmon 40 Spalten im Freeze (T21-80F testet den Fix), Sampler/Ultimate Audio (G14), T67.

## Uneindeutig (Alex' Entscheidung noetig)

1. T20-REU (A08): das Soll "REU an = kein Timewarp" ist nirgends gebaut; Test zeigt nur den Ist-Zustand.
2. T60-G: gestrichen (Alex 2026-10-07, Vanilla-App nie auf unserem Bitstream).
3. T05-REAL: ist ein echtes Laufwerk heute da? IEC-Hardware ist ohnehin nicht in M1.
4. SLIM "monitor golden test": kein Board-Skript dafuer gefunden.
5. T63-HK: Power-on-Pfad mit SRAM-Load vs. Flash-Boot (Flash haelt den alten Core).
6. AUD: Audit-Reste vom 04.10. sind teils ueberholt; Alex kann streichen.
7. T21-80O: Status von §8.10 am Board unklar (TODO "in main", Spec "not tested").
