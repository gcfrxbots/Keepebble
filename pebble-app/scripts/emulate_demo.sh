#!/usr/bin/env bash
set -euo pipefail

UUID="8c4a2e10-7b3d-4f6a-9c5e-1d8a3f7b2e01"

Xvfb :99 -screen 0 640x480x24 >/tmp/xvfb.log 2>&1 &
XVFB_PID=$!
export DISPLAY=:99
trap 'pebble kill >/dev/null 2>&1 || true; kill $XVFB_PID >/dev/null 2>&1 || true' EXIT
sleep 1

pebble install --emulator emery /app/build/app.pbw
sleep 1

# 1. Stream 3 Keep list metadata entries (MSG_P2W_LIST_META = 10)
pebble send-app-message --emulator emery --app-uuid "$UUID" --uint 1=10 12=1 2=0 3=3 13=1001 8=3 9=4 --string "10=Shopping List"
pebble send-app-message --emulator emery --app-uuid "$UUID" --uint 1=10 12=1 2=1 3=3 13=1002 8=4 9=2 --string "10=Hardware Store"
pebble send-app-message --emulator emery --app-uuid "$UUID" --uint 1=10 12=1 2=2 3=3 13=1003 8=6 9=5 --string "10=Weekend Packing"

# 2. Stream Shopping List items (MSG_P2W_LIST_BEGIN = 11, MSG_P2W_ITEM_DATA = 12)
pebble send-app-message --emulator emery --app-uuid "$UUID" --uint 1=11 12=2 13=1001 8=3 5=6 --string "10=Shopping List"
pebble send-app-message --emulator emery --app-uuid "$UUID" --uint 1=12 12=2 13=1001 4=0 5=6 6=2001 7=0 --string "10=Avocados"
pebble send-app-message --emulator emery --app-uuid "$UUID" --uint 1=12 12=2 13=1001 4=1 5=6 6=2002 7=0 --string "10=Sourdough bread"
pebble send-app-message --emulator emery --app-uuid "$UUID" --uint 1=12 12=2 13=1001 4=2 5=6 6=2003 7=0 --string "10=Organic unsalted butter"
pebble send-app-message --emulator emery --app-uuid "$UUID" --uint 1=12 12=2 13=1001 4=3 5=6 6=2004 7=0 --string "10=Whole milk"
pebble send-app-message --emulator emery --app-uuid "$UUID" --uint 1=12 12=2 13=1001 4=4 5=6 6=2005 7=1 --string "10=Eggs"
pebble send-app-message --emulator emery --app-uuid "$UUID" --uint 1=12 12=2 13=1001 4=5 5=6 6=2006 7=1 --string "10=Coffee beans"
pebble send-app-message --emulator emery --app-uuid "$UUID" --uint 1=13 11=0

sleep 1
# Scroll down to highlight Avocados (past Add by voice + Switch list)
pebble emu-button --emulator emery click down
pebble emu-button --emulator emery click down
sleep 1
pebble screenshot --emulator emery /app/build/emery_shopping_list.png

# Check off Avocados with Select!
pebble emu-button --emulator emery click select
sleep 1
# Scroll down to show Checked section with strikethrough
pebble emu-button --emulator emery click down
pebble emu-button --emulator emery click down
pebble emu-button --emulator emery click down
sleep 1
pebble screenshot --emulator emery /app/build/emery_checked_section.png

# Long-press Up to open List Picker!
pebble emu-button --emulator emery click -d 700 up
sleep 1
pebble screenshot --emulator emery /app/build/emery_list_picker.png

# Select Hardware Store (Mint Green) and populate its items!
pebble emu-button --emulator emery click down
pebble emu-button --emulator emery click select
sleep 1
pebble send-app-message --emulator emery --app-uuid "$UUID" --uint 1=11 12=3 13=1002 8=4 5=2 --string "10=Hardware Store"
pebble send-app-message --emulator emery --app-uuid "$UUID" --uint 1=12 12=3 13=1002 4=0 5=2 6=3001 7=0 --string "10=Wood screws 2 inch"
pebble send-app-message --emulator emery --app-uuid "$UUID" --uint 1=12 12=3 13=1002 4=1 5=2 6=3002 7=0 --string "10=Painters tape"
pebble send-app-message --emulator emery --app-uuid "$UUID" --uint 1=13 11=0
sleep 1
pebble screenshot --emulator emery /app/build/emery_hardware_green.png

ls -la /app/build/emery_*.png
