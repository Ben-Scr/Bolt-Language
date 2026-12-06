# Native Laufzeiten von Bolt und C auf Linux x64, Runde 4

6. Dezember 2026

Beim Anhängen in reservierte Puffer sank die Laufzeit gegenüber `6e4916f` um **20,0 %** für große Kopien zwischen zwei Puffern und um **22,5 %** für den langen Selbstkopiertest. In beiden Fällen umfasst das 95-%-Intervall gegenüber Clang den Wert 1. Die beiden UTF-8-Tests mit direkter Änderung eines privaten Strings wurden ebenfalls schneller. Die spezialisierte C-Implementierung blieb dort mehr als doppelt so schnell.

Die reguläre Suite ergab für **33 von 46** Arbeitslasten einen niedrigeren Median für Bolt als für C. Der neu gebaute Vergleichscompiler erreichte im selben Versuch **32 von 46**. Die Zählung gewichtet jeden Fall gleich und bezieht sich auf diesen Host.

## Buffer.AppendBuffer

Bei skalaren Elementen und einfachen Structs kann der Compiler direkt in die freie Kapazität kopieren. Startindex, Quelllänge, Zielkapazität und aktive Iteratoren werden geprüft. Beim Selbstanhängen endet der gültige Quellbereich spätestens am bisherigen Pufferende, an dem der Zielbereich beginnt. Die C-Gegenstücke verwenden `memcpy` und dieselben wechselnden Quellbereiche und Stichproben.

| Reserve vorhanden | Durchläufe | Bolt vorher (ms) | Bolt neu (ms) | C (ms) | Neu/vorher, 95-%-Intervall | Neu/C, 95-%-Intervall |
|---|---:|---:|---:|---:|---:|---:|
| Zwei Puffer, 8.192–10.239 Werte | 524.288 | 510,56 | 408,21 | 402,32 | 0,680–0,898 | 0,967–1,058 |
| Selbstkopie, 4.096–6.143 Werte | 524.288 | 263,38 | 198,78 | 204,02 | 0,716–0,799 | 0,888–1,028 |
| Selbstkopie, 4.096–6.143 Werte | 1.048.576 | 549,26 | 425,86 | 434,54 | 0,673–0,828 | 0,884–1,028 |

Bei 524.288 Selbstkopien lag der neue Median mit 198,78 ms knapp unter der 200-ms-Schwelle der Suite. Der Bestätigungslauf verdoppelt die Schleifengrenze beider Programme. Seine unabhängig berechnete Prüfsumme beträgt `20864637855280`.

| Weitere Kopierfälle | Bolt vorher (ms) | Bolt neu (ms) | C (ms) | Neu/vorher, 95-%-Intervall |
|---|---:|---:|---:|---:|
| Zweiter Puffer, 1–16 Integer | 298,31 | 207,93 | 193,41 | 0,640–0,757 |
| Selbstkopie, 1–16 Integer | 302,13 | 211,47 | 208,58 | 0,639–0,816 |
| Selbstkopie mit Wachstum | 92,54 | 73,68 | 30,71 | 0,703–1,038 |
| Zweiter Puffer mit Wachstum | 52,92 | 51,91 | 19,14 | 0,895–1,195 |
| Große Kopie mit Iterator über dritten Puffer | 249,67 | 258,11 | 201,08 | 0,861–1,180 |
| Strings mit eigenem Speicher | 22,14 | 19,84 | 17,70 | 0,741–1,359 |

Bei 1–16 Integern sank die Laufzeit um rund 30 % in beiden Fällen. Die Wachstumstests erzeugen pro Runde einen neuen Puffer und überschreiten seine reservierte Kapazität. Die C-Implementierungen benutzen `realloc`. Hier benötigte Bolt weiterhin deutlich mehr Zeit. Bei aktiven Iteratoren und besitzenden Elementen greift der allgemeine Pfad. Der String-Kontrollfall erzeugte mit beiden Bolt-Compilern byteidentische ausführbare Programme.

## Einzelne Byteänderungen in UTF-8-Strings

