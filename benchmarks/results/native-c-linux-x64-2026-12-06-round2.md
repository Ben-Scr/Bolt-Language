# Zweite Optimierungsrunde für Bolt Native Release auf Linux x86-64

Verglichen wurden der vorherige Stand von PR #6 (`befde2b`) und `5f4929e` auf einem AMD EPYC 9V74. Alle 46 regulären Fälle lieferten die erwarteten Ausgaben. Bolt hatte in 31 Fällen den niedrigeren Median und Clang-C in 15. Jeder Fall zählt einmal, unabhängig von seiner Laufzeit. [Einzelzeiten, Prüfsummen und Reihenfolge](native-c-linux-x64-2026-12-06-round2.json)

| Arbeitslast | Bolt vorher (ms) | Bolt nachher (ms) | Clang-C (ms) | Faktor vorher/nachher |
|---|---:|---:|---:|---:|
| Dictionary mit String-Schlüsseln | 1082.43 | 246.90 | 973.20 | 4.38× |
| Dictionary, C mit vorberechneten Hashes | 1073.90 | 209.66 | 240.81 | 5.12× |
| Span-Kopie mit überlappenden und getrennten Bereichen | 31.49 | 13.30 | 13.06 | 2.37× |
| Ganzzahl-Arrays, zwei Millionen Vergleiche | 515.77 | 287.12 | 300.70 | 1.80× |
| UTF-8-Rundlauf, skalare C-Referenz | 547.65 | 24.25 | 456.30 | 22.58× |
| UTF-8-Rundlauf, SSE2-Validierung in C | 647.37 | 22.22 | 73.65 | 29.13× |
| UTF-8-Rundlauf, C nutzt die bekannte Einzeländerung | 506.86 | 20.30 | 13.98 | 24.97× |

## Messung

Jede Tabellenzeile beruht auf 15 gemessenen Durchläufen nach zwei Aufwärmrunden. Pro Runde liefen alle drei Programme in zufälliger Reihenfolge auf demselben logischen Kern. Die breitere Messung mit allen regulären Fällen verwendete elf Durchläufe nach zwei Aufwärmrunden auf CPU 4. Die Zeiten umfassen Prozessstart, Arbeitslast und Ausgabe. Die Übersetzung liegt außerhalb der Zeitmessung. Andere Prozesse nutzten den Rechner gleichzeitig. Die JSON-Datei enthält alle Einzelzeiten und den verwendeten Kern. Beim Dictionary mit vorberechneten Hashes beträgt das gepaarte 95-%-Bootstrap-Intervall für das Verhältnis Bolt/C 0,838 bis 0,958. Bei den Arrays umfasst das Intervall 0,858 bis 1,050 und bei den Spans 0,824 bis 1,277. Die letzten beiden Vergleiche lassen Gleichstand zu.

## Arbeitslasten

- Das Dictionary liest 33.554.432-mal aus 1.024 Schlüsseln. Für lesende Aufrufe kann Bolt die zusätzliche Besitzreferenz auf den letzten String-Parameter einsparen, wenn die vollständige Aufrufkette den String weder ändern noch herausgeben kann. Der Compiler berücksichtigt nun den Fehlerpfad einer eingebauten Ausnahme mit konstanter Meldung. In der ersten C-Referenz wird der Hash bei jeder Suche berechnet, in der zweiten ist er wie bei wiederverwendeten Bolt-Strings verfügbar.
- Der Span-Test bewegt 100.000-mal zwischen 2.048 und 3.071 Ganzzahlen. Die vier Varianten wechseln zwischen beiden Überlappungsrichtungen und getrennten Bereichen. Der Compiler erzeugt den Aufbau und die Freigabe einer Standardausnahme mit konstanter Meldung im Fehlerpfad. Dadurch trägt eine erfolgreiche Bereichsprüfung weniger Arbeit.
- Der Array-Test vergleicht zwei 16-KiB-Arrays. Wenn der Compiler beweist, dass ein lokales Ganzzahl-Array ausschließlich Nullen enthalten kann, braucht er nur die Daten des anderen Arrays zu lesen. In der C-Referenz übernimmt `memcmp` den Vergleich. Schreibzugriffe über Referenzen und Zeiger sowie unbekannte Werte begrenzen den Nachweis.
- Der UTF-8-Test ändert in einem 49.152-Byte-Text in 12.288 Durchläufen jeweils ein ASCII-Byte. Er liest die Zeichenanzahl und bildet anschließend eine Prüfsumme über alle Ergebnisbytes. Bolt behält das zuletzt validierte Ergebnis und die Zeichenanzahl innerhalb der Schleife. Stimmen String-Identität und ASCII-Bedingung überein, gilt die Zeichenanzahl auch nach der Änderung. Sonst prüft Bolt alle geänderten Bytes vor der Zuweisung. Die skalare und die SSE2-Referenz validieren in jeder Runde den ganzen Text. Die dritte C-Referenz kennt die einzelne Änderung und darf die bereits geprüfte Zeichenanzahl wiederverwenden. Die Ergebnisse beschreiben diesen Editierfall. Allgemeines Dekodieren beliebiger neuer Eingaben erfordert eine vollständige Prüfung.

