# Prebuilt firmware

The build-machine owner builds every target and commits the merged images here,
one per target, so anyone can flash without a toolchain:

| File | Built from |
| --- | --- |
| `walkie.bin` | `embedded/walkie` |
| `tone_test.bin` | `embedded/tests/tone_test` |
| `loopback_test.bin` | `embedded/tests/loopback_test` |
| `espnow_ping.bin` | `embedded/tests/espnow_ping` |

Flash with `sh flash.sh <name>` from the repo root (merged image at `0x0`).
Commit message should say which git commit the binaries were built from.
