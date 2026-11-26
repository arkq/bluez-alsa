/*
 * BlueALSA - test-bt-advertising.c
 * SPDX-FileCopyrightText: 2026 BlueALSA developers
 * SPDX-License-Identifier: MIT
 */

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include <check.h>
#include <gio/gio.h>
#include <glib.h>
#include <glib-object.h>

#include "ba-adapter.h"
#include "ba-config.h"
#include "bt-advertising.h"
#include "dbus.h"
#include "error.h"

#include "fixtures.h"
#include "mock/service.h"

static BlueZMockService * bluez = NULL;
static GDBusObjectManagerServer * manager = NULL;

#define REGISTER_SUCCESS 1
#define REGISTER_FAILURE 2

static void register_finish(
		GObject * source, GAsyncResult * result, void * userdata) {
	BluetoothAdvertising * adv = BLUETOOTH_ADVERTISING(source);
	bool ok = bluetooth_advertising_register_finish(adv, result, NULL);
	/* Notify the test case about the result. */
	g_async_queue_push(userdata, GINT_TO_POINTER(ok ? REGISTER_SUCCESS : REGISTER_FAILURE));
}

CK_START_TEST(test_bt_advertising) {

	struct ba_adapter * adapter;
	ck_assert_ptr_nonnull(adapter = ba_adapter_new(MOCK_ADAPTER_ID));

	g_autoptr(BluetoothAdvertising) adv;
	ck_assert_ptr_nonnull(adv = bluetooth_advertising_new(manager, "/adv", "0xFFFF", "Foo"));

	g_autoptr(GAsyncQueue) queue = g_async_queue_new();
	bluetooth_advertising_register(adv, adapter, register_finish, queue);

	/* Wait for the registration to complete and verify that it succeeded. */
	ck_assert_int_eq(GPOINTER_TO_INT(g_async_queue_pop(queue)), REGISTER_SUCCESS);

	/* Verify that the advertisement properties were set correctly. */
	g_autofree char * name = mock_bluez_service_get_advertisement_name(bluez);
	ck_assert_str_eq(name, "Foo");

	bluetooth_advertising_unregister_sync(adv);
	ba_adapter_unref(adapter);

}

CK_START_TEST(test_bt_advertising_service_data) {

	struct ba_adapter * adapter;
	ck_assert_ptr_nonnull(adapter = ba_adapter_new(MOCK_ADAPTER_ID));

	g_autoptr(BluetoothAdvertising) adv;
	ck_assert_ptr_nonnull(adv = bluetooth_advertising_new(manager, "/adv", "0xFFFF", "Foo"));

	/* Verify what happens if service data is too big. */
	uint8_t big[128] = { 0 };
	ck_assert_int_eq(bluetooth_advertising_set_service_data(adv, big, sizeof(big)),
	                 ERROR_CODE_INVALID_SIZE);

	/* Set service data. */
	uint8_t data[] = { 0x01, 0x02, 0x03, 0x04, 0x05 };
	ck_assert_int_eq(bluetooth_advertising_set_service_data(adv, data, sizeof(data)),
	                 ERROR_CODE_OK);

	g_autoptr(GAsyncQueue) queue = g_async_queue_new();
	bluetooth_advertising_register(adv, adapter, register_finish, queue);

	/* Wait for the registration to complete and verify that it succeeded. */
	ck_assert_int_eq(GPOINTER_TO_INT(g_async_queue_pop(queue)), REGISTER_SUCCESS);

	/* Verify that the advertisement service data was set correctly. */
	g_autoptr(GVariant) sd = mock_bluez_service_get_advertisement_service_data(bluez, "0xFFFF");
	ck_assert_ptr_nonnull(sd);

	size_t size = 0;
	const uint8_t * sd_bytes = g_variant_get_fixed_array(sd, &size, sizeof(uint8_t));
	ck_assert_int_eq(size, sizeof(data));
	ck_assert_mem_eq(sd_bytes, data, sizeof(data));

	bluetooth_advertising_unregister_sync(adv);
	ba_adapter_unref(adapter);

}

static void tc_setup(void) {

	g_printerr("\n");
	bluez = mock_bluez_service_new();
	g_autoptr(GDBusConnection) conn;
	conn = g_dbus_connection_new_for_address_simple_sync(tc_dbus_address, NULL);
	mock_service_start(bluez, conn);

	config.dbus = tc_dbus_connection;
	manager = g_dbus_object_manager_server_new("/");
	g_dbus_object_manager_server_set_connection(manager, tc_dbus_connection);

}

static void tc_teardown(void) {
	mock_service_stop(bluez);
	mock_service_free(g_steal_pointer(&bluez));
	g_object_unref(g_steal_pointer(&manager));
}

static void t_setup(TCase * tc) {
	tcase_add_checked_fixture(tc, tc_setup_dbus, tc_teardown_dbus);
	tcase_add_checked_fixture(tc, tc_setup_g_main_loop, tc_teardown_g_main_loop);
	tcase_add_checked_fixture(tc, tc_setup, tc_teardown);
}

int main(void) {

	Suite * s = suite_create(__FILE__);
	SRunner * sr = srunner_create(s);

	suite_add_test(s, test_bt_advertising, NULL, t_setup);
	suite_add_test(s, test_bt_advertising_service_data, NULL, t_setup);

	srunner_run_tagged(sr, NULL, NULL, NULL, NULL, CK_ENV);
	int nf = srunner_ntests_failed(sr);

	return nf == 0 ? 0 : 1;
}
