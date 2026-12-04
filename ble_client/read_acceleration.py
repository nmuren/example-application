"""Read acceleration from the Sheet 5 micro:bit peripheral."""

import argparse
import asyncio

from bleak import BleakClient, BleakScanner
from bleak.exc import BleakError

# These match include/app/ble_sensor_gatt.h.
UUID_PREFIX = "35353535-3535-3535-3535-35353535"
SERVICE_UUID = UUID_PREFIX + "0001"
AXIS_UUIDS = tuple(UUID_PREFIX + suffix for suffix in ("0002", "0003", "0004"))


async def main(show_chart=False, chart_minutes=10):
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
        chart = None
        if show_chart:
            from live_chart import LiveChart

            chart = LiveChart(window_minutes=chart_minutes)

        try:
            while client.is_connected and (chart is None or chart.is_open):
                values = []
                for uuid in AXIS_UUIDS:
                    data = await client.read_gatt_char(uuid)
                    if len(data) != 4:
                        raise ValueError(f"{uuid} returned {len(data)} bytes, expected 4")
                    values.append(int.from_bytes(data, "little", signed=True))

                x, y, z = values
                print(f"x={x}, y={y}, z={z} mm/s²", flush=True)
                if chart is None:
                    await asyncio.sleep(1)
                else:
                    chart.update(x, y, z)
                    # Keep the window responsive between BLE samples.
                    loop = asyncio.get_running_loop()
                    next_read = loop.time() + 1
                    while chart.is_open and client.is_connected and loop.time() < next_read:
                        chart.process_events()
                        await asyncio.sleep(0.05)
        finally:
            if chart is not None:
                chart.close()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--chart", action="store_true", help="show a live X/Y/Z chart")
    parser.add_argument(
        "--chart-minutes", type=int, default=10,
        help="rolling chart window in minutes (default 10, 0 keeps all readings)",
    )
    args = parser.parse_args()
    if args.chart_minutes < 0:
        parser.error("--chart-minutes must be zero or a positive integer")
    try:
        asyncio.run(main(args.chart, args.chart_minutes))
    except KeyboardInterrupt:
        pass
    except (BleakError, TimeoutError, ValueError) as exc:
        raise SystemExit(f"BLE client failed: {exc}") from None
