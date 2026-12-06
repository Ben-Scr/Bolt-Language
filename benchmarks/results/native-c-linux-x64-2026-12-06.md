# Bolt Release im Vergleich mit C auf Linux x86-64

Gemessen am 6. Dezember 2026 auf einem AMD EPYC 9V74. Ausgangspunkt war `e528069`, der optimierte Quellstand ist `07020b5`. Im Lauf über alle 46 regulären Fälle lieferten beide Implementierungen die erwarteten Ausgaben. Bolt hatte bei 28 Fällen die niedrigere Medianlaufzeit, Clang-C bei 18. Die Fälle sind unterschiedlich lang und zählen hier jeweils einmal. [Einzelmessungen und Prüfsummen](native-c-linux-x64-2026-12-06.json)

| Arbeitslast | Bolt vorher (ms) | Bolt nachher (ms) | Clang-C (ms) | Beschleunigung gegenüber vorher |
|---|---:|---:|---:|---:|
| Wissenschaftliche Dezimalzahlen als `double` | 2518,00 | 243,13 | 422,86 | 10,36× |
| `LinkedList<int>.Contains` | 358,77 | 40,94 | 36,76 | 8,76× |
| POSIX-Pfade mit `..` normalisieren | 929,66 | 23,83 | 19,33 | 39,00× |
| `Span<int>.CopyTo`, überlappend und disjunkt | 44,43 | 26,26 | 13,29 | 1,69× |
| UTF-8-Rundlauf, 12,288 Wiederholungen | 1230,94 | 489,84 | 437,03 | 2,51× |
| `StartsWith`/`EndsWith`, 200 Mio. Schleifendurchläufe | 339,16 | 279,11 | 273,27 | 1,22× |

## Messverfahren

Die Tabelle verwendet je Programm 15 gemessene Prozessstarts nach zwei Aufwärmrunden. Jede Runde enthielt alle Varianten in zufälliger Reihenfolge. Die ersten fünf Zeilen liefen auf CPU 4, die letzte auf CPU 7 mit GCC 14.2 als zusätzlicher Kontrolle. Der breitere Lauf nutzte CPU 2 mit elf Messungen und zwei Aufwärmrunden je Programm. Auf anderen Kernen liefen zeitweise weitere Aufgaben. Kurze Prozesse können bei Wiederholung die Reihenfolge wechseln. Die Zeiten umfassen den Programmstart, die komplette Arbeit und die Ausgabe. Die Übersetzung liegt außerhalb der Zeitmessung.

Bolt nutzte LLVM 19.1.7 im nativen Release-Modus. Die regulären C-Programme wurden mit Clang 19.1.7 und `-O3 -DNDEBUG -std=c11 -ffp-contract=off` übersetzt. Die Prüfsumme der ausführbaren Datei und die Einzelzeiten stehen für jedes Programm in der JSON-Datei. Die Referenzimplementierung beeinflusst den Vergleich deutlich. Beim langen UTF-8-Rundlauf auf CPU 6 benötigte Bolt in einer zusätzlichen Messreihe 516.50 ms, GCC-C 567.15 ms und dieselbe C-Implementierung mit explizitem SSE2 97.42 ms. Im Präfix-/Suffix-Test erreichte GCC-C 226.80 ms.

## Änderungen und Testeingaben

- Der Parser für `double` verwendet vorberechnete Zehnerpotenzen für große positive und negative Dezimalexponenten. Ist die Rundungsentscheidung mehrdeutig, wird weiterhin exakt gerechnet. Der Laufzeitvergleich verarbeitet 3.000.011 Werte aus acht Texten. Die Korrektheitsprüfung vergleicht zusätzlich 7.538 Eingaben bitweise mit glibc.
- `LinkedList<T>.Contains` durchsucht bei primitiven numerischen Typen den zusammenhängenden Knotenspeicher. Die Standalone-Fassung prüft 16 Werte pro Block. Der Test sucht 32.768-mal in 8.192 Knoten, mit ungefähr gleich vielen Treffern und Fehlschlägen. Die reguläre C-Referenz verwendet dieselbe Blockgröße.
- Die POSIX-Pfadnormalisierung verarbeitet nicht-kanonische Pfade in einem zusammenhängenden Schreibpuffer. Die Ergebniskontrolle des Laufzeitfalls vergleicht den ganzen Pfad. Ein separater Test umfasst 3.507 Pfade mit Unicode, `.`, `..`, mehrfachen und abschließenden Trennzeichen.
- Spans mit numerischen Elementen führen eine überlappungssichere Blockkopie aus. Tests decken beide Überlappungsrichtungen, Selbstkopien, zu kleine Ziele und verwaltete Elemente ab.
- Der native Standalone-Code prüft längere gemischte UTF-8-Folgen in Blöcken und zählt dabei die Unicode-Skalarwerte. Ein unabhängiger Vergleich mit Pythons strengem UTF-8-Decoder umfasste 30.502 gültige und 53.651 ungültige Bytefolgen.
- Für begrenzte Schleifen mit mehreren bedingten Additionen kann der Compiler überflüssige Überlaufprüfungen entfernen. Die nachgewiesene Obergrenze berücksichtigt alle möglichen Additionen eines Durchlaufs. Geeignete kleine Schleifen erhalten auf x86-64 zusätzlich einen Hinweis zum Entrollen. Überlauf, Änderungen über Referenzen und veränderte Schleifenvariablen haben eigene Regressionstests.

## Wiederholen

Die Befehle laufen aus dem Repository-Stamm. `BOLT_BEFORE` und `BOLT_AFTER` bezeichnen Linux-SDKs der beiden genannten Commits. Die CPU-Nummern können an den Rechner angepasst werden.

```sh
taskset -c 2 python3 benchmarks/performance/suite.py --regular \
  --bolt "$BOLT_AFTER" --cc clang --cflag=-ffp-contract=off \
  --warmup 2 --runs 11 --json regular.json

taskset -c 4 python3 benchmarks/performance/suite.py \
  --cases path-normalize linked-list-contains scientific-double-parse span-copy utf8-roundtrip-long \
  --bolt "$BOLT_AFTER" --before "$BOLT_BEFORE" --cc clang --cflag=-ffp-contract=off \
  --warmup 2 --runs 15 --json focus.json

taskset -c 7 python3 benchmarks/performance/suite.py --sustained --cases string-affixes \
  --bolt "$BOLT_AFTER" --before "$BOLT_BEFORE" --cc clang --cflag=-ffp-contract=off \
  --warmup 2 --runs 15 --json affixes.json
```
