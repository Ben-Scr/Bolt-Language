# Signierte Teilsummen und Base64-Decodierung · Runde 9

Gemessen am 6. Dezember 2026 gegen den vorherigen Stand `44361e4` auf Linux x86-64 (AMD EPYC 9V74). Bolt wurde mit dem nativen LLVM-Release-Backend übersetzt. Die C-Kontrollen wurden mit Clang 19.1.7 und GCC 14.2 mit `-O3 -DNDEBUG -ffp-contract=off` gebaut.

## Ergebnisse

| Arbeitslast | Bolt vorher (ms) | Bolt neu (ms) | Clang-C (ms) | GCC-C (ms) | Neu / vorher [95 %-KI] |
| --- | --- | --- | --- | --- | --- |
| Array, Teilsumme | 372,83 | 228,09 | 241,77 | 169,53 | 0,612 [0,586–0,677] |
| Liste, Teilsumme | 681,30 | 225,06 | 233,18 | 171,67 | 0,330 [0,314–0,352] |
| Kurze Base64-Eingaben | 99,48 | 76,37 | 18,45 | 18,64 | 0,768 [0,704–0,826] |
| Gemischte Base64-Eingaben | 68,33 | 63,46 | 43,74 | 44,92 | 0,929 [0,888–0,978] |
| Große Base64-Eingaben | 48,99 | 48,11 | 45,00 | 47,26 | 0,982 [0,951–1,033] |
| Base64, alle Ausgabebytes gelesen | 53,98 | 46,05 | 12,43 | 13,76 | 0,853 [0,826–0,928] |

Die Array-Teilsumme benötigt 38,8 % weniger Zeit als vorher, die Liste 67,0 %. Gegen Clang umfassen beide 95-%-Intervalle für das Laufzeitverhältnis den Wert 1. Gegen GCC benötigt Bolt beim Array 34,5 % und bei der Liste 31,1 % mehr Zeit.

Bei kurzen Base64-Eingaben sinkt die Zeit gegenüber der Vorversion um 23,2 %, beim gemischten Eingabesatz um 7,1 %. Bei großen Eingaben umfasst das 95-%-Intervall für neu/vorher den Wert 1. Kurze Dekodierungen benötigen weiterhin das 4,14-Fache der Clang-C-Zeit, die großen das 1,07-Fache.

Jede Tabellenzeile beruht auf 25 gemessenen, nach Profil gemischten Wiederholungen auf einem festgelegten logischen Prozessor. Die Werte sind Mediane der gesamten Prozesslaufzeit. Die Intervalle betreffen das Verhältnis der Mediane und wurden aus gepaarten Messrunden per Bootstrap berechnet. Die Summen hatten zwei Aufwärmrunden, die Base64-Tests drei. Die Tabelle enthält die Serien nach Abschluss der übrigen Tests. Die ersten parallel zur breiten Prüfung erhobenen Reihen stehen ebenfalls im JSON. Für die beiden Summen enthält es zusätzlich die Prozess-CPU-Zeit. Nach einem Neustart der Messumgebung wurden die beiden SDKs byteidentisch wiederhergestellt. Vor der Abschlussmessung wurden die Programm-Hashes, die Prüfsummen und die gemeldete CPU und Plattform erneut kontrolliert.

## Signierte Werte summieren

Die zwei neuen optionalen Benchmarks summieren Teilbereiche eines Arrays und einer materialisierten Liste. Jeder der 131.072 Durchläufe überschreibt einen der 8.192 signierten 32-Bit-Werte. Die Untergrenze wechselt zwischen 0 und 7. Bolt und beide C-Programme erweitern die Elemente mit Vorzeichen auf 64 Bit und geben dieselbe Prüfsumme `-431891764` aus. Beide C-Compiler verwenden dieselbe Quelle mit zusammenhängendem Heap-Speicher und bekannter Länge.

