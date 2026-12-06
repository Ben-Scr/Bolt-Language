# Native Release-Laufzeiten von Bolt und C · Runde 6

Linux x86-64 · 6. Dezember 2026 · Vergleich mit Commit `f26a922`

Der neue Compiler verkürzt die Laufzeit des Base64-Decodertests um 55,8 %, bei großen Selbstanhängen eines Puffers um 51,1 % und beim Zusammensetzen variabler Textdatensätze um 38,6 %. Im Base64-Test braucht Bolt 2,57× so lange wie SSSE3-C mit einem neuen Ergebnis pro Aufruf.

## Base64-Decodierung

Der Test decodiert 262.144 Eingaben mit insgesamt 420.446.208 Eingabebytes und 315.195.392 Ausgabebytes. Jeder Lauf lieferte die Prüfsumme `411122998`. Das LLVM-Release-Backend prüft auf x86-64 die SSSE3-Unterstützung per CPUID und merkt sich das Ergebnis. Es verarbeitet vollständige Gruppen aus 16 Zeichen. Die bestehende skalare Logik übernimmt die verbleibenden Gruppen und die Behandlung ungültiger Eingaben.

| Profil | Median (ms) | p95 (ms) | Bolt neu / Profil [95 %-KI] |
| --- | --- | --- | --- |
| Skalares Clang-C, wiederverwendetes Ziel | 254,26 | 348,37 | 0,735 [0,611–0,829] |
| SSSE3-Clang-C, wiederverwendetes Ziel | 75,22 | 122,29 | 2,485 [1,928–2,762] |
| SSSE3-Clang-C, neues Ziel pro Aufruf | 72,60 | 135,27 | 2,574 [1,947–3,057] |
| Bolt vorher | 422,73 | 572,24 | 0,442 [0,396–0,477] |
| Bolt Runde 6 | 186,90 | 271,53 | 1,000 |

Alle fünf Profile liefen in denselben 25 Messrunden. Beide SSSE3-C-Programme nutzen denselben SIMD-Kern. Die Variante mit eigenem Ziel berechnet die Ausgabelänge, ruft für jedes Ergebnis `calloc` auf und gibt es nach der Verarbeitung frei. Der getrennte Vierer-Vergleich ergab für Bolt neu/vorher 0,447 [0,400–0,514] und für Bolt neu/SSSE3-C mit vorgehaltenem Ziel 2,451 [2,202–2,774]. Er entstand vor der Erweiterung der C-Testquelle um das separate Ausgabeziel. Die exakten C-Quellen dieser Bestätigung sind im JSON enthalten.

Das Verhältnis der beiden SSSE3-C-Zeiten (neues Ziel / vorgehaltenes Ziel) betrug 0,965 [0,801–1,147]. Das Intervall umfasst 1.

Ein separater Allokationslauf zählte im C-Profil mit eigenem Ziel 262.144 zusätzliche Allokationen und Freigaben gegenüber dem SSSE3-Profil mit vorgehaltenem Ziel. Für Bolt zählte er vor und nach der Änderung jeweils 1.310.746 Allokationen und Freigaben. Diese Zählung umfasst den gesamten Prozess.

## Wachsende Puffer und lokale String-Joins

Bei mindestens 1 KiB belegtem Speicher und mindestens halbvollem Puffer versucht die Laufzeit für bitweise kopierbare Heap-Elemente, den bestehenden Block zu vergrößern. Beim Anhängen aus demselben Puffer berechnet sie den Quellversatz vor der Größenänderung. Bei einem Umzug des Blocks zeigt die Quelle dadurch wieder auf den richtigen Abschnitt.

| Pufferfall · 21 Runden | Vorher (ms) | Neu (ms) | Clang-C (ms) | Neu/vorher [95 %-KI] | Neu/C [95 %-KI] |
| --- | --- | --- | --- | --- | --- |
| buffer-grow-self-large | 878,76 | 430,00 | 429,87 | 0,489 [0,456–0,541] | 1,000 [0,969–1,056] |
| buffer-grow-self-long | 769,52 | 695,56 | 336,71 | 0,904 [0,847–0,992] | 2,066 [1,943–2,273] |
| buffer-grow-sibling-long | 902,65 | 773,94 | 375,55 | 0,857 [0,781–1,028] | 2,061 [1,774–2,291] |

