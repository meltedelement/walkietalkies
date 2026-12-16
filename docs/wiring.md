# Wiring

Pin numbers are defined in `embedded/walkie/include/pins.h`. Tick each once
checked against the FireBeetle pinout.

| Part | Connection | Checked |
| --- | --- | --- |
| SEN0487 mic | A → A0 (GPIO36), VCC → 3V3, GND → GND | [ ] |
| Speaker | GPIO25 (DAC1) → amp input → speaker | [ ] |
| PTT button | GPIO27 → button → GND (internal pull-up) | [ ] |
| Status LED | On-board LED (GPIO2) | [ ] |
| Timing pins | GPIO16 (capture), GPIO17 (playback) → scope | [ ] |
| Second board | Identical wiring | [ ] |

Notes:
- Mic must be on ADC1: ADC2 is shared with the Wi-Fi driver and cannot be read while it runs. ADC1 is safe with Bluetooth or Wi-Fi.
- PTT must not be on GPIO34–39: those have no internal pull-ups.

Add photos of the wired boards here.
