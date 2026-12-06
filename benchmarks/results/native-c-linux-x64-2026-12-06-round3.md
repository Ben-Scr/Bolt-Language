# Dritte Optimierungsrunde für Bolt Native Release auf Linux x86-64

Bei 16 Millionen Verkettungen kurzer Strings sank die Laufzeit von 372,14 auf 217,47 ms. Die C-Implementierung mit vorberechneten Längen brauchte 248,88 ms. Das Kürzen und Wiederbefüllen eines Integer-Puffers wurde um 25,9 % schneller und erreichte auf diesem Rechner das Niveau von C. Beim wiederholten Bearbeiten eines einzelnen UTF-8-Bytes entfällt in Bolt unter bestimmten Besitzbedingungen die Vollkopie. Eine spezialisierte C-Implementierung mit direktem Schreibzugriff blieb in den beiden längsten Läufen 2,59- bis 2,65-mal so schnell wie Bolt. [Aggregierte Laufzeiten und Intervalle](native-c-linux-x64-2026-12-06-round3.json)

| Arbeitslast | Bolt vorher (ms) | Bolt nachher (ms) | Clang-C (ms) | 95-%-Intervall für Bolt nachher / C |
|---|---:|---:|---:|---:|
| 16.000.000 Verkettungen kurzer Pfadbestandteile | 372,14 | 217,47 | 248,88 | 0,807–0,950 |
| 262.144-mal Puffer kürzen und Bereiche anhängen | 288,38 | 213,74 | 213,55 | 0,911–1,061 |
| 201.326.592 UTF-8-Einzeländerungen, fester Buchstabe je Position | — | 698,56 | 263,76 | 2,505–2,936 |
| 201.326.592 UTF-8-Einzeländerungen, neuer Buchstabe bei jedem Besuch | — | 721,12 | 278,97 | 2,139–2,769 |

Alle Zeiten sind Mediane für den gesamten Prozess einschließlich Start und Ausgabe. Die langen UTF-8-Läufe vergleichen den neuen Compiler mit C. Die separate Vierermessung mit 393.216 Änderungen weiter unten umfasst beide Bolt-Versionen und zwei verschiedene C-Implementierungen.

## Kurze String-Verkettungen

Pro Iteration wählt das Programm drei kurze Strings aus einer Tabelle, setzt sie mit einem Schrägstrich zusammen und liest ein vom bisherigen Hash abhängiges Ergebnisbyte. Der neue Release-Compiler übersetzt die Kopien direkt in den Aufrufer, wenn höchstens acht Fragmente aus Literalen oder lokal gehaltenen Tabellen mit kurzen Stringliteralen stammen. Jedes Fragment darf bis zu acht UTF-8-Bytes lang sein. Der Speicher auf dem Stack setzt voraus, dass der einzige Zeiger auf das Ergebnis auf lokale byteweise Lesezugriffe beschränkt bleibt. Die C-Implementierung verwendet einen ausreichend großen lokalen Puffer, berechnet die Tabellenlängen einmal und kopiert per `memcpy`. Die gemeinsame Prüfsumme beträgt `3195341731`.

In einer zweiten Serie über zwei Millionen Iterationen mit Fragmenten von null bis sieben Byte betrug der Median 42,95 ms vorher, 36,01 ms nachher und 37,13 ms für C. In diesem kleinen Programm erhöhten die eingebetteten Kopien die von GNU `size` ausgewiesene Textgröße inklusive schreibgeschützter Daten um 3.786 Byte. Mit Tabellenwerten von 0–33, 7–65 und 70–4.096 Byte erzeugten beide Bolt-Versionen je Fall byteidentische `.text`- und `.rodata`-Abschnitte. Bei 70–4.096 Byte benötigte Bolt nachher 204,66 ms, C mit einem für diese Eingabe ausreichend großen Stackpuffer 87,11 ms. Die Einzelzeiten dieser Zusatzläufe streuten deutlich.

## Buffer.AppendRange