Der native Compiler erkennt nun auch einen variablen Startwert ohne Seiteneffekte und die eingebaute Länge einer im Schleifenrumpf gelesenen Sequenz. Der Rumpf darf nur Elemente lesen und unabhängige lokale 64-Bit-Summen erhöhen. Vor der vektorisierbaren Schleife prüft der Compiler den gesamten Indexbereich und genügend Spielraum für jede mögliche Zwischensumme. Kann er das nicht belegen, führt er die ursprüngliche Schleife mit Einzelprüfungen aus. Im nativen x86-64-Programm enthalten beide neuen Summenpfade gepackte 64-Bit-Additionen (`paddq`). Die Regressionstests prüfen negative Startwerte, Überlauf, leere Teilbereiche und bereits sichtbare Teilsummen beim Fehler in einer zweiten Quelle.

## Besitzübergabe und Base64

Der Standalone-Laufzeitpfad für das Verschieben eines Strings, Arrays oder Puffers erkennt Werte, deren Typdeskriptor die Größe eines einzelnen Zeigers angibt. Er gibt einen zuvor belegten Zielplatz frei, überträgt den Handle und leert den Quellplatz. Für ein leeres Ziel entfällt der generische Freigabeaufruf. Der Pfad bewahrt die Kopierrichtung, die regionsabhängige Kopierregel und die Meldung einer Mutation an laufende Iteratoren.

Im instrumentierten kurzen Base64-Test der Vorversion wurden pro Dekodierung fünf Array-Verschiebungen in leere Ziele gezählt (5.242.880 bei 1.048.576 Dekodierungen). Die generischen Freigaben auf bereits leere Array-Slots fielen im selben Lauf von 6.291.473 auf 1.048.593. Die Freigaben belegter Array-Slots blieben bei 1.048.591. Die Zeitmessungen verwenden uninstrumentierte Programme. Bei kurzen, gemischten und großen Eingaben lesen die Verbraucher Länge und drei Ausgabepositionen. Beide C-Kontrollen verwenden denselben Zwei-Block-SSSE3-Algorithmus und reservieren für jede Dekodierung eigenen Ergebnisspeicher und geben ihn nach der Verwendung frei. Bolts Decoder unterstützt auch seinen allgemeinen Leerraum- und Fehlerpfad.

Die zusätzliche Verbrauchsprobe verwendet 16 unabhängig erzeugte binäre Ausgaben von 1 bis 47 Bytes, darunter eingebettete Nullbytes. Sie dekodiert 524.288-mal im Standard- und URL-Alphabet und summiert jedes Ausgabebyte mit seinem Positionsgewicht. Python berechnet das Soll vorab aus den Binärdaten. Bolt- und C-Quellen dieser Probe liegen im JSON.

## Tests und reguläre Aufgaben

475 Frontendtests, 1.024 native Tests und elf CLI-Verhaltenstests bestanden. 18.034 Decoder-Ergebnisse einschließlich Fehlermeldungen waren bytegleich zur Vorversion. Bei 4.160 gültigen Fällen stimmte der Inhalt zudem mit Python überein. Ein unabhängiges Python-Modell verglich 11.760 signierte Teilsummen für Array, Buffer und Liste mit beiden SDKs, jeweils einschließlich beider Zwischenstände und Fehlerkategorie. Es bestätigte 7.146 normale Abschlüsse, 3.330 Indexfehler und 1.284 Überläufe. Die gezielten Besitztests prüfen auch Destruktorreihenfolge, unabhängige Kopien, Speicherregionen und Iteratorinvalidierung. Ein byteweises Vergleichsprogramm prüfte pro SDK 7.872 Konstellationen mit überlappenden Slots, identischen Adressen und unterschiedlichen Deskriptorgrößen.

