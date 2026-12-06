# Base64- und Base64URL-Decodierung · Runde 8

Der Vergleich mit Commit `6989db8` lief am 6. Dezember 2026 auf einem AMD EPYC 9V74 unter Linux x86-64. Im gemischten Test mit 262.144 Dekodierungen verkürzt der neue Compiler die Prozesslaufzeit um 10,8 %. Die öffentliche API übergibt ein eigenständiges Bytearray. Auch beide C-Programme reservieren für jede Ausgabe neuen Speicher und geben ihn nach der Verwendung frei.

## Eingaben und C-Referenz

Jeder Test wechselt zwischen acht Eingaben, dem Standardalphabet und dem URL-Alphabet. Alle Profile lesen aus jeder Ausgabe deren Länge und drei Positionen. Die Kontrollsummen wurden unabhängig mit Pythons Base64-Decoder berechnet. Die Eingabegröße zählt auch die tatsächlich übergebenen Padding-Zeichen.

| Arbeitslast | Alphabetzeichen je Eingabe | Aufrufe | Eingabebytes gesamt | Ausgabebytes gesamt | Prüfsumme |
| --- | --- | --- | --- | --- | --- |
| Kurze Eingaben | 2–31 | 1048576 | 11534336 | 8257536 | 311230194 |
| Gemischte Eingaben | 16–4096 | 262144 | 420446208 | 315195392 | 411122998 |
| Große Eingaben | 8190–65536 | 16384 | 503316480 | 377470976 | 382768940 |

Die optimierten C-Referenzen verarbeiten ebenfalls zwei SSSE3-Blöcke pro Schleifendurchlauf. Clang 19.1.7 und GCC 14.2 übersetzten dieselbe C-Quelle mit `-O3 -DNDEBUG -ffp-contract=off`. Die C-Funktionen implementieren den zusammenhängenden Base64-Eingabefall mit beiden Alphabeten. Bolts öffentliche Methoden unterstützen zusätzlich den bisherigen Kompatibilitätspfad für Leerraum und Fehlermeldungen.

## Laufzeiten

Die folgende Serie lief nach Abschluss der regulären Benchmarks und der lokalen Tests. Drei Aufwärmrunden gingen 25 auf derselben CPU gemischten Messrunden voraus. Alle Tabellen geben Medianwerte der verstrichenen Prozesszeit einschließlich Start und Ausgabe an.

| Arbeitslast | Bolt vorher (ms) | Bolt neu (ms) | Clang-C (ms) | GCC-C (ms) | Neu / vorher [95 %-KI] | Neu / Clang-C [95 %-KI] |
| --- | --- | --- | --- | --- | --- | --- |
| Kurze Eingaben | 118,64 | 103,26 | 19,03 | 18,48 | 0,870 [0,794–0,906] | 5,426 [5,152–5,647] |
| Gemischte Eingaben | 85,47 | 76,23 | 45,69 | 47,15 | 0,892 [0,792–0,955] | 1,668 [1,379–1,816] |
| Große Eingaben | 59,38 | 48,74 | 47,89 | 48,38 | 0,821 [0,788–0,856] | 1,018 [0,953–1,067] |

Beim großen Eingabesatz entspricht das für Bolt 10,33 GB/s Eingabedurchsatz, bei Clang-C 10,51 GB/s. Beim kurzen Satz betrug die Differenz der Mediane zwischen Bolt und Clang-C im Mittel 80,3 ns pro Aufruf.

Die erste gleich aufgebaute Messreihe lief zeitgleich mit weiteren Prüfungen auf anderen CPUs, mit denselben ausführbaren Dateien und einem anderen Seed. Nach einem Neustart wurden beide SDKs und die zwölf Fokusprogramme byteidentisch wiederhergestellt. CPU-Modell, gemeldete CPU-Funktionen, Betriebssystem und Architektur stimmten überein. Alle Zeiten und Reihenfolgen beider Reihen sind im JSON enthalten.

| Arbeitslast | Bolt vorher (ms) | Bolt neu (ms) | Clang-C (ms) | GCC-C (ms) | Neu / vorher [95 %-KI] | Neu / Clang-C [95 %-KI] |
| --- | --- | --- | --- | --- | --- | --- |
| Kurze Eingaben | 109,74 | 96,75 | 17,98 | 17,72 | 0,882 [0,872–0,904] | 5,382 [5,259–5,506] |
| Gemischte Eingaben | 76,83 | 66,40 | 41,82 | 43,86 | 0,864 [0,819–0,928] | 1,588 [1,533–1,713] |
| Große Eingaben | 57,57 | 47,85 | 44,03 | 46,40 | 0,831 [0,804–0,872] | 1,087 [1,057–1,116] |

## Änderungen und Korrektheit

Nach erfolgreicher Dekodierung kann der optimierte native Standalone-Compiler das private Ergebnisarray in den Rückgabespeicher übernehmen. Das geschieht erst nach dem letzten Schreibzugriff. Bei einem Wechsel zwischen Speicherregionen gelten die bestehenden Kopierregeln. Instrumentierte JIT-Ausführung und Debug-Builds verwenden die bisherige Rückgabe. Das Array gehört nach der Rückgabe dem Aufrufer.