Der Test hält zwei Puffer mit Platz für je 16.384 Ganzzahlen. Nach dem Kürzen kopiert jede Iteration 8.192 bis 10.239 Werte aus einem wechselnden Startindex und liest 32 Stichproben. Die C-Referenz verwendet `memcpy`. Bolt kann für zusammenhängende, disjunkte Nutzdaten einfacher Werttypen die vorhandene Routine `MemoryOps.CopyPayload` aufrufen. Bei einem Anhängen aus demselben Puffer liegt das Ende des erlaubten Quellbereichs vor oder am Beginn des Zielbereichs. Der lange Test lieferte in allen Implementierungen `3902022818554`.

| Kopierte 32-Bit-Werte je Aufruf | Iterationen | Bolt vorher (ms) | Bolt nachher (ms) | C (ms) |
|---|---:|---:|---:|---:|
| 1–16 | 4.194.304 | 36,01 | 34,04 | 33,88 |
| 17–80 | 4.194.304 | 55,12 | 50,97 | 55,76 |
| 129–384 | 2.097.152 | 57,19 | 46,32 | 46,84 |

Die drei Zusatzprofile lesen je Iteration eine Stichprobe. Für 129–384 Werte beträgt das gepaarte 95-%-Intervall für das Laufzeitverhältnis neu/vorher 0,772–0,867. Für die beiden kleineren Bereiche enthält dieses Intervall den Wert 1. Alle drei neuen Mediane liegen unterhalb der 200-ms-Schwelle der Hauptmessung.

## UTF-8-Einzeländerungen und C-Referenzen

Der Text umfasst 49.152 UTF-8-Bytes, darunter ASCII, Umlaute und Emoji. Jede Iteration setzt ein ASCII-Byte an einer wechselnden Position, fragt die Zeichenanzahl ab und addiert den geänderten Bytewert. Abschließend liest das Programm den gesamten Text für die Prüfsumme. Bolt kann direkt in den vorhandenen Text schreiben, wenn die Identität des zuletzt geprüften Strings übereinstimmt, altes und neues Byte im ASCII-Bereich liegen und ausschließlich die beiden internen Referenzen den Speicher halten. Bei gehaltenen String-Kopien, einer nativen Schreibausleihe, Arenaspeicher oder anderen Byteänderungen steht der Pfad mit einer neuen Kopie zur Verfügung. Ungültiges UTF-8 löst weiterhin eine Ausnahme aus.

| C-Verfahren bei 12.288 Änderungen | Bolt vorher (ms) | Bolt nachher (ms) | C (ms) |
|---|---:|---:|---:|
| Kopieren und vollständig skalar validieren | 22,64 | 2,33 | 482,76 |
| Kopieren und vollständig mit SSE2 validieren | 18,98 | 2,17 | 63,16 |
| In einen Arbeitspuffer kopieren, bekannte ASCII-Änderung berücksichtigen | 26,51 | 2,54 | 14,29 |
| Privaten Puffer direkt ändern, bekannte Zeichenanzahl verwenden | 19,38 | 1,95 | 1,99 |

Die Zeilen wurden separat gemessen. Der Bolt-Quelltext und die Prüfsumme `409522176` stimmen für alle vier Zeilen überein. Bei nur etwa zwei Millisekunden beeinflussen Startkosten und Systemlast die Verhältnisse stark. Bei der ersten Zeile lag das 95. Perzentil für das neue Bolt-Programm bei 121,10 ms.

| Identische 393.216 Änderungen in einer gemeinsamen Messreihe | Median (ms) |
|---|---:|
| Bolt vorher | 674,06 |
| Bolt nachher | 3,87 |
| C mit Kenntnis der Einzeländerung und einer Vollkopie je Iteration | 385,83 |
| C mit Kenntnis der Einzeländerung direkt im privaten Puffer | 2,76 |

