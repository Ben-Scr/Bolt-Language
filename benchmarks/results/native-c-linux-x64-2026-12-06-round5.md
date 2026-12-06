# Bolt und optimiertes C auf Linux x64, Runde 5

6. Dezember 2026. Vergleichsbasis ist `3094fbf`. Alle Laufzeiten sind Mediane in Millisekunden. Ein kleinerer Wert ist besser.

Im Bestätigungslauf brauchte Bolt beim gemischten Base64-Dekodieren 69,6 % weniger Zeit als der vorherige Compilerstand. Bei 201 Millionen wechselnden UTF-8-Änderungen waren es 42,5 %, beim Anhängen aus einem zweiten Puffer mit Wachstum 19,8 % und bei Verkettungen von 7–65 Byte langen Fragmenten 32,6 %. Die jeweiligen optimierten C-Gegenstücke bleiben in diesen vier Vergleichen schneller.

## Base64 und Base64URL

Beide Decoder lesen zusammenhängende ASCII-Eingaben direkt. Eine gemeinsame Zeichentabelle deckt beide Alphabete ab. Bei Leerraum oder ungültigen Zeichen erzeugt der vorhandene Diagnosepfad das Ergebnis bzw. die Ausnahme. Die C-Referenz darf denselben Ausgabepuffer wiederverwenden. Bolt gibt mit jedem Aufruf ein eigenes Byte-Array zurück.

| Arbeitslast | Bolt vorher | Bolt neu | Clang-C | Neu/vorher, 95 % | Neu/C, 95 % |
|---|---:|---:|---:|---:|---:|
| 262.144 Dekodierungen | 1.376,94 | 456,83 | 251,09 | 0,275–0,491 | 1,462–2,517 |

Acht Eingaben enthalten je 16 bis 4.096 Nutzzeichen, Standard- und URL-Alphabet sowie Endgruppen mit und ohne Gleichheitszeichen. Ein Durchlauf liest insgesamt 420.446.208 Eingabebytes. Die von Python unabhängig berechnete Prüfsumme lautet `411122998`. GCC benötigte in einer getrennten Messreihe 443,93 ms. Beide C-Compiler verwenden denselben Quellcode.

| Arbeitslast | Bolt vorher | Bolt neu | Clang-C | Neu/vorher, 95 % | Neu/C, 95 % |
|---|---:|---:|---:|---:|---:|
| Bestätigung, 25 Messrunden | 1.459,40 | 443,39 | 251,51 | 0,258–0,341 | 1,427–2,179 |

Die Linux-x64-Testanwendung für den Base64-Ergebnisvergleich wurde als ausführbare Datei größer, von 208.008 auf 270.976 Bytes. Diese Größen beziehen sich auf das gesamte verlinkte Testprogramm.

## Wachsende Puffer

Beim Anhängen einfacher Werte in einen vollen Puffer kopiert Bolt den vorhandenen Inhalt und den angehängten Ausschnitt in die endgültige Reservierung. Beim Selbstanhängen bleibt der alte Speicher bis nach beiden Kopien gültig. Elemente mit eigenem Speicher verwenden den Pfad für verwaltete Werte. Die C-Referenz darf den bisherigen Block mit `realloc` vergrößern.

| Arbeitslast | Bolt vorher | Bolt neu | Clang-C | Neu/vorher, 95 % | Neu/C, 95 % |
|---|---:|---:|---:|---:|---:|
| Selbstanhängen · 15 Messrunden | 1.266,99 | 1.051,82 | 497,13 | 0,658–0,971 | 1,698–2,413 |
| Zwei Puffer · 15 Messrunden | 1.648,54 | 1.253,16 | 651,26 | 0,517–1,165 | 1,431–3,022 |

