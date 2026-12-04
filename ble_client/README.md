# Python BLE client (Sheet 6, Task 2.2)

Power the micro:bit running the Sheet 5 peripheral firmware (`NM-GATT`).
Run these commands from the repository root:

```sh
python3 -m venv ble_client/.venv
ble_client/.venv/bin/python -m pip install -r ble_client/requirements.txt
ble_client/.venv/bin/python ble_client/read_acceleration.py
```

On macOS, allow Bluetooth access if prompted. The script scans for the
custom service UUID, connects, and reads X/Y/Z about once per second.
Tilt the micro:bit to see the readings change. Press Ctrl+C to disconnect.

Add `--chart` for a live X/Y/Z plot of the last 10 minutes:

```sh
ble_client/.venv/bin/python ble_client/read_acceleration.py --chart
```

Use `--chart-minutes 0` with `--chart` to keep every reading for the session,
or pass a positive number of minutes to change the rolling window.

If you already set up the client, rerun the requirements install to add
Matplotlib. Closing the chart window disconnects the client.

The laptop uses one connection slot on the peripheral. With the updated
three-slot firmware, the phone and central micro:bit can stay connected
while the laptop reads the sensor.