Alle vier Programme lieferten `12919388160`. Die C-Variante mit bekanntem Edit kopiert den Text zunächst in einen zweiten Puffer. Die direkte Variante prüft einmal die anfängliche Zeichenanzahl, schreibt danach an die berechnete Position und kann die Anzahl bei jeder ASCII-zu-ASCII-Änderung wiederverwenden. Bolt prüft zusätzlich die Voraussetzungen zur Wiederverwendung seiner String-Allokation.

### Was die beiden längsten Läufe messen

Im ursprünglichen Test schreibt das Programm nach dem ersten Umlauf an jede der 4.096 Positionen immer wieder denselben Buchstaben. Ein zusätzlicher Lauf verwendet für jede Position nacheinander alle 16 ASCII-Buchstaben. Bei 49.152 Besuchen je Position ändert damit jede der 201.326.592 Zuweisungen das gespeicherte Byte. Bolt benötigte 721,12 ms und C 278,97 ms. Mit der ursprünglichen Folge waren es 698,56 und 263,76 ms. In beiden Sprachen maskiert die Positionsrechnung den Rundenzähler vor der Multiplikation mit 43. Das Produkt bleibt dadurch im vorzeichenbehafteten 32-Bit-Bereich.

Die summierte Prüfsumme lautet für beide Folgen `6611671922688`, weil alle Buchstaben gleich häufig vorkommen. Ihre Reihenfolge verändert jedoch die endgültigen Bytes. Separate, ungemessene Ausgaben von Bolt und C ergaben im zusätzlichen Lauf exakt den unabhängig von Python berechneten Inhalt einschließlich aller Mehrbyte-Zeichen.

| Ergebnistext | SHA-256 der 49.152 Bytes |
|---|---|
| Ursprüngliche Buchstabenfolge | `ec9b7b7b34d8e7a369dba668192050547b31ba3678bbd3d3e05ac13181ba533f` |
| Bei jedem Besuch wechselnde Buchstaben | `8f0984c05433725229778273ca1b81a818154701aef13e9d27512ad170a29efd` |

## Nachmessung für LinkedList.Contains

In der regulären Messreihe lagen die Mediane beim Suchen in einer Liste aus 8.192 Ganzzahlen bei 42,61 ms vorher und 54,80 ms nachher. Die Nachmessung auf CPU 3 verwendete für beide SDKs denselben Quell- und Ausgabepfad. In 15 gepaarten Runden benötigte die vorherige Version 40,00 ms, die neue 41,49 ms und Clang-C 36,73 ms. Das 95-%-Intervall für das Verhältnis neu/vorher beträgt 0,994–1,064. In allen Fällen war die Sollausgabe `268296192`. Sämtliche zur Laufzeit geladenen ELF-Abschnitte der beiden Bolt-Programme sind bytegleich. Von den 19 benannten Abschnitten unterscheidet sich allein die Symbolnamen-Tabelle `.strtab`. Der große Zeitabstand der ersten Reihe trat in der Nachmessung nicht erneut auf.

## Messumgebung und Korrektheit

Verglichen wurden die Quellstände `b507ce1e276308af4ba25e7cfed12408d8b2f49e` und `6e4916f4b68b11a08b4ddd597e99b506cfeee56c`. Beide SDKs melden Bolt 0.1.0. Gemessen wurde mit LLVM 19.1.7 und Debian Clang 19.1.7 auf einem AMD EPYC 9V74 unter Linux x86-64 mit glibc 2.41. Die SHA-256 des vorherigen Compilers lautet `d39abc8c5295b3c838bc27e0bdc93e8ff847dd39cf35aa0afce1cd1c41cec76d`, die des neuen Compilers `020f3a97d42cbb25b3cb784d5a5e353f026931afd68ba2c84ccaf2ec9319f4d1`.

