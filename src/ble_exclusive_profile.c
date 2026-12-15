/*
 * Disconnect the hosts of the other BLE profiles once the active profile's host is connected.
 *
 * ZMK keeps connections to hosts of non-active profiles after a profile switch. Disconnecting
 * them right after BT_SEL does not stick: the keyboard is still advertising until the selected
 * host connects, so the previous host reconnects. Advertising stops once the active profile is
 * connected, so that is the point where the other hosts are disconnected.
 */

#include <zephyr/kernel.h>
#include <zephyr/bluetooth/addr.h>
#include <zephyr/bluetooth/conn.h>
#include <zephyr/logging/log.h>

#include <zmk/ble.h>
#include <zmk/event_manager.h>
#include <zmk/events/ble_active_profile_changed.h>

LOG_MODULE_DECLARE(zmk, CONFIG_ZMK_LOG_LEVEL);

static void disconnect_inactive_profiles(struct k_work *work) {
    if (!zmk_ble_active_profile_is_connected()) {
        return;
    }

    int active = zmk_ble_active_profile_index();
    const bt_addr_le_t *active_addr = zmk_ble_active_profile_addr();

    for (int i = 0; i < ZMK_BLE_PROFILE_COUNT; i++) {
        if (i == active || !zmk_ble_profile_is_connected(i)) {
            continue;
        }
        // The same host bonded on another profile shares the active connection.
        if (bt_addr_le_cmp(zmk_ble_profile_address(i), active_addr) == 0) {
            continue;
        }
        int err = zmk_ble_prof_disconnect(i);
        LOG_INF("Disconnected inactive profile %d (err %d)", i, err);
    }
}

static K_WORK_DELAYABLE_DEFINE(disconnect_work, disconnect_inactive_profiles);

static int ble_exclusive_profile_listener(const zmk_event_t *eh) {
    if (zmk_ble_active_profile_is_connected()) {
        k_work_reschedule(&disconnect_work, K_MSEC(CONFIG_ZMK_BLE_EXCLUSIVE_PROFILE_DELAY_MS));
    } else {
        k_work_cancel_delayable(&disconnect_work);
    }
    return ZMK_EV_EVENT_BUBBLE;
}

ZMK_LISTENER(ble_exclusive_profile, ble_exclusive_profile_listener);
ZMK_SUBSCRIPTION(ble_exclusive_profile, zmk_ble_active_profile_changed);

// A host of another profile can still connect while the active one is connected (e.g. with
// directed advertising enabled). The work re-checks the state, so just schedule it.
static void connected(struct bt_conn *conn, uint8_t err) {
    if (!err) {
        k_work_reschedule(&disconnect_work, K_MSEC(CONFIG_ZMK_BLE_EXCLUSIVE_PROFILE_DELAY_MS));
    }
}

BT_CONN_CB_DEFINE(ble_exclusive_profile_conn_cb) = {
    .connected = connected,
};
