/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <string.h>

#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/bluetooth/conn.h>
#include <zephyr/bluetooth/gatt.h>
#include <zephyr/bluetooth/hci.h>
#include <zephyr/device.h>
#include <zephyr/drivers/display.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/byteorder.h>

#include <app/ble_sensor_gatt.h>

LOG_MODULE_REGISTER(main, CONFIG_APP_LOG_LEVEL);

#define POLL_PERIOD K_SECONDS(1)

static const uint8_t advertised_uuid[] = { BT_UUID_SENSOR_SERVICE_VAL };
static const struct bt_uuid_128 service_uuid = BT_UUID_INIT_128(BT_UUID_SENSOR_SERVICE_VAL);
static const struct bt_uuid_128 axis_uuids[] = {
	BT_UUID_INIT_128(BT_UUID_ACCEL_X_VAL),
	BT_UUID_INIT_128(BT_UUID_ACCEL_Y_VAL),
	BT_UUID_INIT_128(BT_UUID_ACCEL_Z_VAL),
};

static const struct device *const display = DEVICE_DT_GET(DT_CHOSEN(zephyr_display));
static bool display_available;
static struct bt_conn *peer;
static struct k_spinlock peer_lock;
static struct bt_gatt_discover_params service_discovery;
static struct bt_gatt_discover_params axis_discovery;
static struct bt_gatt_read_params read_params;
static uint16_t axis_handles[ARRAY_SIZE(axis_uuids)];
static int32_t axes[ARRAY_SIZE(axis_uuids)];
static size_t axis;

enum poll_state {
	POLL_OFF,
	POLL_IDLE,
	POLL_NEXT_AXIS,
	POLL_PENDING,
	POLL_COMPLETE,
};

static atomic_t polling;

static int display_init(void)
{
	static const uint8_t pixels[] = { 0x1f, 0x1f, 0x1f, 0x1f, 0x1f };
	static const struct display_buffer_descriptor desc = {
		.buf_size = sizeof(pixels),
		.width = 5,
		.height = 5,
		.pitch = 8,
	};
	int err;

	if (!device_is_ready(display)) {
		return -ENODEV;
	}

	err = display_set_pixel_format(display, PIXEL_FORMAT_MONO01);
	if (err) {
		return err;
	}

	err = display_blanking_on(display);
	if (err) {
		return err;
	}

	return display_write(display, 0, 0, &desc, pixels);
}

static void report_axes(void)
{
	int64_t largest = 0;
	uint8_t brightness;

	for (size_t i = 0; i < ARRAY_SIZE(axes); i++) {
		int64_t value = axes[i];

		largest = MAX(largest, value < 0 ? -value : value);
	}

	/* Match the Sheet 4 observer: brightness 16–255, reaching full at about 2 g. */
	brightness = 16 + MIN(largest, 20000) * (255 - 16) / 20000;
	LOG_INF("Acceleration x=%d, y=%d, z=%d mm/s^2, LED=%u",
		axes[0], axes[1], axes[2], brightness);

	if (display_available) {
		int err = display_set_brightness(display, brightness);

		if (err) {
			LOG_ERR("LED brightness update failed (%d)", err);
		} else {
			err = display_blanking_off(display);
			if (err) {
				LOG_ERR("Could not unblank LED matrix (%d)", err);
			}
		}
	}
}

static void poll_handler(struct k_work *work);
static K_WORK_DEFINE(poll_work, poll_handler);

static uint8_t axis_read(struct bt_conn *conn, uint8_t err,
			 struct bt_gatt_read_params *params, const void *data, uint16_t len)
{
	ARG_UNUSED(conn);
	ARG_UNUSED(params);

	if (err || !data || len != sizeof(int32_t)) {
		LOG_WRN("Axis read failed (ATT status 0x%02x, length %u)", err, len);
		atomic_cas(&polling, POLL_PENDING, POLL_IDLE);
		return BT_GATT_ITER_STOP;
	}

	axes[axis++] = (int32_t)sys_get_le32(data);
	if (atomic_cas(&polling, POLL_PENDING,
		       axis == ARRAY_SIZE(axes) ? POLL_COMPLETE : POLL_NEXT_AXIS)) {
		k_work_submit(&poll_work);
	}

	return BT_GATT_ITER_STOP;
}