Im längeren Kontrolllauf mit 393.216 Änderungen lag der Median bei 595,77 ms für Bolt und 382,44 ms für C mit bekannter Einzeländerung. Beide Programme lieferten die Prüfsumme `12919388160`. Bolt erzeugt bei jeder Zuweisung eine neue String-Kopie. Gehaltene ältere Werte und ein bereits begonnener String-Iterator behalten so die Semantik der ursprünglichen Zuweisung.

## Korrektheitsprüfungen

Auf dem gemessenen Stand bestanden 475 Frontend-Prüfungen, 1.024 native Prüfungen und elf Verhaltenstests. Die vollständigen Unit-Suiten liefen wegen der Speichergrenze in Gruppen. Die vier Jobs für Browser, iOS-Simulator und Android-Emulatoren für x86 und x64 waren erfolgreich. [GitHub-Actions-Lauf](https://github.com/Ben-Scr/Bolt-Language/actions/runs/47674443902)

Der UTF-8-Pfad wurde sowohl mit 84.153 Bytefolgen für gültige und ungültige Eingaben als auch mit 7.000 Folgen von Einzeländerungen gegen Python geprüft. Die zweite Prüfung vergleicht die resultierenden Bytes, Zeichenanzahlen und das Verhalten nach einer fehlgeschlagenen Änderung. Weitere Tests decken Änderungen über native Zeiger, verschachtelte Schleifen und zuvor gehaltene String-Kopien ab. Bei Standardausnahmen wurden Typ, vollständiger Text einschließlich Nullbytes, Quelldatei, Zeile, Spalte und Stacktrace mit dem vorherigen Compiler verglichen. Bei Array-Vergleichen und Span-Kopien prüfen die Tests auch veränderliche Referenzen und überlappende Bereiche. Ein Kontrolllauf mit 1.048.576 Suchzugriffen verwendete inhaltlich gleiche, getrennt allokierte Strings als gespeicherte und gesuchte Schlüssel. Dabei sank die Bolt-Laufzeit von 26,57 auf 12,33 ms. Bei unveränderter nativer Bindungstabelle funktionierten alle vier Kombinationen von neuem und vorherigem SDK für Anwendung und dynamische Bibliothek. Das Stringformat blieb für diese Tests binärkompatibel.

## Wiederholen

Die Befehle laufen im Repository-Stamm. Die Variablen `BOLT_AFTER` und `BOLT_BEFORE` bezeichnen die jeweiligen SDKs. Die CPU-Nummern können an den Rechner angepasst werden.

```sh
suite=benchmarks/performance/suite.py
taskset -c 4 python3 "$suite" --regular --bolt "$BOLT_AFTER" --cc clang --cflag=-ffp-contract=off --warmup 2 --runs 11 --json regular.json
taskset -c 6 python3 "$suite" --sustained --cases array-equality --bolt "$BOLT_AFTER" --before "$BOLT_BEFORE" --cc clang --cflag=-ffp-contract=off --warmup 2 --runs 15 --json array.json
taskset -c 4 python3 "$suite" --cases span-copy --bolt "$BOLT_AFTER" --before "$BOLT_BEFORE" --cc clang --cflag=-ffp-contract=off --warmup 2 --runs 15 --json spanfocus.json
taskset -c 0 python3 "$suite" --cases dictionary-string-long dictionary-string-long-cached --bolt "$BOLT_AFTER" --before "$BOLT_BEFORE" --cc clang --cflag=-ffp-contract=off --warmup 2 --runs 15 --json dictfocus.json
taskset -c 8 python3 "$suite" --cases utf8-roundtrip-long utf8-roundtrip-long-simd utf8-roundtrip-long-known-edit --bolt "$BOLT_AFTER" --before "$BOLT_BEFORE" --cc clang --cflag=-ffp-contract=off --warmup 2 --runs 15 --json utf8focus.json
```
