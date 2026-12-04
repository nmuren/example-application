/*
 * BLE accelerometer peripheral for Sheet 5, Task 2.1.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <errno.h>

#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/bluetooth/conn.h>
#include <zephyr/bluetooth/gatt.h>
#include <zephyr/bluetooth/hci.h>
#include <zephyr/bluetooth/uuid.h>
#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/sensor.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/sys/util.h>

#include <app/ble_sensor_gatt.h>

LOG_MODULE_REGISTER(main, CONFIG_APP_LOG_LEVEL);

#define SAMPLE_PERIOD K_SECONDS(1)

struct acceleration_sample {
	int32_t x;
	int32_t y;
	int32_t z;
};

static const struct device *const sensor = DEVICE_DT_GET(DT_ALIAS(accel0));
static const struct bt_uuid_128 sensor_service_uuid =
	BT_UUID_INIT_128(BT_UUID_SENSOR_SERVICE_VAL);
static const struct bt_uuid_128 accel_x_uuid = BT_UUID_INIT_128(BT_UUID_ACCEL_X_VAL);
static const struct bt_uuid_128 accel_y_uuid = BT_UUID_INIT_128(BT_UUID_ACCEL_Y_VAL);
static const struct bt_uuid_128 accel_z_uuid = BT_UUID_INIT_128(BT_UUID_ACCEL_Z_VAL);

static struct acceleration_sample latest_sample;
static struct bt_conn *connections[CONFIG_BT_MAX_CONN];
static K_MUTEX_DEFINE(sample_mutex);

static ssize_t read_axis(struct bt_conn *conn, const struct bt_gatt_attr *attr,
			 void *buf, uint16_t len, uint16_t offset)
{
	const int32_t *axis = attr->user_data;
	int32_t value_le;

	k_mutex_lock(&sample_mutex, K_FOREVER);
	value_le = (int32_t)sys_cpu_to_le32((uint32_t)*axis);
	k_mutex_unlock(&sample_mutex);

	return bt_gatt_attr_read(conn, attr, buf, len, offset,
				 &value_le, sizeof(value_le));
}

BT_GATT_SERVICE_DEFINE(sensor_service,
	BT_GATT_PRIMARY_SERVICE(&sensor_service_uuid),
	BT_GATT_CHARACTERISTIC(&accel_x_uuid.uuid, BT_GATT_CHRC_READ,
			       BT_GATT_PERM_READ, read_axis, NULL, &latest_sample.x),
	BT_GATT_CHARACTERISTIC(&accel_y_uuid.uuid, BT_GATT_CHRC_READ,
			       BT_GATT_PERM_READ, read_axis, NULL, &latest_sample.y),
	BT_GATT_CHARACTERISTIC(&accel_z_uuid.uuid, BT_GATT_CHRC_READ,
			       BT_GATT_PERM_READ, read_axis, NULL, &latest_sample.z));

static const struct bt_data advertising_data[] = {
	BT_DATA_BYTES(BT_DATA_FLAGS, BT_LE_AD_GENERAL | BT_LE_AD_NO_BREDR),
	BT_DATA_BYTES(BT_DATA_UUID128_ALL, BT_UUID_SENSOR_SERVICE_VAL),
};

static const struct bt_data scan_response_data[] = {
	BT_DATA(BT_DATA_NAME_COMPLETE, CONFIG_BT_DEVICE_NAME,
		sizeof(CONFIG_BT_DEVICE_NAME) - 1),
};

static int sample_sensor(void)
{
	struct acceleration_sample sample;
	struct sensor_value acceleration[3];
	int err;

	err = sensor_sample_fetch(sensor);
	if (err < 0) {
		return err;
	}

	err = sensor_channel_get(sensor, SENSOR_CHAN_ACCEL_XYZ, acceleration);
	if (err < 0) {
		return err;
	}

	sample.x = (int32_t)sensor_value_to_milli(&acceleration[0]);
	sample.y = (int32_t)sensor_value_to_milli(&acceleration[1]);
	sample.z = (int32_t)sensor_value_to_milli(&acceleration[2]);

	k_mutex_lock(&sample_mutex, K_FOREVER);
	latest_sample = sample;
	k_mutex_unlock(&sample_mutex);

	LOG_INF("Sensor x=%d, y=%d, z=%d mm/s^2", sample.x, sample.y, sample.z);
	return 0;
}

static int start_advertising(void)
{
	int err;

	err = bt_le_adv_start(BT_LE_ADV_CONN_FAST_1, advertising_data,
			      ARRAY_SIZE(advertising_data), scan_response_data,
			      ARRAY_SIZE(scan_response_data));
	if (err < 0) {
		return err;
	}

	LOG_INF("Connectable advertising started as %s", CONFIG_BT_DEVICE_NAME);
	return 0;
}

static void advertising_work_handler(struct k_work *work)
{
	int err;

	ARG_UNUSED(work);

	err = start_advertising();
	/* A full connection pool is retried when a slot is recycled. */
	if (err && err != -ENOMEM && err != -EALREADY) {
		LOG_ERR("Advertising failed to restart (%d)", err);
	}
}

static K_WORK_DEFINE(advertising_work, advertising_work_handler);

static void connected(struct bt_conn *conn, uint8_t err)
{
	if (err != 0U) {
		LOG_ERR("Connection failed (HCI status 0x%02x)", err);
		return;
	}

	connections[bt_conn_index(conn)] = bt_conn_ref(conn);
	LOG_INF("Connected (slot %u)", bt_conn_index(conn));
	k_work_submit(&advertising_work);
}

static void disconnected(struct bt_conn *conn, uint8_t reason)
{
	uint8_t slot = bt_conn_index(conn);
	struct bt_conn *owned = connections[slot];

	LOG_INF("Disconnected (slot %u, %s)", slot, bt_hci_err_to_str(reason));
	connections[slot] = NULL;
	if (owned) {
		bt_conn_unref(owned);
	}
}

static void recycled(void)
{
	/* Restart from system workqueue context, not from the Bluetooth callback. */
	k_work_submit(&advertising_work);
}

BT_CONN_CB_DEFINE(connection_callbacks) = {
	.connected = connected,
	.disconnected = disconnected,
	.recycled = recycled,
};

int main(void)
{
	int err;

	if (!device_is_ready(sensor)) {
		LOG_ERR("Sensor %s is not ready", sensor->name);
		return 0;
	}

	err = sample_sensor();
	if (err < 0) {
		LOG_ERR("Initial sensor read failed (%d)", err);
		return 0;
	}

	err = bt_enable(NULL);
	if (err < 0) {
		LOG_ERR("Bluetooth initialization failed (%d)", err);
		return 0;
	}

	err = start_advertising();
	if (err < 0) {
		LOG_ERR("Advertising failed to start (%d)", err);
		return 0;
	}

	while (1) {
		k_sleep(SAMPLE_PERIOD);

		err = sample_sensor();
		if (err < 0) {
			LOG_ERR("Sensor read failed (%d)", err);
		}
	}

	return 0;
}
