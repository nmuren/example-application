"""Read acceleration from the Sheet 5 micro:bit peripheral."""

import asyncio

from bleak import BleakClient, BleakScanner
from bleak.exc import BleakError

# These match include/app/ble_sensor_gatt.h.
UUID_PREFIX = "35353535-3535-3535-3535-35353535"
SERVICE_UUID = UUID_PREFIX + "0001"
AXIS_UUIDS = tuple(UUID_PREFIX + suffix for suffix in ("0002", "0003", "0004"))


async def main():
    print("Scanning for NM-GATT...", flush=True)
    device = await BleakScanner.find_device_by_filter(
        lambda _, ad: SERVICE_UUID in ad.service_uuids,
        service_uuids=[SERVICE_UUID],
        timeout=10.0,
    )
    if device is None:
        raise SystemExit("Sensor service not found. Check that NM-GATT is advertising.")

    async with BleakClient(device) as client:
        print(f"Connected to {device.name or device.address}", flush=True)
        while client.is_connected:
            values = []
            for uuid in AXIS_UUIDS:
                data = await client.read_gatt_char(uuid)
                if len(data) != 4:
                    raise ValueError(f"{uuid} returned {len(data)} bytes, expected 4")
                values.append(int.from_bytes(data, "little", signed=True))

            x, y, z = values
            print(f"x={x}, y={y}, z={z} mm/s²", flush=True)
            await asyncio.sleep(1)


if __name__ == "__main__":
    try:
        asyncio.run(main())
    except KeyboardInterrupt:
        pass
    except (BleakError, TimeoutError, ValueError) as exc:
        raise SystemExit(f"BLE client failed: {exc}") from None
