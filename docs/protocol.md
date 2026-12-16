# Keepebble — Watch ↔ Phone AppMessage Protocol

## Application Identity

- **Watchapp UUID:** `8c4a2e10-7b3d-4f6a-9c5e-1d8a3f7b2e01`
- **Android Companion Package:** `com.keepebble.companion`
- **Target Watch Platform:** `emery` (Pebble Time 2, 200×228 64-color MIP, microphone, LRA haptics)

> Both sides use explicit numeric `uint32_t` AppMessage keys (leaving `package.json` `messageKeys: []`) so C and Kotlin stay 100% in sync without relying on auto-generated key offsets.

---

## AppMessage Keys

| Key ID | Constant Name | Type | Description |
| ---: | :--- | :--- | :--- |
| `1` | `KEY_MSG_TYPE` | `uint8` | Message opcode (see below) |
| `2` | `KEY_LIST_INDEX` | `uint8` | Zero-based index of a Keep checklist |
| `3` | `KEY_LIST_COUNT` | `uint8` | Total number of checklists available |
| `4` | `KEY_ITEM_INDEX` | `uint8` | Zero-based index of an item in the active list |
| `5` | `KEY_ITEM_COUNT` | `uint8` | Total number of items in the active list |
| `6` | `KEY_ITEM_HASH` | `uint32` | Stable FNV-1a 32-bit hash of the Keep `ListItem.id` |
| `7` | `KEY_CHECKED` | `uint8` | `0` = unchecked, `1` = checked |
| `8` | `KEY_COLOR_ID` | `uint8` | Keep color enum ID (`0..11`) |
| `9` | `KEY_UNCHECKED_COUNT` | `uint8` | Number of unchecked items in a list |
| `10` | `KEY_TEXT` | `cstring` | UTF-8 list title, item text (max 96 bytes), or error text |
| `11` | `KEY_STATUS` | `uint8` | Sync status code (`0..3`) |
| `12` | `KEY_SEQ` | `uint16` | Sequence / batch generation ID to discard stale packets |
| `13` | `KEY_LIST_HASH` | `uint32` | Stable FNV-1a 32-bit hash of the Keep `List.id` |
| `14` | `KEY_SYNC_INTERVAL` | `uint16` | Watch foreground auto-sync interval in seconds (`0` = manual only) |
| `15` | `KEY_KITTY_ODDS` | `uint16` | Kitty Intrusion probability in basis points (`0..10000`, e.g. `50` = `0.5%`, `200` = `2.0%`, `10000` = `100%`) |

---

## Message Opcodes (`KEY_MSG_TYPE`)

### Watch → Phone
| Code | Name | Fields | Meaning |
| ---: | :--- | :--- | :--- |
| `1` | `MSG_W2P_INIT` | *(optional)* `KEY_LIST_HASH` | Watch app opened; send lists + items for preferred/default list |
| `2` | `MSG_W2P_SELECT_LIST` | `KEY_LIST_INDEX`, `KEY_LIST_HASH` | User chose a list; stream its items |
| `3` | `MSG_W2P_TOGGLE_ITEM` | `KEY_LIST_HASH`, `KEY_ITEM_HASH`, `KEY_CHECKED` | User toggled an item checkbox |
| `4` | `MSG_W2P_ADD_ITEM` | `KEY_LIST_HASH`, `KEY_TEXT` | User dictated a new item via `DictationSession` |
| `5` | `MSG_W2P_REFRESH` | `KEY_LIST_HASH` | User requested manual refresh from Google Keep |
| `6` | `MSG_W2P_SILENT_REFRESH` | `KEY_LIST_HASH` | Periodic background sync (~15s); only pushes to watch if lists or active items changed |

### Phone → Watch
| Code | Name | Fields | Meaning |
| ---: | :--- | :--- | :--- |
| `10` | `MSG_P2W_LIST_META` | `KEY_SEQ`, `KEY_LIST_INDEX`, `KEY_LIST_COUNT`, `KEY_LIST_HASH`, `KEY_COLOR_ID`, `KEY_UNCHECKED_COUNT`, `KEY_TEXT` | Metadata for one checklist |
| `11` | `MSG_P2W_LIST_BEGIN` | `KEY_SEQ`, `KEY_LIST_HASH`, `KEY_COLOR_ID`, `KEY_ITEM_COUNT`, `KEY_TEXT`, *(optional)* `KEY_STATUS` | Start streaming items (`KEY_STATUS` `0`/omitted = active list, `1` = background preload into multi-list cache) |
| `12` | `MSG_P2W_ITEM_DATA` | `KEY_SEQ`, `KEY_LIST_HASH`, `KEY_ITEM_INDEX`, `KEY_ITEM_COUNT`, `KEY_ITEM_HASH`, `KEY_CHECKED`, `KEY_TEXT` | One checklist item |
| `13` | `MSG_P2W_SYNC_STATUS` | `KEY_STATUS`, *(optional)* `KEY_TEXT`, *(optional)* `KEY_SYNC_INTERVAL`, *(optional)* `KEY_KITTY_ODDS` | Sync status / error banner, sync interval & Kitty Intrusion odds update |

---

## Color Mapping (`KEY_COLOR_ID`)

| ID | Google Keep Color | Pebble 64-Color Header | Header Text Color |
| ---: | :--- | :--- | :--- |
| `0` | `DEFAULT` (White) | `GColorYellow` | `GColorBlack` |
| `1` | `RED` | `GColorRed` | `GColorWhite` |
| `2` | `ORANGE` | `GColorOrange` | `GColorWhite` |
| `3` | `YELLOW` | `GColorYellow` | `GColorBlack` |
| `4` | `GREEN` | `GColorMayGreen` | `GColorWhite` |
| `5` | `TEAL` | `GColorTiffanyBlue` | `GColorWhite` |
| `6` | `BLUE` | `GColorVividCerulean` | `GColorBlack` |
| `7` | `CERULEAN` | `GColorCobaltBlue` | `GColorWhite` |
| `8` | `PURPLE` | `GColorPurple` | `GColorWhite` |
| `9` | `PINK` | `GColorFashionMagenta` | `GColorWhite` |
| `10` | `BROWN` | `GColorWindsorTan` | `GColorWhite` |
| `11` | `GRAY` | `GColorDarkGray` | `GColorWhite` |

---

## Sync Status Codes (`KEY_STATUS`)

| Code | Name | Watch UI Meaning |
| ---: | :--- | :--- |
| `0` | `STATUS_OK` | Synced cleanly |
| `1` | `STATUS_SYNCING` | Active sync in progress |
| `2` | `STATUS_AUTH_REQUIRED` | Prompt user to sign in via Keepebble phone app |
| `3` | `STATUS_ERROR` | Display short error banner (`KEY_TEXT`) |

---

## Reliability & Sizing Limits

- **Max cached/streamed lists on watch:** `12`
- **Max items per list on watch:** `48` (unchecked first, followed by checked items)
- **Max UTF-8 text per item:** `80` bytes (truncated cleanly at UTF-8 char boundary with `...`)
- **Max UTF-8 title per list:** `36` bytes
- **Watch AppMessage buffers:** `inbox = 1024` bytes, `outbox = 512` bytes
- **Hash function:** 32-bit FNV-1a (`offset = 0x811c9dc5`, `prime = 0x01000193`) computed over UTF-8 bytes of the Keep node `id`.