Die Hauptmessungen liefen nach zwei Aufwärmrunden jeweils 15-mal mit wechselnder Reihenfolge auf einem festen logischen Kern. Die Suite prüfte bei jedem Start den Exitcode und die Sollausgabe. Die Übersetzung erfolgt vor der Zeitmessung. Die Bootstrap-Intervalle verwenden 4.000 Wiederholungen mit gemeinsam gezogenen Runden. Die Suite kennzeichnet einen Vergleich als ausreichend lang, wenn beide Mediane mindestens 200 ms erreichen. Andere Prozesse liefen gleichzeitig. Die Hauptreihen verwenden den Zufallsstartwert 442109. Die Zusatzmessungen für Stringgrößen nutzten neun Messrunden nach zwei Aufwärmrunden und den Startwert 9324. Die zusätzlichen Buffer-Größenprofile verwendeten 15 Messrunden nach zwei Aufwärmrunden und den Startwert 38757.

Alle 475 Frontend-Prüfungen und elf Verhaltenstests bestanden. Beim Lauf über das gesamte Inventar von 1.024 nativen Prüfungen waren 399 unterschiedliche Prüfungen im letzten bestätigten Zwischenstand erfolgreich. Der Ausfall der Ausführungsumgebung unterbrach diesen Lauf und den breiten Vergleich mit 46 regulären Arbeitslasten. Ein Gesamtergebnis für diese beiden Läufe steht aus.

Die gezielten Tests für String-Verkettungen bestanden mit LLVM-Release-AOT und Fast-AOT für leere Strings, exakt 64 Byte, eingebettete Nullbytes, UTF-8, beschreibbare Aliase und einen auf 4.096 Byte vergrößerten Tabelleneintrag. Die Buffer-Tests decken leere und ungültige Bereiche, Änderungen während einer Iteration, verschiedene Kopiergrenzen und die Lebensdauer von Puffern ab. Für UTF-8 stimmten bei beiden Backends 84.153 Bytefolgen und 7.000 Änderungsfolgen mit den Python-Referenzergebnissen überein. Bei ungültigen UTF-8-Änderungen enthält der interne Stacktrace nun einen zusätzlichen Aufruf von `CopyUtf8Edit`. Die fünf direkt verglichenen Diagnosefälle behielten ihre Fehlertexte und Quellpositionen.

Für die Prüfung der Binärschnittstelle wurden eine native Linux-x64-Anwendung und eine dynamische Bolt-Bibliothek mit beiden SDKs übersetzt und in allen vier Kombinationen ausgeführt. Die Bibliotheken exportierten dieselbe Bindungskennung. Die alte Bibliothek lieferte als Markierung den Bytewert `122`, die neue `121`. Sowohl die alte als auch die neue Anwendung gaben nach Austausch der Bibliothek genau deren Markierung aus und beendeten sich mit Exitcode 0. Der Test prüfte außerdem eine gehaltene String-Kopie, eingebettete Nullbytes und Änderungen an der Unicode-Zeichenanzahl durch Schreiben über einen nativen Zeiger.

