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
meson setup build/meson-x86_64 --native-file build/x86_64/conan_meson_native.ini
```

Kompilacja
```bash
meson compile -C build/meson-x86_64
```

Uruchomienie
```bash
build/meson-x86_64/main
```