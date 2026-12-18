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

// Watch -> Phone opcodes
#define MSG_W2P_START     1
#define MSG_W2P_REFRESH   2
#define MSG_W2P_STOP      3
#define MSG_W2P_SET_RANGE 4

// Phone -> Watch opcodes
#define MSG_P2W_POI_BATCH 10
#define MSG_P2W_STATE     11
#define MSG_P2W_HEADING   12
#define MSG_P2W_STATUS    13

// Heading source modes
#define HEADING_WATCH     0
#define HEADING_AUTO_CAR  1
#define HEADING_PHONE     2

// Status codes
#define STATUS_READY            0
#define STATUS_SEARCHING        1
#define STATUS_NEEDS_PERMISSION 2
#define STATUS_NEEDS_API_KEY    3
#define STATUS_ERROR            4

#define MAX_POIS              16
#define MAX_POI_NAME_BYTES    24

#define APPMESSAGE_INBOX_SIZE  1024
#define APPMESSAGE_OUTBOX_SIZE 128