Das LLVM-Backend hält die Hilfsmethode `CopyUtf8Edit` als getrennten Aufruf. Dadurch entfallen auf dem häufigen Pfad für private ASCII-Änderungen Verwaltungsoperationen für temporäre Strings des Kopierpfads. Bei sichtbarer String-Kopie oder geänderten Nicht-ASCII-Bytes bleiben die bisherigen Kopier- und Validierungsregeln wirksam.

Die C-Kontrollen schreiben direkt in ihren privaten Puffer und verwenden die bekannte Zeichenanzahl. Jedes Programm führt 201.326.592 Schreiboperationen auf 4.096 Positionen aus. In der ersten Folge bleibt nach dem ersten Umlauf der Inhalt an jeder Position gleich. In der zweiten Folge erhält jede erneut besuchte Position einen anderen Wert.

| Bytefolge | Bolt vorher (ms) | Bolt neu (ms) | C (ms) | Neu/vorher, 95-%-Intervall | Neu/C, 95-%-Intervall |
|---|---:|---:|---:|---:|---:|
| Gleicher Wert bei späteren Besuchen | 761,51 | 629,50 | 275,30 | 0,755–0,904 | 2,142–2,680 |
| Anderer Wert bei jedem Besuch | 756,50 | 691,12 | 291,99 | 0,828–0,974 | 2,162–2,626 |

Beide Folgen liefern `6611671922688`. Zusätzlich wurde das vollständige 49.152-Byte-Ergebnis mit einem unabhängigen Modell verglichen. Das JSON enthält für jeden der beiden verschiedenen Endzustände den geprüften SHA-256-Wert. Für die dauerhaft wechselnde Folge erzeugt der versionierte Suite-Fall `utf8-roundtrip-long-inplace-changing` mit `--sustained` exakt dieselben zu kompilierenden C- und Bolt-Quelltexte wie die gemeinsame Zeitmessung. Das bestätigen die getrennt erhobenen SHA-256-Werte der Eingabedateien.

| Allgemeiner Kopierpfad | Änderungen | Bolt vorher (ms) | Bolt neu (ms) | Neu/vorher, 95-%-Intervall |
|---|---:|---:|---:|---:|
| Vorherige String-Kopie wird gelesen | 1.048.576 | 72,96 | 76,50 | 0,684–1,484 |
| Fortsetzungsbyte eines Nicht-ASCII-Zeichens | 1.048.576 | 68,08 | 73,94 | 0,737–1,533 |
| Vorherige String-Kopie wird gelesen | 8.388.608 | 344,82 | 339,72 | 0,857–1,084 |
| Fortsetzungsbyte eines Nicht-ASCII-Zeichens | 8.388.608 | 469,34 | 387,81 | 0,766–0,967 |

Die beiden kurzen Kontrollen und die lange Kontrolle mit gehaltener Kopie zeigen breite Intervalle. Beim langen Nicht-ASCII-Fall lag das Intervall für neu/vorher unter 1. Diese vier Reihen vergleichen die beiden Bolt-Compiler.

## Vier direkte Vergleiche mit Clang und GCC

Auf CPU 6 wurden die drei Programme pro Fall gemeinsam in wechselnder Reihenfolge gemessen. Die C-Compiler erhielten denselben Quelltext und dieselben Optimierungsflags. Bei der Verkettung kurzer Strings liefen 16 Millionen Iterationen, bei den Kopien jeweils 524.288 und beim wechselnden UTF-8-Text 201.326.592.

| Fall | Bolt neu (ms) | Clang 19 (ms) | GCC 14 (ms) |
|---|---:|---:|---:|
| `string-concat` | 192,02 | 221,43 | 215,58 |
| `buffer-append-sibling-long` | 405,54 | 398,91 | 392,80 |
| `buffer-append-self-long` | 199,48 | 195,12 | 204,19 |
| `utf8-roundtrip-long-inplace-changing` | 743,45 | 302,81 | 286,32 |

Bolt lag in dieser Messung bei kurzen Verkettungen vor beiden C-Compilern. Bei der dauerhaft wechselnden UTF-8-Folge blieb auch GCC deutlich schneller. Die Unterschiede zwischen den separat gemessenen Reihen zeigen, wie stark Hostlast und Ausführungsreihenfolge Einzelvergleiche beeinflussen können.

## Alle 46 regulären Arbeitslasten

