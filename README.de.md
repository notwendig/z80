# Z80

[English](README.md) · [Leistung (EN)](PERFORMANCE.md)

C++20-Bibliothek zur Emulation der Zilog-Z80-CPU. Das Projekt bietet statische und dynamische Bibliotheken, installierbare CMake-Paketdaten und einen optimierten Ausführungspfad.

## Bauen und verwenden

Benötigt werden CMake ab 3.21 und ein C++20-Compiler. Die [englische Anleitung](README.md) enthält Befehle für Debug- und Release-Bau, Tests, Installation und `find_package`. Für ausführliche Befehls- und Zeitprüfungen dient das Begleitprojekt [z80test](https://github.com/notwendig/z80test).

## Nachweis und Grenzen

CI und CodeQL sind eingerichtet; deren aktueller Status ist auf GitHub zu prüfen. Emulation und Timingtests ersetzen keinen Nachweis für jede physische Z80-Variante. Lizenz und Meldung von Schwachstellen: [LICENSE](LICENSE), [SECURITY.md](SECURITY.md).
