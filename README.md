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

Testy
```bash
nix build .#docker
docker load < result
docker compose up -d

alias pumba="docker run --rm -v /var/run/docker.sock:/var/run/docker.sock ghcr.io/alexei-led/pumba:latest@sha256:11ed15538c7ec688628e2f53917d949e8c16418c146742731c3030ef276b6057"

# Random packet loss
pumba netem \
    --duration 30s \
    loss --percent 30 \
    "re2:^node"

# Burst packet loss
pumba netem \
  --duration 5s \
  loss-gemodel "re2:^node"

# Latency and jitter
pumba netem \
  --duration 10s \
  delay --time 200 --jitter 100 "re2:^node"

# latency and packet loss
pumba netem --duration 60s combine --delay --delay-time 100 --loss --loss-percent 20 -- "re2:^node"
```