Der große Selbstanhang erreicht praktisch denselben Median wie Clang-C. Die beiden kleineren Vergleichsfälle benötigen noch etwa die doppelte C-Laufzeit. Die Ausgaben in Tabellenreihenfolge waren `736581280840`, `16355002679296`, `85788045883396`. Für den großen Fall bestätigte eine unabhängige Python-Berechnung die Prüfsumme.

Bei String-Joins kann ein Funktionsaufruf den Speicher einer Schleife wiederverwenden, wenn der Compiler nachweist, dass allein lokale Lesezugriffe auf die Bytes des Ergebnisses stattfinden. Für Ergebnisse über 256 und bis einschließlich 65.536 Byte hält jede geeignete Stelle einen eigenen Heap-String. Der Datensatztest variiert die Länge und liest sämtliche Bytes jedes 128. Ergebnisses. Bei den übrigen Ergebnissen liest er sieben vom laufenden Hash abhängige Positionen und die Länge.

| Stringfall · 15 Runden | Vorher (ms) | Neu (ms) | Clang-C (ms) | GCC-C (ms) | Neu/vorher [95 %-KI] | Neu/Clang [95 %-KI] |
| --- | --- | --- | --- | --- | --- | --- |
| Variable Datensätze | 370,10 | 227,35 | 227,67 | 244,21 | 0,614 [0,549–0,653] | 0,999 [0,912–1,067] |
| Große Fragmente | 639,40 | 332,92 | 315,61 | 346,59 | 0,521 [0,391–0,546] | 1,055 [0,897–1,164] |
| An der Puffergrenze | 340,42 | 287,05 | 248,62 | 256,07 | 0,843 [0,744–0,933] | 1,155 [1,086–1,236] |
| Gemischte kurze Fragmente | 204,76 | 210,64 | 187,73 | 195,74 | 1,029 [0,825–1,116] | 1,122 [1,035–1,186] |
| Sehr kurze Fragmente | 437,66 | 351,63 | 334,16 | 368,48 | 0,803 [0,731–1,025] | 1,052 [0,941–1,431] |

Im Datensatztest sank die Zahl der prozessweiten Allokationen von 1.000.131 auf 140. Die unabhängige Berechnung ergab die Prüfsumme `3094497263` für 1.000.000 zusammengesetzte Datensätze. Alle vier in der Tabelle verglichenen Programme erreichten sie bei jedem Durchlauf.

## Reguläre Suite

| Auswahl · 11 Messrunden | Fälle | Vorher ≤ Clang-C | Neu ≤ Clang-C | Geom. Mittel Bolt/Clang-C | Geom. Mittel neu/vorher |
| --- | --- | --- | --- | --- | --- |
| Gesamte Suite | 48 | 35 | 35 | 0,558 | 0,976 |
| Dieselben Fälle wie Runde 5 | 47 | 35 | 35 | 0,551 | 0,984 |

Beide Compilerstände erreichten in 35 von 48 Fällen einen Median auf oder unter dem C-Median. Bei den 47 Bestandsfällen waren es für beide 35 von 47. Jeder Fall zählt einmal. Der neue reguläre Fall ist `string-join-record`. Die Basis wurde für alle Fälle in denselben Runden erneut gemessen. Ein Verhältnis unter 1 bedeutet eine kürzere Laufzeit für Bolt. Sehr kurze Fälle reagieren empfindlich auf den Prozessstart und andere Arbeit auf dem Host. Die Zeitreihen, Ausgaben und Programm-Hashes aller Fälle stehen in den [Messdaten](native-c-linux-x64-2026-12-06-round6.json).

Ein eigener Lauf mit drei Aufwärm- und 25 Messrunden prüfte jeden Fall, dessen Basis mindestens 10 ms dauerte, dessen neuer Median über 15 % höher lag und dessen ausführbares Programm sich binär änderte. Diese Ergebnisse stehen zusätzlich zu den ursprünglichen 11 Runden.

| Fall | Neu/vorher, erste Serie | Vorher (ms) | Neu (ms) | Neu/vorher, Kontrolllauf [95 %-KI] |
| --- | --- | --- | --- | --- |
| path-normalize | 1,585 | 27,02 | 37,65 | 1,393 [0,979–1,517] |
| scientific-double-parse | 1,150 | 209,19 | 216,95 | 1,037 [0,949–1,099] |

