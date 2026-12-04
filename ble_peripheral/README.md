# BLE peripheral with GATT (Sheet 5, Task 2.1)

This application turns the BBC micro:bit V2 into a connectable BLE peripheral.
It exposes a custom sensor service with three read-only accelerometer
characteristics. The current sample is refreshed once per second.

## GATT layout

| Attribute | UUID suffix | Encoding |
| --- | --- | --- |
| Sensor service | `0001` | Custom 128-bit primary service |
| Acceleration X | `0002` | Signed 32-bit little-endian, mm/s² |
| Acceleration Y | `0003` | Signed 32-bit little-endian, mm/s² |
| Acceleration Z | `0004` | Signed 32-bit little-endian, mm/s² |

All UUIDs use the base `35353535-3535-3535-3535-35353535xxxx`.

## Build and flash

Run from the `example-application` directory:

```sh
west build -b bbc_microbit_v2 ble_peripheral \
  -d ble_peripheral/build --pristine
west flash -d ble_peripheral/build
```

Always pass `-d ble_peripheral/build` when flashing so `west` does not use a
build directory from an earlier exercise.

## Verify with a phone

`NM-GATT` supports up to three simultaneous BLE clients, such as a central
micro:bit, a phone, and a laptop. Connect them one at a time and leave each
connection open to test concurrent reads. When all three slots are occupied,
disconnect a client to make the peripheral discoverable again.

1. Open a BLE scanner such as nRF Connect for Mobile.
2. Scan for and connect to `NM-GATT`.
3. Open service `35353535-3535-3535-3535-353535350001`.
4. Read characteristics ending in `0002`, `0003`, and `0004`.
5. Interpret each four-byte value as a signed little-endian integer in mm/s².
6. Disconnect, confirm `NM-GATT` appears again, and reconnect.

For example, bytes `DB 25 00 00` represent `9691 mm/s²`. A negative value uses
two's-complement representation.

This task uses the physical accelerometer. It does not use the Sheet 4
manufacturer-data packet or require the Sheet 4 observer application.
