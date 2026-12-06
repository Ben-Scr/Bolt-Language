# Native Release-Laufzeiten von Bolt und C · Runde 7

Linux x86-64, AMD EPYC 9V74, 6. Dezember 2026. Beide Bolt-Versionen liefen in derselben Messreihe. Die Basis ist Commit `d02e8f1`. C wurde mit Clang 19.1.7 und `-O3` kompiliert. Für die unabhängigen C-Kontrollen kam außerdem GCC zum Einsatz.

## Base64 und Base64URL

262.144 Aufrufe decodieren 420.446.208 Eingabebytes in 315.195.392 Ausgabebytes. Jede Ausführung ergab die Prüfsumme `411122998`. Die Tabelle enthält 25 gemischte Messrunden mit zwei Aufwärmrunden.

| Profil | Median (ms) | p95 (ms) | Bolt neu / Profil [95 %-KI] |
| --- | --- | --- | --- |
| Bolt vorher | 147,29 | 256,64 | 0,522 [0,474–0,548] |
| Bolt Runde 7 | 76,95 | 128,39 | 1,000 |
| Clang-C, skalar, wiederverwendetes Ziel | 208,73 | 265,90 | 0,369 [0,357–0,399] |
| Clang-C, SSSE3, wiederverwendetes Ziel | 61,35 | 87,16 | 1,254 [1,212–1,337] |
| Clang-C, SSSE3, frisches Ziel pro Aufruf | 64,42 | 108,78 | 1,194 [1,026–1,260] |

Im öffentlichen Aufruf mit bedingtem Ausdruck übernimmt der Compiler das frische Ergebnis des gewählten Zweigs. Bereits vorhandene Arrays behalten ihre Wertsemantik. Der Decoder füllt die Zieldaten direkt und gibt einen gesicherten Schnappschuss zurück. Sein SSSE3-Pfad nutzt die Gültigkeitsprüfung eines Eingabezeichens zugleich für dessen Übersetzung. Der vollständige Programmlauf benötigte vorher 1.310.746 Allokationen und Freigaben, jetzt jeweils 524.314. Pro Aufruf sanken die vollständigen Nutzdatenkopien von vier auf eine. Das erspart in dieser Messung 945.586.176 kopierte Bytes.

Eine zweite Bolt-Variante übergibt das Ergebnis direkt per Referenz an den Verbraucher und benutzt zwei explizite Zweige. Hier fiel der Median von 112,27 auf 73,31 ms. Das Verhältnis neu/vorher lag bei 0,653 [0,589–0,836].

Eine zusätzliche C-Fassung nutzt dieselbe SSSE3-Übersetzung per XOR und reserviert für jedes Ergebnis frischen Speicher. In 15 gemeinsamen Messrunden brauchte Bolt 126,77 ms, die bestehende Clang-C-Fassung 108,77 ms, die neue Clang-C-Fassung 76,22 ms und GCC-C 99,95 ms. Bolt / Clang-C mit gleichem SIMD-Verfahren lag bei 1,663 [1,257–2,158]. Jede der beiden neuen C-Fassungen bestand 9.816 Prüfungen und reservierte und befreite genau 262.144 Ergebnisarrays.

Nach Abschluss der übrigen Benchmarks und Tests liefen die bereits geprüften Bolt- und C-Programme nochmals in einer gemeinsamen Reihe mit drei Aufwärmrunden und 25 gemischten Wiederholungen.

| Profil | Median (ms) | Bolt neu / Profil [95 %-KI] |
| --- | --- | --- |
| Bolt vorher | 150,65 | 0,509 [0,485–0,539] |
| Bolt Runde 7 | 76,73 | 1,000 |
| Clang-C, bestehender SSSE3-Kern | 61,52 | 1,247 [1,206–1,337] |
| Clang-C, gleicher SSSE3-Kern | 46,36 | 1,655 [1,587–1,765] |
| GCC-C, gleicher SSSE3-Kern | 52,20 | 1,470 [1,396–1,560] |

## Gezählte Pufferschleifen

In geeigneten Schleifen prüft Bolt den Bereich jeder linearen Ganzzahloperation an beiden Enden des aktuell freien Pufferabschnitts. Bei einem möglichen Überlauf führt es die ursprünglichen geprüften Operationen aus. So sehen Fehlerbehandler denselben Inhalt und dieselbe Anzahl bereits angehängter Elemente. Beim Summieren flacher ganzzahliger Puffer kann Bolt die Elemente gebündelt lesen und einen geprüften Gesamtwert übernehmen.

