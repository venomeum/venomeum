# VM NFSW v1.0.0 — Venomeum

NEED FOR SWEEP · NonStop VM Scanner (native C, zero dependencies).
Educational scanner for unsolved Bitcoin Puzzle ranges + seed candidates.

## Modes
- Range mode: ./nfsw targets.txt [threads] [watchdog_sec]
- Seed mode: ./nfsw --seed targets.txt [threads] [watchdog_sec]
  Random 12-word BIP39 candidates derived WITHOUT checksum validation
  (checksum-invalid phrases kept — Genesis Block / Movie Enigma lesson).
  PBKDF2-HMAC-SHA512, salts "mnemonic" / "mnemonicSatoshi Nakamoto",
  rounds 2048 / 181505 / 200913. Private key = seed[0:32].
- Self-test: ./nfsw --selftest

## Build
gcc -O3 -pthread -o nfsw nfsw.c

Venomeum (c) 2026 · https://venomeum.github.io/
Credits: multi-ai-agent · dra69on · aoxy · agnarez · 0xindy · 0xfinu · zync · claude.ai research
