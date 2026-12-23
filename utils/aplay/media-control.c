/*
 * BlueALSA - media-control.c
 * SPDX-FileCopyrightText: 2026 BlueALSA developers
 * SPDX-License-Identifier: MIT
 */

#include <dbus/dbus.h>
#include <stdbool.h>
#include <stddef.h>
#include <string.h>

#include "dbus.h"
#include "io-worker-media-player.h"
#include "media-control.h"
#include "shared/dbus-client.h"
#include "shared/log.h"

struct media_control_dbus_data {
	bool connected;
	char player_path[128];
	bool set;
};

static bool media_control_status_is_pausable(const char * status) {
	return strcmp(status, "playing") == 0 ||
	       strcmp(status, "forward-seek") == 0 ||
	       strcmp(status, "reverse-seek") == 0;
}

static dbus_bool_t media_control_dbus_message_iter_get_props_cb(
		const char * key,
		DBusMessageIter * val,
		void * data,
		DBusError * err) {

	struct media_control_dbus_data * mcd = data;
	char type;

	if ((type = dbus_message_iter_get_arg_type(val)) != DBUS_TYPE_VARIANT) {
		dbus_set_error(err, DBUS_ERROR_INVALID_SIGNATURE,
		               "Incorrect property value type: %c != %c", type, DBUS_TYPE_VARIANT);
		return FALSE;
	}

	DBusMessageIter variant;
	dbus_message_iter_recurse(val, &variant);
	type = dbus_message_iter_get_arg_type(&variant);

	char type_expected;

	if (strcmp(key, "Player") == 0) {
		if (type != (type_expected = DBUS_TYPE_OBJECT_PATH))
			goto fail;

		const char * tmp;
		dbus_message_iter_get_basic(&variant, &tmp);
		strncpy(mcd->player_path, tmp, sizeof(mcd->player_path) - 1);
		mcd->set = true;
	}
	else if (strcmp(key, "Connected") == 0) {
		if (type != (type_expected = DBUS_TYPE_BOOLEAN))
			goto fail;

		dbus_bool_t connected;
		dbus_message_iter_get_basic(&variant, &connected);
		mcd->connected = connected;
		mcd->set = true;
	}

	return TRUE;

fail:
	dbus_set_error(err, DBUS_ERROR_INVALID_SIGNATURE,
	               "Incorrect variant for '%s': %c != %c", key, type, type_expected);
	return FALSE;

}

/**
 * Parse Bluez MediaControl properties. */
static dbus_bool_t dbus_message_iter_get_media_control_props(
		DBusMessageIter * iter,
		struct media_control_dbus_data * mcd) {
	return dbus_message_iter_dict(iter, NULL,
	                              media_control_dbus_message_iter_get_props_cb, mcd);
}

/**
 * Parse Bluez MediaPlayer properties. */
static dbus_bool_t dbus_message_iter_get_media_player_status(
		DBusMessageIter * iter,
		const char ** status) {

	DBusMessageIter dict_iter, entry_iter, variant_iter;
	dbus_message_iter_recurse(iter, &dict_iter);

	const char * val = NULL;
	while (dbus_message_iter_get_arg_type(&dict_iter) == DBUS_TYPE_DICT_ENTRY) {
		const char * key;
		dbus_message_iter_recurse(&dict_iter, &entry_iter);
		dbus_message_iter_get_basic(&entry_iter, &key);
		dbus_message_iter_next(&entry_iter);
		dbus_message_iter_recurse(&entry_iter, &variant_iter);
		if (strcmp(key, "Status") == 0 &&
		    dbus_message_iter_get_arg_type(&variant_iter) == DBUS_TYPE_STRING) {
			dbus_message_iter_get_basic(&variant_iter, &val);
			break;
		}
		dbus_message_iter_next(&dict_iter);
	}
	if (val != NULL)
		*status = val;

	return val != NULL;
}

static bool media_control_init_player_state(struct media_control * mc, DBusConnection * conn) {
	DBusMessage * rep = NULL;
	DBusError err = DBUS_ERROR_INIT;
	bool rv = false;

	if ((rep = dbus_get_properties(conn, BLUEZ_SERVICE, mc->player_path, BLUEZ_IFACE_MEDIAPLAYER,
	                               "Status", &err)) == NULL)
		goto fail;

	DBusMessageIter iter;
	dbus_message_iter_init(rep, &iter);
	DBusMessageIter iter_var;
	dbus_message_iter_recurse(&iter, &iter_var);
	if (dbus_message_iter_get_arg_type(&iter_var) != DBUS_TYPE_STRING)
		goto fail;

	const char * status = NULL;
	dbus_message_iter_get_basic(&iter_var, &status);
	if (status != NULL) {
		media_control_update_player_status(mc, status);
		rv = true;
	}

fail:
	if (rep)
		dbus_message_unref(rep);
	dbus_error_free(&err);

	return rv;
}

