# Implementacja algorytmu wzajemnego wykluczania procesów w topologii pierścienia

![Pseudokod i założenia](docs/ring-token-mutex.png)

## Założenia:

kanały: zawodne, 1-kierunkowe, topologia pierścienia, bez FIFO, komunikacja asynchroniczna

procesy: nie ulegają awariom, dowolna (nieznana, ale stała) liczba procesów

## Kompilacja

Instalacja Meson i Ninja
```bash
nix develop
```

Konfiguracja środowiska budowania
```bash
meson setup builddir
```

Kompilacja
```bash
meson compile -C builddir
```

Uruchomienie
```bash
builddir/main <listen_port> <next_host_name_or_ipv4> <next_host_port> [--init]
```