Der SSSE3-Kern prüft zwei Eingabeblöcke zu je 16 Bytes gemeinsam. Sind sie gültig, schreibt er insgesamt 24 dekodierte Bytes. Der zweite Schreibzugriff überdeckt vier Bytes des ersten und endet genau an der Arraygrenze. Bei einem ungültigen Paar prüft der bisherige Einzelblockpfad ab derselben Position erneut. So wird der vollständige gültige Präfix ausgegeben, einschließlich eines gültigen ersten Blocks vor einem ungültigen zweiten Block.

Im gemischten Test fiel die Zahl der Allokationen über den gesamten Bolt-Prozess von 524.314 auf 262.170, mit jeweils ebenso vielen Freigaben. Die Aufrufstapel ordnen nach der Änderung für jede Dekodierung genau eine Allokation dem Ergebnis zu. Die frühere zusätzliche Kopie entsprach im gemischten Test 315.195.392 Nutzbytes.

Ein separater Vergleich änderte ausschließlich den SSSE3-Kern. Bei 131.072 Aufrufen mit 1.536–16.384 Base64-Zeichen sank der Median von 138,47 auf 116,83 ms. Das Verhältnis neu/vorher lag bei 0,844 [0,788–0,967]. Bei den kürzeren Kontrollreihen umfassten die Intervalle 1. Die Rohwerte stehen unter `ssse3_pair_only_control`.

Die direkte Blockprüfung erzeugte 368.640 unterschiedliche Fälle aus ein bis neun Blöcken, allen Bytewerten an jeder Position und beiden Alphabeten. Unzugängliche Speicherseiten und Markierungen an den Pufferrändern prüften die Schreibgrenzen. Dieselben Fälle bestanden auf nativem x86-64 mit SSSE3, emuliertem x86-64 mit und ohne SSSE3 und emuliertem AArch64. Jede Testkonfiguration prüfte zusätzlich null Blöcke mit Nullzeigern.

Die JIT-Kontrolle ergab vor und nach der Änderung dieselbe Erfolgsgrenze bei begrenzten Schritten und begrenzter Aufruftiefe. Beim Überschreiten eines niedrigen Budgets trat in dieser Kontrolle bereits in der Vorversion ein Prozessabbruch auf. Die Fokus-Laufzeiten stammen aus nativen Release-AOT-Programmen.

Die lokalen Prüfungen umfassten 475 Frontendtests, 1.024 native Tests und elf CLI-Testsuiten. 18.034 öffentliche Decoder-Ergebnisse und Fehlermeldungen stimmten byteweise mit Runde 7 überein. Für 4.160 gültige Ergebnisse lieferte Python denselben Inhalt. Die zwei C-Builds bestanden jeweils 9.816 unabhängige Prüffälle. Der Repository-Test hält mehrere dekodierte Ergebnisse über einen weiteren, fehlschlagenden Aufruf hinweg und prüft deren unabhängige Veränderbarkeit.

## Regulärer Vergleich

Bei 30 von 48 regulären Aufgaben lag der neue Bolt-Median bei oder unter dem Clang-C-Median. Der vorherige SDK erreichte 35 von 48 in derselben Serie. Über alle 48 Aufgaben betrug das geometrische Mittel der Verhältnisse neu/vorher 1,053. Die elf Messwerte pro Profil eignen sich besonders bei kurzen Aufgaben nur zur Orientierung.

Für Fälle mit verändertem Programm, mindestens 10 ms vorheriger Laufzeit und mehr als 15 % höherem erstem Median wurde die Messung mit drei Aufwärmrunden und 25 Wiederholungen neu angesetzt.

| Fall | Erste Messung neu / vorher | Nachmessung neu / vorher [95 %-KI] |
| --- | --- | --- |
| dictionary-string | 1,174 | 0,845 [0,725–1,151] |

Fünf Programme wechselten im ersten Medianvergleich von unter oder gleich Clang-C auf über Clang-C: `array-equality`, `fp-integrate`, `indirect-array`, `string-join-record` und `struct-copy-wide`. Für jeden Fall wurden die drei ursprünglichen Programm-Hashes reproduziert. Bei identischem Buildpfad erzeugten beide Bolt-SDKs in jedem der fünf Fälle byteidentische ausführbare Dateien. Separate Messungen mit je 15 Runden ergaben für alle fünf sowohl bei der verstrichenen Zeit als auch bei der Prozess-CPU-Zeit ein 95-%-Intervall, das für neu/vorher den Wert 1 einschließt.

## Reproduktion

Die für die Messungen verwendete C-Quelle, die ausgeführten Compiler, alle Laufzeiten, Programm-Hashes, die Prüfungen und deren Ergebnisse stehen im [JSON-Bericht](native-c-linux-x64-2026-12-06-round8.json). Die Befehle laufen vom Repository-Stamm auf Linux x86-64 mit SSSE3. `OLD_BOLT` und `NEW_BOLT` verweisen auf die ausführbaren Dateien zweier vollständig installierter SDKs.

```sh
jq -r '.c_source' benchmarks/results/native-c-linux-x64-2026-12-06-round8.json > /tmp/bolt-r8-base64.c
taskset -c 2 python3 benchmarks/results/native-c-linux-x64-round8-base64.py "$OLD_BOLT" "$NEW_BOLT" clang-19 gcc --c-source /tmp/bolt-r8-base64.c
python3 benchmarks/performance/suite.py --regular --before "$OLD_BOLT" --bolt "$NEW_BOLT" --cc clang-19 --cflag=-ffp-contract=off --warmup 2 --runs 11 --seed 442109
```
