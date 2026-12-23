/*
 * BlueALSA - media-control.h
 * SPDX-FileCopyrightText: 2026 BlueALSA developers
 * SPDX-License-Identifier: MIT
 */

#pragma once
#ifndef BLUEALSA_APLAY_MEDIACONTROL_H_
#define BLUEALSA_APLAY_MEDIACONTROL_H_

#include <dbus/dbus.h>
#include <stdbool.h>

#include "shared/dbus-client-pcm.h"

struct ba_dbus_ctx;

/* To prevent sending a flood of pause requests if the stream does not stop
 * immediately that the Pause request is sent, monitor the addressed player
 * state. After the first Pause request is sent do not send another until
 * after the player has changed to "stopped" or "error" and the io_worker
 * has become inactive.
 */
enum media_control_player_state {
	MEDIA_CONTROL_PLAYER_STATE_UNKNOWN = 0,
	/* A Pause request can be sent. */
	MEDIA_CONTROL_PLAYER_STATE_PAUSABLE,
	/* The player has stopped, paused, or is in an error condition */
	MEDIA_CONTROL_PLAYER_STATE_STOPPED,
	/* Pause request issued, but stream not yet stopped */
	MEDIA_CONTROL_PLAYER_STATE_PAUSING,
};

struct media_control {
	/* BlueZ D-Bus addressed player path. Empty string if no addressed player
	 * is currently available */
	char player_path[128];
	/* true if player_path is valid */
	bool connected;
	enum media_control_player_state state;
};


inline static bool media_control_pcm_is_media(const struct ba_pcm * ba_pcm) {
	return ba_pcm->transport & BA_PCM_TRANSPORT_MASK_A2DP;
}

bool media_control_init(struct media_control * mc, const char * device_path,
		DBusConnection * conn);

bool media_control_pause_player(struct media_control * mc, DBusConnection * conn);
void media_control_update_player_status(struct media_control * mc, const char * status);
void media_control_update_player_path(struct media_control * mc, const char * path);

dbus_bool_t media_control_dbus_add_signal_handler(struct ba_dbus_ctx * dbus_ctx);

#endif