static DBusHandlerResult media_control_dbus_signal_handler(
		DBusConnection * conn,
		DBusMessage * message,
		void * data) {
	(void)conn;
	(void)data;

	if (dbus_message_get_type(message) != DBUS_MESSAGE_TYPE_SIGNAL)
		return DBUS_HANDLER_RESULT_NOT_YET_HANDLED;

	if (strcmp(dbus_message_get_interface(message), DBUS_IFACE_PROPERTIES) != 0)
		return DBUS_HANDLER_RESULT_NOT_YET_HANDLED;

	const char * device_path = dbus_message_get_path(message);
	DBusMessageIter iter;

	if (!dbus_message_iter_init(message, &iter) ||
	    dbus_message_iter_get_arg_type(&iter) != DBUS_TYPE_STRING) {
		error("Invalid DBus PropertiesChanged signal signature");
		goto fail;
	}

	const char * prop_interface;
	dbus_message_iter_get_basic(&iter, &prop_interface);

	if (strcmp(prop_interface, BLUEZ_IFACE_MEDIACONTROL) == 0) {
		dbus_message_iter_next(&iter);
		if (dbus_message_iter_get_arg_type(&iter) != DBUS_TYPE_ARRAY) {
			error("Invalid DBus PropertiesChanged signal content");
			goto fail;
		}

		struct media_control_dbus_data mcd = { 0 };
		if (!dbus_message_iter_get_media_control_props(&iter, &mcd))
			goto fail;

		/* Ignore empty changes and invalid changes */
		if (!mcd.set || (mcd.connected && mcd.player_path[0] == 0))
			goto fail;

		io_worker_media_player_update_path(device_path, mcd.player_path);

		return DBUS_HANDLER_RESULT_HANDLED;
	}

	if (strcmp(prop_interface, BLUEZ_IFACE_MEDIAPLAYER) == 0) {
		dbus_message_iter_next(&iter);
		if (dbus_message_iter_get_arg_type(&iter) != DBUS_TYPE_ARRAY) {
			error("Invalid DBus PropertiesChanged signal content");
			goto fail;
		}

		const char * status = NULL;
		if (!dbus_message_iter_get_media_player_status(&iter, &status))
			goto fail;

		io_worker_media_player_update_status(device_path, status);

		return DBUS_HANDLER_RESULT_HANDLED;
	}

fail:
	return DBUS_HANDLER_RESULT_NOT_YET_HANDLED;

}

bool media_control_init(struct media_control * mc, const char * device_path,
		DBusConnection * conn) {

	struct ba_dbus_ctx bluez_ctx = {
		.conn = conn,
		.ba_service = BLUEZ_SERVICE,
	};

	struct media_control_dbus_data mcd = { 0 };

	DBusError error = DBUS_ERROR_INIT;
	dbus_bool_t rv;

	rv = ba_dbus_props_get_all(
		&bluez_ctx,
		device_path,
		BLUEZ_IFACE_MEDIACONTROL,
		&error,
		media_control_dbus_message_iter_get_props_cb,
		&mcd);

	if (!rv || !mcd.set) {
		debug("Failed to get addressed media player: %s", error.message);
		dbus_error_free(&error);
		return rv;
	}

	/* If the player path is not empty consider the control to be connected. */
	if (mcd.player_path[0] != 0) {
		mc->connected = true;
		memcpy(mc->player_path, mcd.player_path, sizeof(mc->player_path));
		media_control_init_player_state(mc, conn);
	}
	else {
		mc->connected = false;
		mc->player_path[0] = 0;
	}

	return rv;
}

dbus_bool_t media_control_dbus_add_signal_handler(struct ba_dbus_ctx * dbus_ctx) {
	ba_dbus_connection_signal_match_add(
		dbus_ctx,
		BLUEZ_SERVICE,
		NULL,
		DBUS_INTERFACE_PROPERTIES,
		"PropertiesChanged",
		"arg0='" BLUEZ_IFACE_MEDIACONTROL "'");

	ba_dbus_connection_signal_match_add(
		dbus_ctx,
		BLUEZ_SERVICE,
		NULL,
		DBUS_INTERFACE_PROPERTIES,
		"PropertiesChanged",
		"arg0='" BLUEZ_IFACE_MEDIAPLAYER "'");

	if (!dbus_connection_add_filter(dbus_ctx->conn, media_control_dbus_signal_handler, NULL, NULL)) {
		error("Couldn't add media_control D-Bus filter");
		return FALSE;
	}

	return TRUE;
}

bool media_control_pause_player(struct media_control * mc, DBusConnection * conn) {

	if (!mc->connected)
		return false;

	if (mc->state == MEDIA_CONTROL_PLAYER_STATE_UNKNOWN)
		if (!media_control_init_player_state(mc, conn))
			return false;

	if (mc->state != MEDIA_CONTROL_PLAYER_STATE_PAUSABLE)
		return false;

	DBusMessage * msg = NULL;
	bool rv = true;

	msg = dbus_message_new_method_call(BLUEZ_SERVICE, mc->player_path, BLUEZ_IFACE_MEDIAPLAYER,
	                                   "Pause");
	dbus_message_set_no_reply(msg, TRUE);

	if (dbus_connection_send(conn, msg, NULL))
		mc->state = MEDIA_CONTROL_PLAYER_STATE_PAUSING;
	debug("Paused player %s", mc->player_path);

	if (msg != NULL)
		dbus_message_unref(msg);

	return rv;
}

void media_control_update_player_status(struct media_control * mc, const char * status) {
	if (media_control_status_is_pausable(status))
		mc->state = MEDIA_CONTROL_PLAYER_STATE_PAUSABLE;
	else
		mc->state = MEDIA_CONTROL_PLAYER_STATE_STOPPED;
}

void media_control_update_player_path(struct media_control * mc, const char * path) {
	if (path[0] != 0) {
		const unsigned max_len = sizeof(mc->player_path) - 1;
		strncpy(mc->player_path, path, max_len);
		mc->player_path[max_len] = 0;
		mc->connected = true;
	}
	else {
		mc->connected = false;
		mc->player_path[0] = 0;
	}
	mc->state = MEDIA_CONTROL_PLAYER_STATE_UNKNOWN;
}