| Arbeitslast | Bolt vorher | Bolt neu | Clang-C | Neu/vorher, 95 % | Neu/C, 95 % |
|---|---:|---:|---:|---:|---:|
| Selbstanhängen · 25 Messrunden | 1.128,73 | 998,63 | 439,82 | 0,797–1,004 | 1,913–2,841 |
| Zwei Puffer · 25 Messrunden | 930,23 | 746,02 | 343,02 | 0,746–0,867 | 2,051–2,432 |

Jeder Prozess erzwingt 4.194.304 Vergrößerungen. Er kopiert 32 bis 47 Integer aus wechselnden Quellpositionen in einen Puffer, der bereits 64 bis 95 Integer enthält. Die Prüfsumme berücksichtigt jedes Element des Ergebnisses.

Beim Selbstanhängen liegt das Intervall der ersten Serie unter 1, beim Anhängen aus einem zweiten Puffer das Intervall der Bestätigung. Die Bestätigung ergibt kürzere Mediane für beide Fälle, um 11,5 % und 19,8 %.

## Private UTF-8-Änderungen

Bei einer lokalen Zeichenkette kann der LLVM-Compiler nach der ersten erfolgreichen, geprüften Änderung den Zeiger auf die privaten Daten und die Byteanzahl über Schleifendurchläufe behalten. Das gilt für eine vollständig analysierte Schleife mit skalaren Operationen. Die Prüfung der Position und die UTF-8-Validierung bei Änderungen von Mehrbytezeichen bleiben wirksam.

| Arbeitslast | Bolt vorher | Bolt neu | Clang-C | Neu/vorher, 95 % | Neu/C, 95 % |
|---|---:|---:|---:|---:|---:|
| Werte wiederholen sich · 15 Messrunden | 731,62 | 403,92 | 353,43 | 0,479–0,598 | 0,795–1,291 |
| Schreibwerte wechseln · 15 Messrunden | 841,99 | 430,54 | 308,54 | 0,433–0,670 | 1,137–1,598 |

| Arbeitslast | Bolt vorher | Bolt neu | Clang-C | Neu/vorher, 95 % | Neu/C, 95 % |
|---|---:|---:|---:|---:|---:|
| Werte wiederholen sich · 25 Messrunden | 793,85 | 407,64 | 357,39 | 0,438–0,588 | 1,040–1,332 |
| Schreibwerte wechseln · 25 Messrunden | 811,55 | 466,43 | 374,70 | 0,494–0,637 | 1,139–1,364 |

Pro Messung führt jeder Prozess 201.326.592 Schreiboperationen aus. Das C-Gegenstück bearbeitet einen schon vorhandenen, exklusiv beschreibbaren Speicherbereich direkt. Der Byteindex und die gelesenen Ergebniswerte gehen auch bei Bolt in die Prüfsumme ein.

| Kopierpflicht, 8.388.608 Durchläufe | Bolt vorher | Bolt neu | Neu/vorher, 95 % |
|---|---:|---:|---:|
| Geteilter String | 335,89 | 338,02 | 0,920–1,158 |
| Mehrbytezeichen | 414,22 | 396,45 | 0,899–1,032 |

## Verkettung dynamischer Strings

Bei kurzlebigen Ergebnissen mit erst zur Laufzeit bekannten Fragmentlängen kann Bolt bis zu 256 Nutzbytes pro zugelassener temporärer Zeichenkette im Stackframe aufnehmen. Der Compiler begrenzt diese Optimierung auf acht Slots. Bei Heap-Ergebnissen belegt die Verkettung Speicher, kopiert alle Nutzbytes und schreibt den Nullabschluss. Die C-Fassung erhält Speicher in ausreichender Größe vom Aufrufer.

Erste Serie.

