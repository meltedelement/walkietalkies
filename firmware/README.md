# Prebuilt firmware

The build-machine owner builds every target and commits the merged images here,
one per target, so anyone can flash without a toolchain:

| File | Built from |
| --- | --- |
| `walkie_a.bin` | `embedded/walkie`, env `firebeetle32` (board A) |
| `walkie_b.bin` | `embedded/walkie`, env `firebeetle32_b` (board B) |
| `tone_test.bin` | `embedded/tests/tone_test` |
| `loopback_test.bin` | `embedded/tests/loopback_test` |
| `ble_ping_a.bin` | `embedded/tests/ble_ping`, env `firebeetle32` (board A) |
| `ble_ping_b.bin` | `embedded/tests/ble_ping`, env `firebeetle32_b` (board B) |

Flash with `sh flash.sh <name>` from the repo root (merged image at `0x0`).
Commit message should say which git commit the binaries were built from.
