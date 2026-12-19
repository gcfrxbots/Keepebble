#pragma once

#include <stdint.h>

// Must match ClairvoyanceProtocol.kt exactly.

#define KEY_MSG_TYPE      1
#define KEY_DECLINATION   2
#define KEY_RANGE_M       3
#define KEY_SPEED_TIER    4
#define KEY_HEADING_MODE  5
#define KEY_PHONE_HEADING 6
#define KEY_POI_BATCH     7
#define KEY_STATUS        8
#define KEY_TEXT          9
#define KEY_MAX_POIS      10
#define KEY_POI_INDEX      11
#define KEY_BATCH_APPEND   12
#define KEY_KEEP_BACKLIGHT 13

// Watch -> Phone opcodes
#define MSG_W2P_START            1
#define MSG_W2P_REFRESH          2
#define MSG_W2P_STOP             3
#define MSG_W2P_SET_RANGE        4
#define MSG_W2P_SET_DEST         5
#define MSG_W2P_CLEAR_DEST       6
#define MSG_W2P_FIND_NEW         7
#define MSG_W2P_SET_MAX_POIS     8
#define MSG_W2P_SAVE_PARKING     9
#define MSG_W2P_SET_HEADING_MODE 10

// Phone -> Watch opcodes
#define MSG_P2W_POI_BATCH 10
#define MSG_P2W_STATE     11
#define MSG_P2W_HEADING   12
#define MSG_P2W_STATUS    13

// Heading source modes
#define HEADING_WATCH     0
#define HEADING_PHONE     2

// Status codes
#define STATUS_READY            0
#define STATUS_SEARCHING        1
#define STATUS_NEEDS_PERMISSION 2
#define STATUS_NEEDS_API_KEY    3
#define STATUS_ERROR            4

#define ICON_QUEST_MARKER     0
#define ICON_PARKING_CAR      1
#define ICON_DEFAULT_LANDMARK 63
#define POI_FLAG_DESTINATION  0x80
#define POI_FLAG_PARKING      0x40

#define MAX_POIS              64
#define MAX_POI_NAME_BYTES    36

#define APPMESSAGE_INBOX_SIZE  2048
#define APPMESSAGE_OUTBOX_SIZE 128