Für den gemessenen Quellstand `6e4916f` bestanden alle vier Plattformprüfungen für den Browser, den iOS-Simulator sowie die Android-Emulatoren x86 (API 29) und x86-64 (API 35). [GitHub-Actions-Lauf mit den vier Jobs](https://github.com/Ben-Scr/Bolt-Language/actions/runs/47681615244)

## Messungen wiederholen

Im Repository-Stamm bezeichnen `BOLT_BEFORE` und `BOLT_AFTER` die ausführbaren Compiler beider SDKs. `CC` bezeichnet Clang 19.1.7. Auf anderen Rechnern müssen die logischen CPU-Nummern verfügbar sein.

```sh
suite=benchmarks/performance/suite.py
taskset -c 3 python3 "$suite" --sustained --cases string-concat --bolt "$BOLT_AFTER" --before "$BOLT_BEFORE" --cc "$CC" --cflag=-ffp-contract=off --warmup 2 --runs 15 --json concat.json
taskset -c 6 python3 "$suite" --cases buffer-truncate-long --bolt "$BOLT_AFTER" --before "$BOLT_BEFORE" --cc "$CC" --cflag=-ffp-contract=off --warmup 2 --runs 15 --json buffer.json
taskset -c 8 python3 "$suite" --cases utf8-roundtrip-long utf8-roundtrip-long-simd utf8-roundtrip-long-known-edit utf8-roundtrip-long-inplace --bolt "$BOLT_AFTER" --before "$BOLT_BEFORE" --cc "$CC" --cflag=-ffp-contract=off --warmup 2 --runs 15 --json utf8.json
taskset -c 8 python3 "$suite" --sustained --cases utf8-roundtrip-long-inplace --bolt "$BOLT_AFTER" --cc "$CC" --cflag=-ffp-contract=off --warmup 2 --runs 15 --json utf8-long.json
```

Für die Vierermessung die Schleifengrenze `round < 768;` in den beiden UTF-8-Quelldateien durch `round < 393216;` ersetzen. Die neue und die vorherige Bolt-Version jeweils mit `--release --backend llvm --require-native` bauen. Die zwei C-Versionen mit `-std=c11 -O3 -DNDEBUG -ffp-contract=off` und jeweils einer der Definitionen `BENCH_UTF8_INPLACE_EDIT=1` und `BENCH_UTF8_KNOWN_EDIT=1` bauen. Alle vier Programme in jeder Runde mit der im JSON gespeicherten Reihenfolge starten und die gemeinsame Sollausgabe prüfen. Für die beiden Aufwärmrunden beginnt die Reihenfolge mit den Varianten C direkt, C mit Kopie, Bolt neu und Bolt vorher, die Python mit `random.Random(442109).shuffle` vor jeder Runde neu mischt.

Die Stringgrößen-Kontrollen ersetzen die Tabellenwerte in der Reihenfolge des Fixtures durch Wiederholungen der ASCII-Zeichen A bis H. Die acht Längen stehen je Variante im JSON. Die C-Puffergröße beträgt das Dreifache der größten Länge plus zwei Byte. Die Buffer-Kontrollen verwenden anstelle des regulären Kopierumfangs `minimum + ((pass * 31) & (maximum - minimum))` und lesen eine Stichprobe bei `(pass * 37) % length`. Die Iterationszahlen und Sollausgaben stehen ebenfalls im JSON.

Für die UTF-8-Kontrolle mit wechselnden Buchstaben wird eine temporäre Kopie des Benchmark-Verzeichnisses verwendet. In der C- und der Bolt-Datei ändert sich jeweils nur der Ausdruck für den neuen Bytewert. Die Suite erzeugt die lange Schleife und die vor Überlauf geschützte Positionsrechnung.

```sh
control_dir=$(mktemp -d)
cp -R benchmarks/performance "$control_dir/performance"
python3 - "$control_dir/performance/cases" <<'PYTHON'
from pathlib import Path
import sys

for extension in ("c", "bolt"):
    fixture = Path(sys.argv[1]) / ("utf8-roundtrip." + extension)
    source = fixture.read_bytes()
    old = b"65 + (round & 15)"
    assert source.count(old) == 1
    fixture.write_bytes(source.replace(old, b"65 + ((round + (round >> 12)) & 15)"))
PYTHON
taskset -c 8 python3 "$control_dir/performance/suite.py" --sustained --cases utf8-roundtrip-long-inplace --bolt "$BOLT_AFTER" --cc "$CC" --cflag=-ffp-contract=off --warmup 2 --runs 15 --json utf8-changing.json
```

Für den unabhängigen Bytevergleich ergibt sich der erste Besuch des Blocks `j` aus `(j * pow(43, -1, 4096)) % 4096`. Im veränderten Test ersetzt der Wert `65 + ((erster_besuch + 49151) % 16)` am Ende das erste Byte dieses Zwölf-Byte-Blocks. Die übrigen Bytes stammen aus dem ursprünglichen Block. Damit lässt sich der vollständige erwartete Text für einen Vergleich mit den Ausgaben von C und Bolt berechnen.