| Fragmentgröße | Verkettungen | Bolt vorher | Bolt neu | Clang-C | GCC-C | Neu/vorher, 95 % |
|---|---:|---:|---:|---:|---:|---:|
| 0–7 B | 16.000.000 | 519,21 | 459,65 | 380,38 | 411,71 | 0,745–1,063 |
| 0–33 B | 16.000.000 | 432,16 | 458,68 | 304,71 | 308,10 | 0,611–1,436 |
| 7–65 B | 12.000.000 | 894,94 | 665,02 | 543,70 | 675,42 | 0,525–1,031 |
| 70–4096 B | 6.000.000 | 1.422,11 | 853,28 | 528,23 | 467,31 | 0,468–0,879 |

Bestätigung nach dem regulären Lauf.

| Fragmentgröße | Verkettungen | Bolt vorher | Bolt neu | Clang-C | GCC-C | Neu/vorher, 95 % |
|---|---:|---:|---:|---:|---:|---:|
| 0–7 B | 16.000.000 | 453,44 | 445,66 | 355,58 | 366,72 | 0,903–1,239 |
| 0–33 B | 16.000.000 | 352,73 | 286,65 | 234,80 | 229,27 | 0,645–1,046 |
| 7–65 B | 12.000.000 | 593,16 | 400,03 | 298,78 | 292,73 | 0,611–0,769 |
| 70–4096 B | 6.000.000 | 678,26 | 556,79 | 281,94 | 291,18 | 0,745–0,855 |

Für 7–65 Byte fällt der bestätigte Median um 32,6 %, für 70–4.096 Byte um 17,9 %. In den beiden kleineren Größenklassen umfassen die Intervalle den Wert 1.

## Reguläre Suite

Für 30 der 47 Arbeitslasten ist der neue Bolt-Median niedriger als der Clang-C-Median. Der vorherige Bolt-Build erreicht in derselben Messreihe 31 von 47. Für die 46 aus Runde 4 übernommenen Fälle beträgt das Ergebnis 30 von 46 gegenüber 31 von 46 für den Vergleichsbuild. Bei 13 der 47 Fälle liegen beide Mediane unter 10 ms. Jede Tabellenzeile zählt einmal, unabhängig von Dauer und Häufigkeit der Operation in Anwendungen.