Je Fall wurden zwei Aufwärmrunden und elf Messrunden durchgeführt. In 17 Fällen lagen sowohl der neue Bolt-Median als auch der C-Median unter 10 ms. Die Spalte Neu/C gibt das Verhältnis der Mediane an. Werte unter 1 bedeuten eine kürzere Bolt-Laufzeit.

| Fall | Bolt vorher (ms) | Bolt neu (ms) | Clang 19 (ms) | Neu/C |
|---|---:|---:|---:|---:|
| `arithmetic` | 597,21 | 609,07 | 627,43 | 0,971 |
| `array-equality` | 4,19 | 4,42 | 4,36 | 1,013 |
| `ascii-utf8-decode` | 6,46 | 6,43 | 19,42 | 0,331 |
| `base64url-encode` | 5,04 | 5,62 | 4,85 | 1,158 |
| `buffer-long` | 2,29 | 1,94 | 510,16 | 0,004 |
| `buffer-record-add-long` | 1,82 | 1,82 | 3,64 | 0,499 |
| `buffer-record-add` | 1,83 | 1,93 | 2,06 | 0,934 |
| `buffer-truncate-long` | 188,84 | 189,15 | 189,77 | 0,997 |
| `buffer-truncate` | 4,24 | 4,22 | 4,13 | 1,022 |
| `buffer` | 1,72 | 0,98 | 2,85 | 0,345 |
| `constant-divisor` | 58,01 | 60,14 | 58,07 | 1,036 |
| `dictionary-string-long` | 225,19 | 202,68 | 920,24 | 0,220 |
| `dictionary-string` | 9,01 | 8,53 | 28,86 | 0,296 |
| `float-parse` | 156,73 | 191,75 | 161,62 | 1,186 |
| `fp-integrate` | 225,94 | 224,30 | 226,70 | 0,989 |
| `indirect-array` | 211,39 | 227,00 | 247,28 | 0,918 |
| `linked-list-contains` | 42,50 | 41,79 | 37,40 | 1,117 |
| `list-edit-long` | 84,56 | 80,08 | 235,47 | 0,340 |
| `list-edit` | 10,04 | 9,18 | 26,55 | 0,346 |
| `list-fill-clear` | 1,99 | 1,97 | 2,12 | 0,929 |
| `list-materialized` | 8,81 | 9,09 | 7,98 | 1,139 |
| `list-search-long` | 260,95 | 257,00 | 801,05 | 0,321 |
| `list-search-u64` | 816,82 | 774,62 | 1.097,66 | 0,706 |
| `list-search` | 3,69 | 3,88 | 9,64 | 0,402 |
| `memory-long` | 589,85 | 552,99 | 742,16 | 0,745 |
| `memory` | 134,25 | 138,17 | 174,61 | 0,791 |
| `path-normalize` | 21,49 | 21,77 | 17,50 | 1,245 |
| `pointers` | 114,57 | 112,08 | 328,15 | 0,342 |
| `queue-worklist-long` | 100,24 | 105,00 | 187,79 | 0,559 |
| `queue-worklist` | 8,34 | 7,67 | 15,12 | 0,507 |
| `scientific-double-parse` | 211,61 | 204,08 | 414,28 | 0,493 |
| `span-copy` | 12,20 | 12,32 | 11,05 | 1,114 |
| `string-affixes` | 4,87 | 4,86 | 4,68 | 1,039 |
| `string-append` | 2,27 | 1,78 | 2,26 | 0,788 |
| `string-concat` | 7,73 | 8,43 | 9,06 | 0,930 |
| `string-equality` | 21,96 | 19,52 | 24,90 | 0,784 |
| `struct-buffer` | 8,50 | 8,49 | 7,11 | 1,195 |
| `struct-copy-small` | 2,12 | 2,09 | 1,82 | 1,146 |
| `struct-copy-wide` | 5,39 | 4,42 | 4,64 | 0,952 |
| `struct-values` | 115,23 | 112,50 | 114,25 | 0,985 |
| `struct-zero` | 16,11 | 16,20 | 15,51 | 1,044 |
| `text-encoding` | 2,11 | 2,06 | 2,08 | 0,989 |
| `utf8-index-long` | 123,84 | 142,46 | 316,11 | 0,451 |
| `utf8-index` | 1,81 | 1,66 | 2,06 | 0,805 |
| `utf8-roundtrip-long` | 2,19 | 2,11 | 459,08 | 0,005 |
| `utf8-roundtrip` | 2,19 | 1,92 | 43,38 | 0,044 |

