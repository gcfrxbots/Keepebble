#!/usr/bin/env bash
set -euo pipefail

UUID="8c4a2e10-7b3d-4f6a-9c5e-1d8a3f7b2e01"

export DISPLAY=:99
rm -f /tmp/.X99-lock /tmp/.X11-unix/X99
Xvfb :99 -screen 0 480x560x24 >/tmp/xvfb.log 2>&1 &
for _ in $(seq 1 25); do
    if [ -S /tmp/.X11-unix/X99 ]; then
        break
    fi
    sleep 0.2
done

x11vnc -display :99 -rfbport 5900 -nopw -forever -shared -quiet >/tmp/x11vnc.log 2>&1 &
websockify --web=/usr/share/novnc 6080 localhost:5900 >/tmp/novnc.log 2>&1 &
sleep 1

echo "Installing Keepebble on Pebble Time 2 (emery) emulator..."
pebble install --emulator emery /app/build/app.pbw
sleep 2

echo "Seeding sample Google Keep lists into emulator..."
pebble send-app-message --emulator emery --app-uuid "$UUID" --uint 1=10 12=1 2=0 3=3 13=1001 8=3 9=4 --string "10=Shopping List"
pebble send-app-message --emulator emery --app-uuid "$UUID" --uint 1=10 12=1 2=1 3=3 13=1002 8=4 9=2 --string "10=Hardware Store"
pebble send-app-message --emulator emery --app-uuid "$UUID" --uint 1=10 12=1 2=2 3=3 13=1003 8=6 9=5 --string "10=Weekend Packing"

pebble send-app-message --emulator emery --app-uuid "$UUID" --uint 1=11 12=2 13=1001 8=3 5=6 --string "10=Shopping List"
pebble send-app-message --emulator emery --app-uuid "$UUID" --uint 1=12 12=2 13=1001 4=0 5=6 6=2001 7=0 --string "10=Avocados"
pebble send-app-message --emulator emery --app-uuid "$UUID" --uint 1=12 12=2 13=1001 4=1 5=6 6=2002 7=0 --string "10=Sourdough bread"
pebble send-app-message --emulator emery --app-uuid "$UUID" --uint 1=12 12=2 13=1001 4=2 5=6 6=2003 7=0 --string "10=Organic unsalted butter"
pebble send-app-message --emulator emery --app-uuid "$UUID" --uint 1=12 12=2 13=1001 4=3 5=6 6=2004 7=0 --string "10=Whole milk"
pebble send-app-message --emulator emery --app-uuid "$UUID" --uint 1=12 12=2 13=1001 4=4 5=6 6=2005 7=1 --string "10=Eggs"
pebble send-app-message --emulator emery --app-uuid "$UUID" --uint 1=12 12=2 13=1001 4=5 5=6 6=2006 7=1 --string "10=Coffee beans"
pebble send-app-message --emulator emery --app-uuid "$UUID" --uint 1=13 11=0

echo "Starting bidirectional emulator HTTP bridge on port 6081..."
/root/.local/share/uv/tools/pebble-tool/bin/python /app/scripts/emu_bridge.py >/tmp/emu_bridge.log 2>&1 &

echo "================================================================"
echo "Pebble Time 2 (emery) emulator is LIVE!"
echo "noVNC:  http://localhost:6080/vnc.html?autoconnect=true"
echo "Bridge: http://localhost:6081/health"
echo "================================================================"

tail -f /tmp/novnc.log /tmp/emu_bridge.log
