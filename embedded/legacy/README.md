# Legacy firmware

The Arduino firmware that already works, kept as the fallback demo
(board-to-laptop audio over BLE). Copy the existing project folders in here
unchanged:

- `stream/` – live mic streaming over BLE (`stream.cpp`), used with `host/tools/listen.py`
- `record/` – record to WAV over USB, used with `host/tools/record.py` and `audio_tui.py`
