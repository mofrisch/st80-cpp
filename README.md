# st80-cpp

Projektgerüst für ein eigenständiges Smalltalk-System.

- `vm/` enthält das C++23-Objektmodell und den Heap. Objekte haben einen Klassenverweis und werden über heap-lokale Handles (`Oop`) referenziert.
- `smalltalk/kernel/` ist für die Klassenbibliothek in Smalltalk vorgesehen.
- `smalltalk/compiler/` ist für den in Smalltalk geschriebenen Compiler vorgesehen. Er soll `CompiledMethod`-Objekte erzeugen, deren Bytecode im jeweiligen Objekt auf dem Heap liegt.
- `web/` enthält das Gerüst für die Oberfläche mit Astro und TypeScript.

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

## Astro lokal starten

Die [Astro-Dokumentation](https://docs.astro.build/install-and-setup/) nennt die unterstützten Node.js-Versionen.

```sh
npm --prefix web ci
npm --prefix web run dev
```
