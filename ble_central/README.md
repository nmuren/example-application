# BLE central (Sheet 6, Task 2.1)

Use two BBC micro:bit V2 boards. The Sheet 5 peripheral advertises the sensor
service as `NM-GATT`. The Sheet 6 central discovers it by service UUID, polls
X/Y/Z over GATT once per second, and maps the largest absolute acceleration
component to LED matrix brightness. The central reads the three axes separately,
so a peripheral sample refresh can occur between reads.

From the repository root, build and flash the peripheral with only its board
connected over USB:

```sh
west build -b bbc_microbit_v2 ble_peripheral -d ble_peripheral/build --pristine
west flash -d ble_peripheral/build
```

Then connect the second board over USB and build and flash the central:

```sh
west build -b bbc_microbit_v2 ble_central -d ble_central/build --pristine
west flash -d ble_central/build
```

Power both boards. On the central UART, check for scanning, connection,
three discovered handles, and XYZ readings. Move or tilt the peripheral and
watch the central's LED matrix and logs. Power off the peripheral to test
disconnect recovery, then power it back on and check that readings resume.