| Arbeitslast | Bolt vorher (ms) | Bolt neu (ms) | Clang-C (ms) | Neu / vorher [95 %-KI] | Neu / Clang-C [95 %-KI] |
| --- | --- | --- | --- | --- | --- |
| Wachsender Puffer, Selbstanhang | 683,25 | 343,01 | 344,20 | 0,502 [0,449–0,546] | 0,997 [0,897–1,108] |
| Wachsender Puffer, zweiter Quellpuffer | 795,87 | 406,25 | 412,57 | 0,510 [0,454–0,658] | 0,985 [0,835–1,319] |
| Befüllen und Summieren | 1398,66 | 414,14 | 419,70 | 0,296 [0,283–0,342] | 0,987 [0,898–1,145] |

Die Tabelle verwendet 21 Messrunden. Eine zweite Reihe mit 15 Runden vergleicht dieselben Bolt- und Clang-Programme mit einem GCC-Build derselben C-Quelle.

| Arbeitslast | Bolt (ms) | Clang-C (ms) | GCC-C (ms) | Bolt / GCC [95 %-KI] |
| --- | --- | --- | --- | --- |
| Wachsender Puffer, Selbstanhang | 704,25 | 765,77 | 615,69 | 1,144 [0,822–1,494] |
| Wachsender Puffer, zweiter Quellpuffer | 696,79 | 739,75 | 615,55 | 1,132 [0,843–1,484] |
| Befüllen und Summieren | 946,66 | 840,43 | 728,80 | 1,299 [0,769–1,612] |

Zusätzlich erfasste Prozess-CPU-Zeit aus derselben zweiten Serie. Bei den Puffern beträgt der Mehraufwand gegenüber GCC je nach Arbeitslast 24–29 %. Die CPU-Intervalle für Bolt / Clang schließen in allen drei Fällen 1 ein.

| Arbeitslast | Bolt CPU (ms) | Clang-C CPU (ms) | GCC-C CPU (ms) | Bolt / GCC CPU [95 %-KI] |
| --- | --- | --- | --- | --- |
| Wachsender Puffer, Selbstanhang | 341,77 | 352,62 | 276,74 | 1,235 [1,144–1,381] |
| Wachsender Puffer, zweiter Quellpuffer | 405,63 | 384,34 | 316,00 | 1,284 [1,086–1,351] |
| Befüllen und Summieren | 432,08 | 434,76 | 335,82 | 1,287 [1,071–1,475] |

## POSIX-Pfadnormalisierung

Für gültigen Text durchsucht `Path.GetFullPath` die gespeicherten UTF-8-Bytes in Abschnitten von acht Bytes nach NUL. Der Decoder mit der bisherigen Fehlerreihenfolge übernimmt beschädigten Text. Jede Messung normalisiert 131.072 absolute Pfade. Die drei UTF-8-Reihen wechseln jeweils zwischen 32 Eingaben und prüfen jedes vollständige Ergebnis gegen separat vorberechnete Python-Pfadwerte. Die C-Implementierung liefert ebenfalls ein eigenständiges Ergebnis und setzt gültige NUL-terminierte Eingaben voraus.

| Eingaben | Bolt vorher (ms) | Bolt neu (ms) | Clang-C (ms) | GCC-C (ms) | Neu / vorher [95 %-KI] |
| --- | --- | --- | --- | --- | --- |
| Pfad mit vielen Segmenten | 220,41 | 187,14 | 197,80 | 162,02 | 0,849 [0,649–1,181] |
| Gemischte UTF-8-Pfade | 203,78 | 89,03 | 93,02 | 66,93 | 0,437 [0,388–0,686] |
| Bereits normalisierte Pfade | 94,33 | 52,85 | 41,51 | 42,18 | 0,560 [0,373–0,682] |
| Pfade mit vielen Elternsegmenten | 177,65 | 91,14 | 74,92 | 88,68 | 0,513 [0,421–0,772] |

Auf je 131.072 gemischte oder stark verkürzte Pfade kamen vorher 524.357 Allokationen, jetzt 262.213. Bei den bereits normalisierten Pfaden blieben von 262.213 noch 69 für den gesamten Prozess. Die Messungen zählen jeweils ebenso viele Freigaben. Bei beschädigtem UTF-8 bleibt die ursprüngliche Fehlerquelle erhalten. Im Stacktrace erscheint zusätzlich die interne Funktion `Path.ContainsNull`.

## Gesamtergebnis und Nachmessungen

In derselben Serie lag Bolt bei 38 von 48 regulären Aufgaben im Median auf oder unter Clang-C. Beim vorherigen Compiler waren es 40 von 48. Das geometrische Mittel der 48 Verhältnisse neu/vorher beträgt 1,010. Die beiden Fälle, deren neuer Median in dieser Serie über die C-Zeit wechselte, heißen `indirect-array` und `fp-integrate`. Die Auswahl ist dieselbe wie in Runde 6. Jede Aufgabe hat pro Profil elf Messungen einschließlich Prozessstart. Kurze Fälle reagieren entsprechend stark auf Systemlast. Die Ergebnisse sagen etwas über diesen Rechner, diese Aufgaben und diese C-Implementierungen aus.

