/*
 * Shared BLE sensor GATT UUIDs for Sheet 5.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef APP_BLE_SENSOR_GATT_H_
#define APP_BLE_SENSOR_GATT_H_

#include <zephyr/bluetooth/uuid.h>

#define BT_UUID_SENSOR_SERVICE_VAL \
	BT_UUID_128_ENCODE(0x35350000, 0x7d34, 0x4c9f, 0xa2b1, 0x6e8f4c120001)
#define BT_UUID_ACCEL_X_VAL \
	BT_UUID_128_ENCODE(0x35350000, 0x7d34, 0x4c9f, 0xa2b1, 0x6e8f4c120002)
#define BT_UUID_ACCEL_Y_VAL \
	BT_UUID_128_ENCODE(0x35350000, 0x7d34, 0x4c9f, 0xa2b1, 0x6e8f4c120003)
#define BT_UUID_ACCEL_Z_VAL \
	BT_UUID_128_ENCODE(0x35350000, 0x7d34, 0x4c9f, 0xa2b1, 0x6e8f4c120004)

/* Each axis value is a signed little-endian int32_t in mm/s^2. */

#endif /* APP_BLE_SENSOR_GATT_H_ */
