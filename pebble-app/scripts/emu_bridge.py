#!/usr/bin/env python3
"""
Bidirectional HTTP <-> Pebble AppMessage bridge for the running emery emulator.

Exposes on 0.0.0.0:6081:
  GET  /health -> {"ok": true, "watch": "Pebble Time 2 (emery)"}
  GET  /poll   -> {"messages": [{"uuid": "...", "data": {"1": 3, ...}}, ...]}
  POST /send   -> {"uuid": "...", "entries": [{"key": 1, "type": "uint8", "value": 10}, ...]}
"""

import collections
import json
import threading
import time
import uuid as uuid_module
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

from libpebble2.communication import PebbleConnection
from libpebble2.services.appmessage import (
    AppMessageService,
    ByteArray,
    CString,
    Int16,
    Int32,
    Int8,
    Uint16,
    Uint32,
    Uint8,
)
from pebble_tool.sdk.emulator import ManagedEmulatorTransport

TARGET_UUID = uuid_module.UUID("8c4a2e10-7b3d-4f6a-9c5e-1d8a3f7b2e01")
BRIDGE_PORT = 6081

_lock = threading.Lock()
_queue = collections.deque(maxlen=128)
_pebble = None
_service = None


def _on_appmessage(tx_id, app_uuid, data):
    if app_uuid != TARGET_UUID:
        return
    clean = {}
    for k, v in data.items():
        if isinstance(v, (bytes, bytearray)):
            clean[str(k)] = list(v)
        else:
            clean[str(k)] = v
    with _lock:
        _queue.append({"uuid": str(app_uuid), "data": clean})


def _connect():
    global _pebble, _service
    if _service is not None:
        return _service
    transport = ManagedEmulatorTransport("emery")
    conn = PebbleConnection(transport)
    conn.connect()
    conn.run_async()
    svc = AppMessageService(conn)
    svc.register_handler("appmessage", _on_appmessage)
    _pebble = conn
    _service = svc
    return _service


def _disconnect():
    global _pebble, _service
    if _service is not None:
        try:
            _service.shutdown()
        except Exception:
            pass
    if _pebble is not None:
        try:
            _pebble.close()
        except Exception:
            pass
    _service = None
    _pebble = None


def _ensure_service():
    with _lock:
        return _connect()


def _to_tuple_value(entry):
    t = (entry.get("type") or "string").lower()
    val = entry.get("value")
    if t == "uint8":
        return Uint8(int(val))
    if t == "uint16":
        return Uint16(int(val))
    if t == "uint32":
        return Uint32(int(val))
    if t == "int8":
        return Int8(int(val))
    if t == "int16":
        return Int16(int(val))
    if t == "int32":
        return Int32(int(val))
    if t == "bytes":
        return ByteArray(bytes.fromhex(str(val)))
    return CString(str(val))


class BridgeHandler(BaseHTTPRequestHandler):
    def log_message(self, format, *args):
        pass

    def _write_json(self, code, payload):
        body = json.dumps(payload).encode("utf-8")
        self.send_response(code)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        if self.path == "/health":
            try:
                _ensure_service()
                self._write_json(200, {"ok": True, "watch": "Pebble Time 2 (emery)"})
            except Exception as e:
                self._write_json(503, {"ok": False, "error": str(e)})
            return

        if self.path == "/poll":
            try:
                _ensure_service()
                with _lock:
                    msgs = list(_queue)
                    _queue.clear()
                self._write_json(200, {"messages": msgs})
            except Exception as e:
                self._write_json(503, {"messages": [], "error": str(e)})
            return

        self._write_json(404, {"error": "Not found"})

    def do_POST(self):
        if self.path != "/send":
            self._write_json(404, {"error": "Not found"})
            return

        length = int(self.headers.get("Content-Length", "0"))
        raw = self.rfile.read(length)
        try:
            req = json.loads(raw.decode("utf-8"))
            target = uuid_module.UUID(req.get("uuid", str(TARGET_UUID)))
            dictionary = {}
            for entry in req.get("entries", []):
                key = int(entry["key"])
                dictionary[key] = _to_tuple_value(entry)

            with _lock:
                svc = _connect()
                try:
                    svc.send_message(target, dictionary)
                except Exception:
                    _disconnect()
                    svc = _connect()
                    svc.send_message(target, dictionary)

            self._write_json(200, {"ok": True})
        except Exception as e:
            self._write_json(502, {"ok": False, "error": str(e)})


def main():
    for attempt in range(10):
        try:
            _ensure_service()
            print(f"emu_bridge connected to emery emulator; listening on 0.0.0.0:{BRIDGE_PORT}", flush=True)
            break
        except Exception as e:
            print(f"Waiting for emery emulator ({attempt + 1}/10): {e}", flush=True)
            time.sleep(1)

    server = ThreadingHTTPServer(("0.0.0.0", BRIDGE_PORT), BridgeHandler)
    server.serve_forever()


if __name__ == "__main__":
    main()
