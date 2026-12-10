# VM NFSW v1.0.0 — Seed Mode Patch Report
Date: 2026-12-11 GMT+7 · Base: NFSW GhostBird v1.2.1 -> v1.3.0 seed mode -> acquired as VM NFSW v1.0.0 (Venomeum, 2026-12-11) · Credits preserved in source header

## Audit findings (v1.2.1)
- No seed path existed: no mnemonic, no BIP39, no PBKDF2. Random private keys in puzzle ranges, hash160 checked vs targets.txt (77 targets).
- Only "checksum" in code validated target addresses in targets.txt — no seed filter to remove.
- Baseline selftest PASS (field inverse, key=1 hash160, batch vs scalar-mul, sha256).

## Changes (v1.3.0)
- SHA-512 + HMAC-SHA512 + PBKDF2-HMAC-SHA512 implemented in-file, zero dependencies.
- BIP39 English wordlist embedded (2048 words, abandon..zoo, verified).
- New mode: ./nfsw --seed targets.txt [threads] [watchdog_sec]
  - Random 12-word candidates, NO checksum validation — checksum-invalid phrases kept and derived (Genesis Block / Movie Enigma lesson).
  - Six constructions per candidate: salt "mnemonic" and "mnemonicSatoshi Nakamoto" x rounds 2048 / 181505 / 200913.
  - Private key = seed[0:32]; hash160 vs targets; hit saves HIT-seed-<puzzle>.txt (mode 600) with mnemonic + construction + key + WIF + address, then stops.
- Existing range mode, --hash, --test-hit, watchdog, hit behavior unchanged. targets.txt and run-nfsw.sh untouched.

## Self-test (re-run and verified 2026-12-11)
field inverse: PASS
key=1 hash160 751e76e8199196d454941c45d1b3a323f1433bd6: PASS
batch vs scalar-mul: PASS
sha256(abc): PASS
sha512(abc): PASS
pbkdf2-hmac-sha512(password,salt,1): PASS
bip39 seed vector (TREZOR): PASS
bip39 wordlist (2048 words, abandon..zoo): PASS
checksum-invalid phrase derives (abandon x12): PASS
SELFTEST PASS

## Smoke tests
- Seed mode 1 thread: ~2.00 candidates/sec (all 6 constructions; 181505/200913 rounds dominate cost, ~100x the 2048-round path).
- Range mode 1 thread: ~0.60-0.61 Mkeys/sec, no regression.
- Build: gcc -O3 -pthread -Wall, no warnings.

## Limitations / future work
- Direct seed[0:32] key only — no BIP32 derivation paths (m/44'/0'/0'/0/0 etc.) in this version.
- 12-word candidates only; 24-word option not added.
- Seed mode is inherently slow with high-round constructions; scale threads to cores.
