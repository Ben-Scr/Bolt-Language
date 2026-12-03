<p>
  <img src="assets/icon.png" width="64" alt="Funke logo">
</p>

# Bolt

Bolt is a statically typed language for native programs and embedded scripts. This tree includes the compiler sources, standard library and a Windows x64 compiler.

## Download Bolt

| Desktop SDK | Download |
| --- | --- |
| Windows · x64 | [Windows SDK](https://github.com/Ben-Scr/Bolt-Language/releases/latest/download/Bolt-Windows-x64.zip) |
| Linux · x86-64, glibc 2.38+ | [Linux SDK](https://github.com/Ben-Scr/Bolt-Language/releases/latest/download/Bolt-Linux-x64.zip) |
| macOS 13+ · Apple Silicon | [macOS SDK](https://github.com/Ben-Scr/Bolt-Language/releases/latest/download/Bolt-macOS-arm64.zip) |
| FreeBSD 14.4 · amd64 | [FreeBSD SDK](https://github.com/Ben-Scr/Bolt-Language/releases/latest/download/Bolt-FreeBSD-x64.zip) |

Extract the ZIP and run `.\setup.cmd` on Windows or `sh ./setup.sh` on Linux, macOS or FreeBSD. Open a new terminal in your projects directory and run these commands.

```sh
bolt init Hello
bolt check Hello
bolt run Hello
```

You should see `Hello from Bolt!`. [First project tutorial](docs/Getting-Started.md) · [Platform requirements and release notes](https://github.com/Ben-Scr/Bolt-Language/releases/latest) · [SHA-256 checksums](https://github.com/Ben-Scr/Bolt-Language/releases/latest/download/SHA256SUMS)

**Embedding Bolt on mobile?** Download the NDK libraries for Android or the XCFramework for iOS. Each archive includes integration instructions. [Android SDK](https://github.com/Ben-Scr/Bolt-Language/releases/latest/download/Bolt-Android.zip) · [iOS SDK](https://github.com/Ben-Scr/Bolt-Language/releases/latest/download/Bolt-iOS.zip)

## Run your first program

**Windows x64.** Open PowerShell in the directory where you keep projects. The checkout includes the compiler, runtime and native linker. These commands create your application alongside the checkout and add Bolt to the current terminal session.

```powershell
git clone --depth 1 https://github.com/Ben-Scr/Bolt-Language.git
$env:Path = (Resolve-Path .\Bolt-Language\bin).Path + ';' + $env:Path
bolt init Hello
bolt check Hello
bolt run Hello
```

The program prints `Hello from Bolt!`. Open `Hello/src/Main.bolt` to change it. [First project tutorial](docs/Getting-Started.md)

For custom install paths and removal, see [desktop SDK setup](packaging/desktop-sdk/SETUP.md).

**Building from source?** The checkout has per-user installers and a CMake build for compiler development. [Prerequisites and source setup](docs/Development.md#install-from-a-source-checkout)

**Using an IDE?** Select the same compiler you used above. Visual Studio 2022 (17.14+) and 2026 offer the **Bolt Console Application** project template. IntelliJ IDEA offers **New Project → Bolt**. In VS Code use **Bolt: Select Compiler…**. [Visual Studio installation](editors/visualstudio/README.md) · [VS Code installation](editors/vscode/README.md) · [IntelliJ installation](docs/Editors.md#intellij-idea)

[Documentation](docs/README.md) · [Language reference](docs/Language.md) · [Library API](docs/Library-API.md) · [Embedding](docs/Embedding.md) · [Repository layout](docs/Development.md#repository-layout)

## Lambdas und Closures

`Action<T...>` beschreibt einen Callback ohne Rückgabewert. Bei `Func<T..., TResult>` ist das letzte Typargument der Rückgabetyp. Beide lassen sich direkt mit Klammern aufrufen. Ein Lambda kann einen Ausdruck oder einen Anweisungsblock enthalten.

```bolt
int total = 0;
Action<int> add = amount => { total += amount; };
Func<int, int> plusTotal = x => x + total;
add(3);
Print(plusTotal(4));  // 7
```

Veränderliche lokale Variablen und Wertparameter teilen ihren Speicher mit den Closures, die sie verwenden. Eine zurückgegebene Closure hält diese Variablen am Leben. Jeder erneute Aufruf der erzeugenden Funktion erhält eigene Variablen. Ein Event-Handler lässt sich wieder abmelden, indem man die gespeicherte `Action` an `-=` übergibt. Für einen Block oder für Parameter ohne Typangabe liefert das Ziel den Delegattyp, etwa bei einer Zuweisung, einem Funktionsargument oder einer Rückgabe. Bei einem Ausdruck wie `var square = (int x) => x * x;` kann Bolt den Typ ableiten.

Greift ein Lambda in einer Instanzmethode auf `this` oder ein Instanzmitglied zu, übernimmt es eine Kopie des Empfängers. Kopien desselben Delegaten teilen diesen Zustand. Für lokale Pointer, Referenzvariablen und Arena-Besitzer meldet der Compiler einen Fehler beim Einfangen.

## Switch

```bolt
switch (state) {
    case State.Run:
    case State.Jump:
        Animate();
        break;
    default:
        StopAnimation();
}
```

Der Ausdruck hinter `switch` wird einmal ausgewertet. Ganzzahlen, Enums, Zeichen, Strings und boolesche Werte sind als Selektoren zulässig. Aufeinanderfolgende Labels teilen einen Zweig. Am Ende eines Zweigs geht es hinter dem `switch` weiter. Ein ausdrückliches `break` kann den Zweig vorzeitig verlassen. `continue` bezieht sich auf die umgebende Schleife. `default` ist optional und darf auch vor einem `case` stehen.

## Async, Reflection und JSON

Ein `async Task<int> Main(string[] args)` kann im Editor per JIT laufen und als natives Release-Programm gebaut werden. Beide Wege warten auf den Task und verwenden dessen Ergebnis als Exitcode. Das Beispiel liest und schreibt JSON über asynchrone Dateioperationen und serialisiert die Properties einer mit `[Reflect]` markierten Klasse.

```powershell
.\bin\bolt.exe run examples/Stdlib11/AsyncJson/Program.bolt --jit --require-native
.\bin\bolt.exe run examples/Stdlib11/AsyncJson/Program.bolt --release --require-native
```

## Einbettung in Funke und andere Hosts

Die Compiler-Host-Schnittstelle in `include/bolt/CompilerHost.h` unterstützt mehrere benannte Quelltexte im Speicher. Ein Host kann damit seine Bibliothek und einen eigenen Einstiegspunkt ergänzen. Fehler verweisen auf den jeweiligen Quelldateinamen und die ursprüngliche Zeile.

`bolt_compiler_run_persistent` hält den Zustand eines geladenen Moduls über mehrere Aufrufe. Funke nutzt das für die Felder seiner Skriptinstanzen. Ein neu kompiliertes Ersatzmodul beginnt mit frischem Zustand. `bolt_compiler_run` führt Module weiterhin mit frischem Zustand pro Aufruf aus. `bolt_compiler_visit_fields` liefert Felddeklarationen und Attribute an Werkzeuge, ohne den Benutzerquelltext auszuführen. Freie Funktionen, prozedurale Programme und die bisherigen Kommandozeileneinstiege bleiben verfügbar.

## Benchmarks

[Benchmarkprogramme, Messbedingungen und Ergebnisse](benchmarks/performance/README.md)