Auf dem unveränderten Satz von 48 regulären Aufgaben lag der neue Bolt-Median in 35 Fällen bei oder unter Clang-C, gegenüber 36 im selben Lauf mit der Vorversion. Das geometrische Mittel neu/vorher betrug 1,053. Die regulären Aufgaben hatten zwei Aufwärmrunden und elf Messrunden pro Profil. Besonders kurze Einzelaufgaben erlauben nur eine grobe Einordnung.

Bei den 24 Aufgaben mit mindestens 10 ms Laufzeit in der Vorversion betrug das geometrische Mittel neu/vorher 0,981.

Für Programme mit geändertem ELF-Hash, mindestens 10 ms vorheriger Laufzeit und mehr als 15 % höherem Median wurde der Vergleich mit drei Aufwärmrunden und 25 Messrunden wiederholt.

Kein Fall erfüllte diese drei Kriterien.

Sieben auffällige kurze Aufgaben beziehungsweise Fälle, die über den Clang-Median wechselten, wurden zusätzlich mit Clang und beiden Bolt-SDKs am identischen Quellpfad gebaut. Die Nachmessung verwendete 25 zufällig verschachtelte Blöcke. Jeder Block mittelt acht frische Prozessstarts pro Profil, bei der längeren Aufgabe `struct-values` einen. Prozess-CPU-Zeit zählt die vom Prozess verbrauchte Rechenzeit, die verstrichene Zeit enthält auch Wartezeit.

| Aufgabe | Erste Serie neu / vorher | Nachmessung Laufzeit [95 %-KI] | Nachmessung Prozess-CPU [95 %-KI] |
| --- | --- | --- | --- |
| list-fill-clear | 1,877 | 1,078 [0,931–1,171] | 1,017 [0,944–1,062] |
| buffer-record-add | 2,254 | 1,009 [0,898–1,119] | 1,008 [0,974–1,029] |
| text-encoding | 1,652 | 0,931 [0,788–1,067] | 0,985 [0,880–1,037] |
| string-append | 1,378 | 0,999 [0,921–1,107] | 1,027 [0,951–1,134] |
| buffer-truncate | 1,278 | 1,003 [0,935–1,059] | 1,011 [0,981–1,030] |
| base64-decode | 1,383 | 0,987 [0,937–1,024] | 0,943 [0,892–1,003] |
| struct-values | 1,023 | 0,988 [0,979–1,019] | 0,996 [0,983–1,023] |

Für alle sieben Aufgaben umfassten sowohl das Intervall für die verstrichene Zeit als auch das für die Prozess-CPU-Zeit den Wert 1. Der größte ursprüngliche Ausschlag bei `buffer-record-add` war in den Blockmessungen praktisch verschwunden. Die erste dieser sieben Kontrollen lief vor dem Neustart, die übrigen sechs danach. Jede einzelne Kontrolle verglich alle drei Profile in derselben Umgebung.

## Reproduktion

Die Befehle laufen vom Repository-Stamm. `OLD_BOLT` und `NEW_BOLT` verweisen auf die ausführbaren Dateien vollständiger SDKs. Die C-Quelle für die Base64-Vergleiche und die zusätzlichen Verbraucherprogramme stehen zusammen mit Eingabegrößen, Hashes, Versionen, Reihenfolgen und Rohzeiten im [JSON-Bericht](native-c-linux-x64-2026-12-06-round9.json).

```sh
for cc in clang-19 gcc; do
  python3 benchmarks/performance/suite.py --cases signed-array-sum-long signed-list-sum-long --before "$OLD_BOLT" --bolt "$NEW_BOLT" --cc "$cc" --cflag=-ffp-contract=off --warmup 2 --runs 25
done
jq -r '.ssse3_c_source' benchmarks/results/native-c-linux-x64-2026-12-06-round9.json > /tmp/bolt-r9-base64.c
taskset -c 2 python3 benchmarks/results/native-c-linux-x64-round8-base64.py "$OLD_BOLT" "$NEW_BOLT" clang-19 gcc --c-source /tmp/bolt-r9-base64.c
```