## Messbedingungen und Nachvollziehbarkeit

Beide Bolt-SDKs wurden für diesen Vergleich neu gebaut. Die Basis ist `6e4916f4b68b11a08b4ddd597e99b506cfeee56c` mit Compiler-SHA-256 `4892955f498c757d0777466a548cd68c3a43740f51627d781f530a1375ef0a09`. Der neue Compiler stammt aus dem Quellstand dieses Berichts und hat SHA-256 `8858c54cb41d8b8616ea4a3b9c3f9713ab940336e0ac89044f386fda4977e3c1`.

Linux x86-64 auf einem AMD EPYC 9V74, LLVM und Clang 19.1.7. Bolt nutzte `--release --backend llvm --require-native`, C nutzte `-O3 -ffp-contract=off`. Gemessen wurde die Laufzeit des ganzen Prozesses einschließlich Start und Ausgabe. Die regulären Fälle verteilten sich auf die logischen CPUs 2, 4 und 7. Die AppendBuffer-Vergleiche verwendeten CPU 6, die UTF-8-Vergleiche mit dem vorherigen Compiler CPU 8. Gleichzeitig laufende Prozesse und die gemeinsame Hostlast können Einzelwerte und hohe Perzentile beeinflussen.

Die fokussierten Vergleiche verwenden zwei Aufwärmrunden und 15 Messrunden, die langen UTF-8-Kopierkontrollen 25 Messrunden. Die Ausführungsreihenfolge wechselte innerhalb der Runden. Die 95-%-Intervalle beruhen auf 4.000 Bootstrap-Stichproben vollständiger Messrunden und verwenden das Verhältnis der Mediane.

Für `utf8-index-long`, `float-parse`, `string-concat`, `base64url-encode` und `indirect-array` ergab ein gesonderter Build im gleichen Verzeichnis paarweise identische `.text`- und `.rodata`-Abschnitte. Bei der erneuten Messung von `utf8-index-long` betrug das 95-%-Intervall für neu/vorher 0,787–1,125. Bei `float-parse` betrug es 0,802–1,114.

Vier direkte Puffer- und Eigentumstests liefen mit beiden SDKs unter Fast Debug und LLVM Release erfolgreich, insgesamt 16 Ausführungen. Auf dem finalen SDK bestanden alle 475 Frontend-Prüfungen, 1.024 nativen Prüfungen und elf CLI-Verhaltenstests. Die Unit-Suiten liefen in Gruppen. Die Ergebnisse jeder Gruppe wurden anhand von Testname und Position mit dem vollständigen Inventar abgeglichen. Auf Fast Debug und LLVM Release stimmten jeweils die Ergebnisse von 84.153 UTF-8-Eingaben und 7.000 Editierfolgen mit einem unabhängigen Python-Modell überein. Die gezielten Tests für gemeinsam gehaltene Strings, Hashes, Iteratoren und Threads bestanden auf beiden Backends.

Die beiden versionierten Pufferfälle sind über die folgende Auswahl reproduzierbar. Die 46 regulären Fälle werden über `--regular` ausgewählt.

```sh
python3 benchmarks/performance/suite.py --cases buffer-append-sibling-long buffer-append-self-long --bolt /pfad/neu/bolt --before /pfad/basis/bolt --cc clang-19 --cflag=-ffp-contract=off --warmup 2 --runs 15 --json buffer.json
python3 benchmarks/performance/suite.py --sustained --cases utf8-roundtrip-long-inplace utf8-roundtrip-long-inplace-changing --bolt /pfad/neu/bolt --before /pfad/basis/bolt --cc clang-19 --cflag=-ffp-contract=off --warmup 2 --runs 15 --json utf8.json
```

Einzelzeiten, Reihenfolgen, Prüfausgaben, Quell- und Binärhashes sowie die zusätzlichen Testprogramme stehen in der [Messdatei](native-c-linux-x64-2026-12-06-round4.json).
