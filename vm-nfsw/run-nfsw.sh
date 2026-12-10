#!/usr/bin/env bash
# Outer supervisor for NFSW: nfsw has its own internal watchdog (fork +
# heartbeat + restart), but its PDEATHSIG means the whole tree dies if the
# nfsw parent dies. This loop restarts the nfsw parent 5s after any exit.
# v1.2.1 (2026-11-28): builds ./nfsw from nfsw.c on first run if the binary is missing or will not execute (portable -O3).
# v1.2.0 (2026-11-27, fixed): on a hit, nfsw saves the key + WIF + wallet
# backup files and exits 0. This supervisor does NOT restart after a hit.
# systemd --user is unavailable in this VM (same pattern as the retired
# Node scanner's watchdog).
cd "$(dirname "$0")" || exit 1
umask 077
if [ ! -x ./nfsw ] || ! ./nfsw --selftest >/dev/null 2>&1; then
  echo "[supervisor] building nfsw from nfsw.c"
  gcc -O3 -pthread -o nfsw nfsw.c || { echo "[supervisor] build failed (need gcc)"; exit 1; }
fi
hit_found() {
  compgen -G "HIT-puzzle-*.txt" > /dev/null 2>&1
}
if hit_found; then
  echo "[supervisor] hit file already exists — puzzle solved, not starting nfsw, stopping" >> nfsw.log
  echo "[supervisor] hit file already exists — puzzle solved, not starting nfsw, stopping"
  exit 0
fi
while true; do
  echo "[supervisor] starting nfsw at $(date -Is)" >> nfsw.log
  ./nfsw targets.txt 2 10 >> nfsw.log 2>&1
  code=$?
  echo "[supervisor] nfsw exited (code $code) at $(date -Is)" >> nfsw.log
  if hit_found; then
    echo "[supervisor] HIT found — puzzle solved, key + wallet backup saved. Stopping, not restarting." >> nfsw.log
    echo "[supervisor] HIT found — puzzle solved, key + wallet backup saved. Stopping, not restarting."
    exit 0
  fi
  echo "[supervisor] restarting in 5s" >> nfsw.log
  sleep 5
done