Bei einer weiteren Kontrolle mit 524.288 Pfadnormalisierungen je Prozess lagen die Mediane bei 1285,74 ms vorher, 1308,02 ms mit Runde 6 und 632,86 ms in Clang-C. Das Verhältnis neu/vorher lag bei 1,017 [0,597–1,453]. Die Messung belegt weder einen Gewinn noch einen Rückgang gegenüber der Basis.

## Korrektheit und Plattformumfang

Der gemessene Compiler bestand 475 Frontend-Tests, 1.024 native Tests und 11 Verhaltenssuiten. Beim Base64-Vergleich stimmten 18.034 Ergebniszeilen mit der Basis bytegenau überein. Für 4.160 gültige Blockfälle diente Python als zusätzliche Referenz. Der portable LLVM-Blockkern bestand 8.192 weitere Testfälle, einen Null-Längen-Fall und Prüfungen der Ausgabebegrenzung auf x86-64 und emuliertem AArch64.

Pufferprüfungen umfassten erzwungene Adresswechsel beim Selbstanhang, Allokationsfehler, separate Quellpuffer und gehaltene Werte. Für Android x86, ARMv7 und ARM64 sowie iOS ARM64 und Web wurden Objektdateien erzeugt. Im verschachtelten String-Test blieb der äußere Lesezugriff in `catch` und `finally` nach einer inneren Ausnahme gültig. Der Test deckte auch `continue` und eine vorzeitige Rückkehr aus der inneren Schleife ab. Für diesen Test wurden vorher 63 Allokationen und 63 Freigaben gemessen, danach jeweils 41. Die Laufzeitvergleiche stammen ausschließlich vom Linux-x86-64-Host.

## Messung und Reproduktion

AMD EPYC 9V74, LLVM/Clang 19.1.7 und GCC 14. Gemessen wird die Wandzeit eines gestarteten Prozesses einschließlich Initialisierung und Ausgabe. Jede Messung prüft dessen Ausgabe. Die Fokusläufe verwenden zwei Aufwärmrunden und mischen die Reihenfolge der Profile in jeder Messrunde mit festem Seed. Die angegebenen 95%-Intervalle beruhen auf 4.000 gepaarten Bootstrap-Stichproben über ganze Runden und vergleichen die Mediane. Durch die gemeinsame Hostnutzung können unabhängige Messserien abweichen.

Basis-SDK (SHA-256) `476c801398974ab982f26a634d3e595aff6b89d37b037659712f27596bf1a40a`
Gemessenes SDK (SHA-256) `8818e19777ea42b0036dc500ea3106cfa4b2107288187656cabec56e2ba419fc`

Vom Repository-Stamm aus lassen sich die regulären und die fokussierten Läufe mit den folgenden Befehlen wiederholen. Der Replay-Treiber verwendet die versionierten Programme und erzeugt die Quelltexte für die Größenvarianten. `OLD_BOLT` und `NEW_BOLT` bezeichnen die Compilerdateien der beiden vollständigen SDK-Installationen. Die CPU-Nummern in den `taskset`-Beispielen entsprechen dem Messhost. Auf anderen Systemen kann man verfügbare CPUs wählen oder `taskset` weglassen. [Replay-Treiber](native-c-linux-x64-round6-focus.py)

```sh
taskset -c 6 python3 benchmarks/performance/suite.py --cases buffer-grow-self-large buffer-grow-self-long buffer-grow-sibling-long --before "$OLD_BOLT" --bolt "$NEW_BOLT" --cc clang-19 --cflag=-ffp-contract=off --warmup 2 --runs 21 --seed 20261207 --json buffer.json
python3 benchmarks/results/native-c-linux-x64-round6-focus.py regular "$OLD_BOLT" "$NEW_BOLT" clang-19 gcc
python3 benchmarks/results/native-c-linux-x64-round6-focus.py rechecks "$OLD_BOLT" "$NEW_BOLT" clang-19 gcc
taskset -c 2 python3 benchmarks/results/native-c-linux-x64-round6-focus.py base64 "$OLD_BOLT" "$NEW_BOLT" clang-19 gcc
taskset -c 2 python3 benchmarks/results/native-c-linux-x64-round6-focus.py base64-4 "$OLD_BOLT" "$NEW_BOLT" clang-19 gcc
taskset -c 3 python3 benchmarks/results/native-c-linux-x64-round6-focus.py strings "$OLD_BOLT" "$NEW_BOLT" clang-19 gcc
```
