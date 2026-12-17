#!/usr/bin/env bash
set -euo pipefail

UUID="8c4a2e10-7b3d-4f6a-9c5e-1d8a3f7b2e01"
MODE="${1:-shopping}"
SEQ=$(( (RANDOM % 50000) + 10 ))

case "$MODE" in
  shopping)
    pebble send-app-message --emulator emery --app-uuid "$UUID" --uint 1=11 12=$SEQ 13=1001 8=3 5=6 --string "10=Shopping List"
    pebble send-app-message --emulator emery --app-uuid "$UUID" --uint 1=12 12=$SEQ 13=1001 4=0 5=6 6=2001 7=0 --string "10=Avocados"
    pebble send-app-message --emulator emery --app-uuid "$UUID" --uint 1=12 12=$SEQ 13=1001 4=1 5=6 6=2002 7=0 --string "10=Sourdough bread"
    pebble send-app-message --emulator emery --app-uuid "$UUID" --uint 1=12 12=$SEQ 13=1001 4=2 5=6 6=2003 7=0 --string "10=Organic unsalted butter"
    pebble send-app-message --emulator emery --app-uuid "$UUID" --uint 1=12 12=$SEQ 13=1001 4=3 5=6 6=2004 7=0 --string "10=Whole milk"
    pebble send-app-message --emulator emery --app-uuid "$UUID" --uint 1=12 12=$SEQ 13=1001 4=4 5=6 6=2005 7=1 --string "10=Eggs"
    pebble send-app-message --emulator emery --app-uuid "$UUID" --uint 1=12 12=$SEQ 13=1001 4=5 5=6 6=2006 7=1 --string "10=Coffee beans"
    pebble send-app-message --emulator emery --app-uuid "$UUID" --uint 1=13 11=0
    ;;
  hardware)
    pebble send-app-message --emulator emery --app-uuid "$UUID" --uint 1=11 12=$SEQ 13=1002 8=4 5=3 --string "10=Hardware Store"
    pebble send-app-message --emulator emery --app-uuid "$UUID" --uint 1=12 12=$SEQ 13=1002 4=0 5=3 6=3001 7=0 --string "10=Wood screws 2 inch"
    pebble send-app-message --emulator emery --app-uuid "$UUID" --uint 1=12 12=$SEQ 13=1002 4=1 5=3 6=3002 7=0 --string "10=Painters tape"
    pebble send-app-message --emulator emery --app-uuid "$UUID" --uint 1=12 12=$SEQ 13=1002 4=2 5=3 6=3003 7=1 --string "10=Sandpaper 220 grit"
    pebble send-app-message --emulator emery --app-uuid "$UUID" --uint 1=13 11=0
    ;;
  packing)
    pebble send-app-message --emulator emery --app-uuid "$UUID" --uint 1=11 12=$SEQ 13=1003 8=6 5=4 --string "10=Weekend Packing"
    pebble send-app-message --emulator emery --app-uuid "$UUID" --uint 1=12 12=$SEQ 13=1003 4=0 5=4 6=4001 7=0 --string "10=Pebble charger"
    pebble send-app-message --emulator emery --app-uuid "$UUID" --uint 1=12 12=$SEQ 13=1003 4=1 5=4 6=4002 7=0 --string "10=Rain jacket"
    pebble send-app-message --emulator emery --app-uuid "$UUID" --uint 1=12 12=$SEQ 13=1003 4=2 5=4 6=4003 7=0 --string "10=Sunglasses"
    pebble send-app-message --emulator emery --app-uuid "$UUID" --uint 1=12 12=$SEQ 13=1003 4=3 5=4 6=4004 7=1 --string "10=Toothbrush"
    pebble send-app-message --emulator emery --app-uuid "$UUID" --uint 1=13 11=0
    ;;
  empty)
    pebble send-app-message --emulator emery --app-uuid "$UUID" --uint 1=11 12=$SEQ 13=1001 8=3 5=0 --string "10=Shopping List"
    pebble send-app-message --emulator emery --app-uuid "$UUID" --uint 1=13 11=0
    ;;
  all)
    pebble send-app-message --emulator emery --app-uuid "$UUID" --uint 1=10 12=$SEQ 2=0 3=3 13=1001 8=3 9=4 --string "10=Shopping List"
    pebble send-app-message --emulator emery --app-uuid "$UUID" --uint 1=10 12=$SEQ 2=1 3=3 13=1002 8=4 9=2 --string "10=Hardware Store"
    pebble send-app-message --emulator emery --app-uuid "$UUID" --uint 1=10 12=$SEQ 2=2 3=3 13=1003 8=6 9=5 --string "10=Weekend Packing"
    "$0" shopping
    ;;
  auth)
    pebble send-app-message --emulator emery --app-uuid "$UUID" --uint 1=13 11=2 --string "10=Sign in on phone"
    ;;
  *)
    echo "Usage: $0 [shopping|hardware|packing|auth]"
    exit 1
    ;;
esac
echo "Sent '$MODE' state to Keepebble watchapp."
