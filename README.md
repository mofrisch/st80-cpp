# st80-cpp

Projektgerüst für ein eigenständiges Smalltalk-System.

- `vm/` enthält das CMake-Gerüst für die C++23-VM. Die VM soll den Heap verwalten und Bytecode ausführen.
- `smalltalk/kernel/` ist für die Klassenbibliothek in Smalltalk vorgesehen.
- `smalltalk/compiler/` ist für den in Smalltalk geschriebenen Compiler vorgesehen. Er soll `CompiledMethod`-Objekte erzeugen, deren Bytecode im jeweiligen Objekt auf dem Heap liegt.
- `web/` enthält das Gerüst für die Oberfläche mit Astro und TypeScript.

## VM-Gerüst bauen

Vorausgesetzt werden CMake ab 3.20 und ein C++23-Compiler.

```sh
cmake -S vm -B build/vm
cmake --build build/vm
```

## Astro lokal starten

Die [Astro-Dokumentation](https://docs.astro.build/install-and-setup/) nennt die unterstützten Node.js-Versionen.

```sh
npm --prefix web ci
npm --prefix web run dev
```