static void poll_handler(struct k_work *work)
{
	struct bt_conn *conn = NULL;
	k_spinlock_key_t key;
	atomic_val_t state;
	int err;

	ARG_UNUSED(work);

	key = k_spin_lock(&peer_lock);
	if (peer) {
		conn = bt_conn_ref(peer);
	}
	k_spin_unlock(&peer_lock, key);

	if (!conn) {
		if (display_available) {
			err = display_blanking_on(display);
			if (err) {
				LOG_ERR("Could not blank LED matrix (%d)", err);
			}
		}
		return;
	}

	state = atomic_get(&polling);
	if (state == POLL_COMPLETE) {
		report_axes();
		atomic_cas(&polling, POLL_COMPLETE, POLL_IDLE);
	} else if ((state == POLL_IDLE || state == POLL_NEXT_AXIS) &&
		   atomic_cas(&polling, state, POLL_PENDING)) {
		if (state == POLL_IDLE) {
			axis = 0;
		}

		read_params = (struct bt_gatt_read_params) {
			.func = axis_read,
			.handle_count = 1,
			.single.handle = axis_handles[axis],
		};
		err = bt_gatt_read(conn, &read_params);
		if (err) {
			LOG_WRN("Could not start axis read (%d)", err);
			atomic_cas(&polling, POLL_PENDING, POLL_IDLE);
		}
	}
	bt_conn_unref(conn);
}

static void poll_expired(struct k_timer *timer)
{
	ARG_UNUSED(timer);

	if (atomic_get(&polling) == POLL_IDLE) {
		k_work_submit(&poll_work);
	}
}

static K_TIMER_DEFINE(poll_timer, poll_expired, NULL);

static void discovery_failed(struct bt_conn *conn)
{
	int err = bt_conn_disconnect(conn, BT_HCI_ERR_REMOTE_USER_TERM_CONN);

	if (err && err != -ENOTCONN) {
		LOG_ERR("Disconnect after discovery failure failed (%d)", err);
	}
}

static uint8_t discover_axes(struct bt_conn *conn, const struct bt_gatt_attr *attr,
			     struct bt_gatt_discover_params *params)
{
	ARG_UNUSED(params);

	if (attr) {
		const struct bt_gatt_chrc *chrc = attr->user_data;

		for (size_t i = 0; i < ARRAY_SIZE(axis_uuids); i++) {
			if ((chrc->properties & BT_GATT_CHRC_READ) &&
			    bt_uuid_cmp(chrc->uuid, &axis_uuids[i].uuid) == 0) {
				axis_handles[i] = chrc->value_handle;
			}
		}
		return BT_GATT_ITER_CONTINUE;
	}

	for (size_t i = 0; i < ARRAY_SIZE(axis_handles); i++) {
		if (!axis_handles[i]) {
			LOG_WRN("Missing readable axis characteristic %u", (unsigned int)i);
			discovery_failed(conn);
			return BT_GATT_ITER_STOP;
		}
	}

	LOG_INF("Discovered X/Y/Z handles 0x%04x, 0x%04x, 0x%04x",
		axis_handles[0], axis_handles[1], axis_handles[2]);
	atomic_set(&polling, POLL_IDLE);
	k_timer_start(&poll_timer, K_MSEC(1), POLL_PERIOD);
	return BT_GATT_ITER_STOP;
}

static uint8_t discover_service(struct bt_conn *conn, const struct bt_gatt_attr *attr,
				struct bt_gatt_discover_params *params)
{
	const struct bt_gatt_service_val *service;
	int err;

	ARG_UNUSED(params);

	if (!attr) {
		LOG_WRN("Sensor service not found");
		discovery_failed(conn);
		return BT_GATT_ITER_STOP;
	}

	service = attr->user_data;
	if (service->end_handle <= attr->handle) {
		discovery_failed(conn);
		return BT_GATT_ITER_STOP;
	}

	axis_discovery = (struct bt_gatt_discover_params) {
		.func = discover_axes,
		.start_handle = attr->handle + 1,
		.end_handle = service->end_handle,
		.type = BT_GATT_DISCOVER_CHARACTERISTIC,
	};
	err = bt_gatt_discover(conn, &axis_discovery);
	if (err) {
		LOG_WRN("Characteristic discovery failed to start (%d)", err);
		discovery_failed(conn);
	}
	return BT_GATT_ITER_STOP;
}