| Größte Rückstände im regulären Satz | Bolt neu (ms) | Clang-C (ms) | Neu / Clang-C [95 %-KI] |
| --- | --- | --- | --- |
| struct-buffer | 9,15 | 7,57 | 1,208 [1,075–1,419] |
| string-affixes | 6,65 | 5,50 | 1,208 [0,807–1,522] |
| float-parse | 425,80 | 358,37 | 1,188 [0,943–1,577] |
| linked-list-contains | 55,57 | 50,04 | 1,110 [0,609–1,681] |
| string-join-record | 309,72 | 287,46 | 1,077 [0,858–1,286] |

Unabhängige Nachmessung bei verändertem Programm, mindestens 10 ms vorher und mehr als 15 % langsamerem ersten Median. Die ursprünglichen 48 Reihen bleiben im JSON erhalten.

| Fall | Erste Messung neu / vorher | Nachmessung neu / vorher [95 %-KI] |
| --- | --- | --- |
| dictionary-string-long | 1,418 | 1,007 [0,779–1,281] |
| fp-integrate | 1,324 | 0,959 [0,872–1,054] |
| memory-long | 1,216 | 1,057 [0,780–1,369] |
| queue-worklist | 1,157 | 1,023 [0,877–1,123] |

Bei allen vier Nachmessungen umschließt das 95-%-Intervall für neu/vorher den Wert 1. Eine anhaltende Verlangsamung ist damit offen.

## Korrektheit und Reproduktion

Insgesamt 475 Frontendtests, 1.024 native Tests und elf CLI-Testsuiten bestanden mit dem angegebenen SDK. Das öffentliche Decoder-Ergebnis einschließlich Fehlermeldungen stimmte bei 18.034 Ausgaben mit der Basis überein. Davon wurden 4.160 gültige Ergebnisse gegen Python geprüft. Weitere 16.384 direkte Blockprüfungen je Ausführung decken alle Bytewerte auf jeder der ersten 32 Eingabepositionen in beiden Alphabetmodi ab. Sie liefen nativ mit SSSE3, unter emuliertem x86-64 ohne SSSE3 und unter emuliertem AArch64. Das C++-Backend bestand zusätzlich einen Debug-Test mit fünf erwarteten Ausgaben.

Bei den Puffern wurden unter anderem Kapazitätswechsel, Rechenüberlauf, sichtbare Teilergebnisse und Änderungen während einer Iteration unter LLVM Release und Fast Debug geprüft. Beide Backends bestanden außerdem je 5.930 Pfadprüfungen. Die Laufzeitmessungen stammen von Linux x86-64. Die exakten Quell- und Programm-Hashes, Einzellaufzeiten und Fehlerprüfungen stehen im [JSON-Bericht](native-c-linux-x64-2026-12-06-round7.json).

Vom Repository-Stamm mit getrennten SDKs einschließlich ihrer Laufzeitdateien ausführen. `OLD_BOLT` und `NEW_BOLT` zeigen auf die jeweiligen Programme. Die drei optionalen Pfadkontrollen erzeugen Eingaben und erwartete Ausgaben mit festem Seed.

```sh
python3 benchmarks/results/native-c-linux-x64-round6-focus.py base64 "$OLD_BOLT" "$NEW_BOLT" clang-19 gcc
python3 benchmarks/performance/suite.py --cases buffer-grow-self-long buffer-grow-sibling-long buffer-counted-fill-long --before "$OLD_BOLT" --bolt "$NEW_BOLT" --cc clang-19 --cflag=-ffp-contract=off --warmup 2 --runs 21 --seed 20261208
python3 benchmarks/performance/suite.py --cases path-normalize-varied path-normalize-canonical path-normalize-collapse --before "$OLD_BOLT" --bolt "$NEW_BOLT" --cc clang-19 --cflag=-ffp-contract=off --warmup 2 --runs 15 --seed 790233
python3 benchmarks/performance/suite.py --regular --before "$OLD_BOLT" --bolt "$NEW_BOLT" --cc clang-19 --cflag=-ffp-contract=off --warmup 2 --runs 11 --seed 442109
```

Die vollständige C-Quelle des zusätzlichen XOR-Vergleichs ist im JSON unter `focus.base64_equivalent_xor_c.xor_c_source` enthalten. Die direkt übergebene Bolt-Variante steht unter `focus.base64_direct_argument.source`. Alle Verhältnisse teilen zwei Mediane aus derselben Reihe. Die 95-%-Intervalle verwenden 4.000 Bootstrap-Stichproben aus den vollständigen Messpaaren.