| Fall | Bolt vorher | Bolt neu | Clang-C | Neu/C |
|---|---:|---:|---:|---:|
| `arithmetic` | 605,62 | 603,60 | 627,16 | 0,962 |
| `array-equality` | 8,49 | 8,05 | 11,36 | 0,709 |
| `ascii-utf8-decode` | 14,16 | 12,02 | 34,67 | 0,347 |
| `base64-decode` | 22,79 | 7,37 | 5,22 | 1,410 |
| `base64url-encode` | 5,80 | 5,79 | 4,52 | 1,281 |
| `buffer-long` | 1,87 | 1,92 | 294,98 | 0,007 |
| `buffer-record-add-long` | 1,98 | 4,49 | 16,75 | 0,268 |
| `buffer-record-add` | 1,97 | 1,84 | 2,20 | 0,838 |
| `buffer-truncate-long` | 205,79 | 196,72 | 192,76 | 1,021 |
| `buffer-truncate` | 5,55 | 5,50 | 4,84 | 1,135 |
| `buffer` | 1,85 | 1,85 | 3,40 | 0,544 |
| `constant-divisor` | 57,58 | 59,07 | 56,53 | 1,045 |
| `dictionary-string-long` | 226,11 | 222,00 | 981,65 | 0,226 |
| `dictionary-string` | 9,64 | 8,24 | 36,14 | 0,228 |
| `float-parse` | 161,59 | 181,75 | 138,90 | 1,308 |
| `fp-integrate` | 267,86 | 258,83 | 277,62 | 0,932 |
| `indirect-array` | 201,69 | 211,54 | 218,09 | 0,970 |
| `linked-list-contains` | 44,97 | 49,39 | 42,19 | 1,171 |
| `list-edit-long` | 98,48 | 82,79 | 262,62 | 0,315 |
| `list-edit` | 8,07 | 7,57 | 19,88 | 0,381 |
| `list-fill-clear` | 1,80 | 1,72 | 1,00 | 1,724 |
| `list-materialized` | 8,33 | 8,96 | 7,56 | 1,185 |
| `list-search-long` | 273,98 | 255,06 | 805,09 | 0,317 |
| `list-search-u64` | 686,73 | 739,47 | 867,32 | 0,853 |
| `list-search` | 3,79 | 2,66 | 12,63 | 0,210 |
| `memory-long` | 594,28 | 570,54 | 734,20 | 0,777 |
| `memory` | 66,78 | 68,67 | 86,93 | 0,790 |
| `path-normalize` | 42,58 | 43,43 | 35,76 | 1,215 |
| `pointers` | 114,98 | 114,65 | 321,51 | 0,357 |
| `queue-worklist-long` | 97,33 | 98,95 | 191,63 | 0,516 |
| `queue-worklist` | 13,70 | 16,31 | 24,07 | 0,678 |
| `scientific-double-parse` | 274,83 | 298,69 | 471,71 | 0,633 |
| `span-copy` | 22,50 | 15,41 | 15,09 | 1,021 |
| `string-affixes` | 9,74 | 8,01 | 11,88 | 0,674 |
| `string-append` | 1,74 | 1,70 | 1,47 | 1,162 |
| `string-concat` | 16,53 | 16,04 | 16,64 | 0,964 |
| `string-equality` | 21,93 | 21,43 | 24,40 | 0,878 |
| `struct-buffer` | 7,65 | 7,92 | 6,82 | 1,162 |
| `struct-copy-small` | 2,25 | 2,16 | 2,79 | 0,776 |
| `struct-copy-wide` | 6,14 | 6,28 | 5,03 | 1,249 |
| `struct-values` | 113,14 | 116,22 | 115,41 | 1,007 |
| `struct-zero` | 16,04 | 15,80 | 15,66 | 1,009 |
| `text-encoding` | 7,89 | 7,53 | 6,88 | 1,094 |
| `utf8-index-long` | 121,73 | 116,28 | 292,65 | 0,397 |
| `utf8-index` | 1,81 | 1,76 | 2,31 | 0,764 |
| `utf8-roundtrip-long` | 2,18 | 2,61 | 544,51 | 0,005 |
| `utf8-roundtrip` | 1,97 | 1,99 | 28,81 | 0,069 |

Im Zwischenstand vor der Korrektur der Schleifenausrichtung lagen vier Arbeitslasten gegenüber der Basis um mehr als 20 % höher, jeweils mit beiden Bolt-Medianen über 10 ms. Eine zweite Messung prüfte alle vier Treffer. Die Spalte „Bolt neu“ in der folgenden Tabelle bezeichnet diesen Zwischenstand. In diesem Kontrolllauf wurden zwei Aufwärmrunden und 15 Messrunden mit einem neuen Seed durchgeführt.

| Arbeitslast | Bolt vorher | Bolt neu | Clang-C | Neu/vorher, 95 % | Neu/C, 95 % |
|---|---:|---:|---:|---:|---:|
| list-search-long | 348,92 | 353,08 | 1.180,37 | 0,856–1,354 | 0,278–0,401 |
| path-normalize | 38,83 | 40,41 | 31,33 | 0,968–1,185 | 1,185–1,454 |
| struct-values | 138,10 | 137,83 | 133,55 | 0,867–1,145 | 0,887–1,139 |
| utf8-index-long | 122,72 | 210,07 | 291,02 | 1,583–2,095 | 0,686–0,756 |

Bei Listensuche, Pfadnormalisierung und Struct-Werten umfasst das Intervall des zweiten Laufs den Wert 1. Bei `utf8-index-long` war der neue Build im zweiten Lauf 71,2 % langsamer als der vorherige, mit einem 95-%-Intervall von 1,583–2,095. Die beiden Serien bleiben in den Rohdaten getrennt.