static void scan_handler(struct k_work *work);
static K_WORK_DELAYABLE_DEFINE(scan_work, scan_handler);

static bool match_service(struct bt_data *data, void *user_data)
{
	bool *matched = user_data;

	if (data->type == BT_DATA_UUID128_ALL || data->type == BT_DATA_UUID128_SOME) {
		for (size_t i = 0; i + sizeof(advertised_uuid) <= data->data_len;
		     i += sizeof(advertised_uuid)) {
			if (memcmp(data->data + i, advertised_uuid, sizeof(advertised_uuid)) == 0) {
				*matched = true;
				return false;
			}
		}
	}
	return true;
}

static void device_found(const bt_addr_le_t *addr, int8_t rssi, uint8_t type,
			 struct net_buf_simple *ad)
{
	struct bt_conn *conn;
	bool matched = false;
	int err;

	ARG_UNUSED(rssi);

	if (type != BT_GAP_ADV_TYPE_ADV_IND) {
		return;
	}

	bt_data_parse(ad, match_service, &matched);
	if (!matched || bt_le_scan_stop()) {
		return;
	}

	err = bt_conn_le_create(addr, BT_CONN_LE_CREATE_CONN, BT_LE_CONN_PARAM_DEFAULT, &conn);
	if (err) {
		LOG_WRN("Connection could not start (%d)", err);
		k_work_reschedule(&scan_work, K_SECONDS(1));
		return;
	}

	/* The connected callback takes its own reference on success. */
	bt_conn_unref(conn);
}

static void scan_handler(struct k_work *work)
{
	int err;

	ARG_UNUSED(work);

	err = bt_le_scan_start(BT_LE_SCAN_PASSIVE, device_found);
	if (!err) {
		LOG_INF("Scanning for sensor service");
	} else if (err != -EALREADY) {
		LOG_WRN("Scanning failed (%d)", err);
		k_work_reschedule(&scan_work, K_SECONDS(1));
	}
}

static void connected(struct bt_conn *conn, uint8_t err)
{
	k_spinlock_key_t key;
	int ret;

	if (err) {
		LOG_WRN("Connection failed (HCI status 0x%02x)", err);
		return;
	}

	key = k_spin_lock(&peer_lock);
	peer = bt_conn_ref(conn);
	k_spin_unlock(&peer_lock, key);
	memset(axis_handles, 0, sizeof(axis_handles));

	LOG_INF("Connected, discovering sensor service");
	service_discovery = (struct bt_gatt_discover_params) {
		.uuid = &service_uuid.uuid,
		.func = discover_service,
		.start_handle = BT_ATT_FIRST_ATTRIBUTE_HANDLE,
		.end_handle = BT_ATT_LAST_ATTRIBUTE_HANDLE,
		.type = BT_GATT_DISCOVER_PRIMARY,
	};

	ret = bt_gatt_discover(conn, &service_discovery);
	if (ret) {
		LOG_WRN("Service discovery failed to start (%d)", ret);
		discovery_failed(conn);
	}
}

static void disconnected(struct bt_conn *conn, uint8_t reason)
{
	k_spinlock_key_t key;
	struct bt_conn *old_peer;

	ARG_UNUSED(conn);

	atomic_set(&polling, POLL_OFF);
	k_timer_stop(&poll_timer);
	key = k_spin_lock(&peer_lock);
	old_peer = peer;
	peer = NULL;
	k_spin_unlock(&peer_lock, key);
	k_work_submit(&poll_work);
	if (old_peer) {
		bt_conn_unref(old_peer);
	}

	LOG_INF("Disconnected (%s)", bt_hci_err_to_str(reason));
}

static void recycled(void)
{
	k_work_reschedule(&scan_work, K_NO_WAIT);
}

BT_CONN_CB_DEFINE(connection_callbacks) = {
	.connected = connected,
	.disconnected = disconnected,
	.recycled = recycled,
};

int main(void)
{
	int err = display_init();

	display_available = err == 0;
	if (err) {
		LOG_WRN("LED matrix initialization failed (%d)", err);
	}

	err = bt_enable(NULL);
	if (err) {
		LOG_ERR("Bluetooth initialization failed (%d)", err);
		return err;
	}

	k_work_schedule(&scan_work, K_NO_WAIT);
	return 0;
}
