# st80-cpp

Projektgerüst für ein eigenständiges Smalltalk-System.

- `vm/` enthält das C++23-Objektmodell und den Heap. Objekte haben einen Klassenverweis und werden über heap-lokale Handles (`Oop`) referenziert.
- `smalltalk/kernel/` ist für die Klassenbibliothek in Smalltalk vorgesehen.
- `smalltalk/compiler/` ist für den in Smalltalk geschriebenen Compiler vorgesehen. Er soll `CompiledMethod`-Objekte erzeugen, deren Bytecode im jeweiligen Objekt auf dem Heap liegt.
- `web/` enthält den grafischen Smalltalk-Workspace und Class Browser mit Astro und TypeScript.

## Heap

Instanzen speichern ihre Referenzfelder direkt hinter dem Objektkopf. Ein
`CompiledMethod` belegt einen zusammenhängenden Heap-Block mit Objektkopf,
Literalen und den direkt anschließenden Bytecodes. Die Objektblöcke bleiben
bis zur Zerstörung des Heaps gültig. Leere Handles dienen beim Bootstrap
als Platzhalter.

## VM bauen und testen

Vorausgesetzt werden CMake ab 3.20 und ein C++23-Compiler.

```sh
cmake -S vm -B build/vm
cmake --build build/vm
ctest --test-dir build/vm --output-on-failure
```

## Smalltalk-Workspace starten

Die [Astro-Dokumentation](https://docs.astro.build/install-and-setup/) nennt die unterstützten Node.js-Versionen.

```sh
cmake -S vm -B build/vm
cmake --build build/vm
npm --prefix web ci
npm --prefix web run dev
```

Öffne [den Workspace](http://127.0.0.1:4321/). **Evaluate** oder **Ctrl/⌘ + Enter**
führt die Auswahl aus. Ohne Auswahl wird der gesamte Editorinhalt ausgewertet.
Ergebnisse und Fehler erscheinen unter **Results**. Der Workspace behält
Definitionen während der Sitzung im Speicher.
Nach 30 Minuten ohne Auswertung oder einem Serverneustart beginnt die nächste
Auswertung mit einem frischen Heap.

Im **Class Browser** führen vier Listen von der Kategorie über Klasse und
Protokoll zur Methode. Die Kategorien folgen der Klassenhierarchie, die
Protokolle ergeben sich aus den Selektoren. Unter der Klassenliste wechselst du
zwischen Instanz- und Klassenseite. Änderungen am Quelltext lassen sich direkt
kompilieren und gelten bis zum Ende der VM-Sitzung auch im Workspace desselben
Tabs.

Der lokale Astro-Server startet dafür `build/vm/st80`. Wenn die VM in einem
anderen Ordner gebaut wurde, gib ihren Pfad über `ST80_VM` an.

```sh
node --test web/test/*.test.mjs
```