Auf den endgültigen 47er-Lauf angewandt ergab dieselbe Auswahlregel keinen Treffer. Unter den 25 Fällen mit zwei Bolt-Medianen über 10 ms war die größte gemessene Zunahme 19,0 % bei `queue-worklist` (13,70 auf 16,31 ms).

## Lesezugriffe und Ausrichtung des Maschinencodes

Der Zwischenstand verschob den Beginn der inneren Indexschleife um 16 Bytes. Ein Relink beider Programmstände an jeweils vier Positionen isolierte den Effekt. Bei einem Start an Offset 48 innerhalb eines 64-Byte-Blocks brauchten beide rund 193 ms. Bei den drei anderen Positionen lagen die Mediane gerundet zwischen 98 und 106 ms. Die 86 Bytes des inneren Schleifenkörpers waren vor der Korrektur gleich.

Das LLVM-Backend kennzeichnet jetzt den schnellen Pfad bestehender Zählschleifen mit einem affinen Restwertausdruck auf x86-64 Release für 32-Byte-Ausrichtung. Das gilt zum Beispiel für die Indizierung mit `(i * stride + start) % length`. Der Versuch mit vier Linkpositionen ergab mit der Korrektur Mediane von 103 bis 107 ms. Die folgende Tabelle stammt aus vollständigen Compiler-Builds.

| Serie | Bolt vorher | Zwischenstand | Bolt endgültig | Clang-C | Endgültig/vorher, 95 % | Endgültig/zwischen, 95 % |
|---|---:|---:|---:|---:|---:|---:|
| Unter paralleler Testlast | 190,29 | 339,66 | 192,62 | 392,81 | 0,665–1,743 | 0,366–1,060 |
| Bestätigung nach der regulären Suite | 132,69 | 267,00 | 122,38 | 303,66 | 0,759–1,107 | 0,379–0,551 |

## Korrektheit und gemeinsame Bibliotheken

Für Base64 wurden alle Eingaben bis vier Zeichen Länge aus acht ausgewählten Zeichen sowie 480 längere Fälle mit beiden Compilerständen verglichen. Insgesamt stimmen alle 9.842 Ergebniszeilen bytegenau überein, einschließlich der Fehlermeldungen. Das Transkript hat die SHA-256-Prüfsumme `f1c8a21a2a3f0085d8ca945f49e3cbcaa12df0a3ba6f924e40e1783ba71fc030`. Ein zusätzlicher Test mit Standard- und URL-Alphabet, Padding und Leerraum liefert im Interpreter und mit dem C++-Backend dieselben Ergebnisse.

Die UTF-8-Prüfungen umfassen 84.153 strikte Validierungsfälle und zwei Korpora mit jeweils 7.000 Editierfolgen unter Fast Debug und LLVM Release. Der neue Korpus prüft gehaltene Kopien, Ergebnisbytes und 4.082 erwartete Formatfehler. Die finalen 49.152 Bytes beider Langläufe stimmen jeweils mit den separat erzeugten C- und Python-Ergebnissen überein. Grenztests decken zusätzlich fehlgeschlagene Puffervergrößerungen in Arenen sowie die Stack- und Heap-Grenzen bei Stringverkettungen ab.

Bei einem ungültigen UTF-8-Edit bleibt die Fehlermeldung an der Aufrufstelle gleich. Im internen Stacktrace kann der zusätzliche Helfer erscheinen.

Wer eine separat ausgelieferte native Bolt-Bibliothek austauscht, muss die Bind-ID beachten. Ein Linux-Test mit identischer Bind-ID lief in allen vier Alt/Neu-Kombinationen. Sobald eine Shared Library selbst den neuen privaten UTF-8-Helfer einbindet, kann sich ihre Bind-ID ändern. In diesem Fall müssen Bibliothek und konsumierende Anwendung zusammen neu gebaut werden. Beide passenden Kombinationen liefen, und der Loader wies beide über Kreuz gemischten Kombinationen zurück. Der bestehende Vertrag ist in [Projects.md](../../docs/Projects.md) beschrieben.

