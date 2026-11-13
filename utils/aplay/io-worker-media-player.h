/*
 * BlueALSA - io-worker-media-player.h
 * SPDX-FileCopyrightText: 2026 BlueALSA developers
 * SPDX-License-Identifier: MIT
 */

#pragma once
#ifndef BLUEALSA_APLAY_IO_WORKER_MEDIAPLAYER_H_
#define BLUEALSA_APLAY_IO_WORKER_MEDIAPLAYER_H_

void io_worker_media_player_update_path(
		const char * device_path,
		const char * player_path);

void io_worker_media_player_update_status(
		const char * player_path,
		const char * status);

#endif