Der Zwischenstand vor der x86-64-Ausrichtung bestand 475 Frontend-Tests, 1024 native Tests und alle 11 Verhaltenssuiten. Die Inventare wurden anhand der Testnummern und Namen mit den Erfolgsprotokollen abgeglichen. Mit dem korrigierten Compiler bestanden die beiden Modulo-Kontrollen und acht UTF-8-Prüfprogramme jeweils unter LLVM Release und Fast Debug, insgesamt 20 Ausführungen. Die vollständigen Abschlussprüfungen des ausgelieferten Commits sind in [Entwurfs-PR #6](https://github.com/Ben-Scr/Bolt-Language/pull/6) vermerkt.

## Messmethode und Reproduktion

Linux x86-64, AMD EPYC 9V74, LLVM/Clang 19.1.7 und GCC 14. Die Zeiten erfassen den gesamten gestarteten Prozess einschließlich Initialisierung, Ergebnisprüfung im Programm und Ausgabe. Die Übersetzung erfolgt vor der Zeitmessung. Der Harness prüft die Ausgabe jedes Prozesses. Die regulären Fälle liefen mit fester CPU-Zuordnung, zwei Aufwärmrunden und elf Messrunden pro Profil. Die Fokusmessungen verwenden je zwei Aufwärmrunden und 15 oder 25 Messrunden. Vorher, nachher und die zugehörige C-Kontrolle laufen je Runde in zufälliger Reihenfolge. Der getrennte GCC-Lauf für Base64 ist als solcher gekennzeichnet.

Die fokussierten Zeitreihen für Base64, Puffer, Stringverkettung und UTF-8-Schreibzugriffe wurden vor der abschließenden Änderung an der x86-64-Schleifenausrichtung erhoben. Die daraus zitierten Bestätigungsprogramme wurden mit dem endgültigen Compiler neu gebaut und anhand ihrer SHA-256-Werte mit den tatsächlich vermessenen Executables verglichen. Die reguläre Suite und der Vierwege-Vergleich der Lesezugriffe liefen direkt mit dem endgültigen SDK.

Die Intervalle beruhen auf 4.000 gepaarten Bootstrap-Stichproben über die Messrunden und beziehen sich auf das Verhältnis der Mediane. Die erste Fokusserie lief parallel zum breiten Vergleich. Die Bestätigungsserien liefen nach dessen Abschluss. Andere Prozesse auf dem gemeinsam genutzten Host erzeugen Streuung. Insbesondere bei kurzen Arbeitslasten begrenzt der Prozessstart die Aussage über den eigentlichen Rechenkern.

```sh
python3 benchmarks/performance/suite.py --regular --before "$OLD_BOLT" --bolt "$NEW_BOLT" --cc clang-19 --cflag=-ffp-contract=off --warmup 2 --runs 11 --json regular.json
python3 benchmarks/performance/suite.py --cases buffer-grow-self-long buffer-grow-sibling-long --before "$OLD_BOLT" --bolt "$NEW_BOLT" --cc clang-19 --cflag=-ffp-contract=off --warmup 2 --runs 25 --seed 20261206 --json buffer.json
python3 benchmarks/performance/suite.py --sustained --cases base64-decode utf8-roundtrip-long-inplace utf8-roundtrip-long-inplace-changing --before "$OLD_BOLT" --bolt "$NEW_BOLT" --cc clang-19 --cflag=-ffp-contract=off --warmup 2 --runs 25 --json text.json
python3 benchmarks/results/native-c-linux-x64-round5-string-sizes.py --before "$OLD_BOLT" --bolt "$NEW_BOLT" --clang clang-19 --gcc gcc --json strings.json
```

Die [Messdaten](native-c-linux-x64-2026-12-06-round5.json) enthalten die einzelnen Prozesszeiten, die Messreihenfolge, Prüfsummen und Compilerkennungen.
