#!/usr/bin/env python3
"""
Antigravity Quota Display - PC Serial Sender
Polls official `agy usage --json` periodically and streams compact NDJSON
frames over USB Serial (CH340, 115200 baud) to the Guition ESP32-S3-4848S040.

Features:
- Live PC local clock + date sync on every packet
- Windows Sleep / Modern Standby (display off) detection -> immediate screen off
- Windows Wake detection -> immediate screen wake + fresh quota push
- Automatic USB serial reconnect

Never reads, stores, or transmits any credentials, tokens, or cookies.
"""

from __future__ import annotations

import argparse
import ctypes
from ctypes import wintypes
import datetime as dt
import json
import os
import shutil
import subprocess
import sys
import threading
import time
from typing import Any, Callable

import serial
from serial.tools import list_ports


DEFAULT_BAUD = 115200
DEFAULT_INTERVAL_SEC = 15
HEARTBEAT_SEC = 10
CH340_VID = 0x1A86
CH340_PID = 0x7523

LOG_FILE = os.path.join(os.path.dirname(os.path.abspath(__file__)), "sender.log")


def log(msg: str) -> None:
    ts = dt.datetime.now().strftime("%Y-%m-%d %H:%M:%S")
    line = f"[{ts}] {msg}"
    if sys.stdout is not None:
        try:
            print(line, flush=True)
        except Exception:
            pass
    try:
        if os.path.isfile(LOG_FILE) and os.path.getsize(LOG_FILE) > 200_000:
            with open(LOG_FILE, "w", encoding="utf-8") as f:
                f.write("")
        with open(LOG_FILE, "a", encoding="utf-8") as f:
            f.write(line + "\n")
    except Exception:
        pass


# ============================================================================
# Windows Sleep / Modern Standby (Console Display State) Watcher
# ============================================================================

class GUID(ctypes.Structure):
    _fields_ = [
        ("Data1", wintypes.DWORD),
        ("Data2", wintypes.WORD),
        ("Data3", wintypes.WORD),
        ("Data4", ctypes.c_ubyte * 8),
    ]


class POWERBROADCAST_SETTING(ctypes.Structure):
    _fields_ = [
        ("PowerSetting", GUID),
        ("DataLength", wintypes.DWORD),
        ("Data", ctypes.c_ubyte * 4),
    ]


# {6FE69556-704A-47A0-8F24-C28D936FDA47} -> GUID_CONSOLE_DISPLAY_STATE
GUID_CONSOLE_DISPLAY_STATE = GUID(
    0x6FE69556,
    0x704A,
    0x47A0,
    (ctypes.c_ubyte * 8)(0x8F, 0x24, 0xC2, 0x8D, 0x93, 0x6F, 0xDA, 0x47),
)

WM_DESTROY = 0x0002
WM_POWERBROADCAST = 0x0218
PBT_APMSUSPEND = 0x0004
PBT_APMRESUMESUSPEND = 0x0007
PBT_APMRESUMEAUTOMATIC = 0x0012
PBT_POWERSETTINGCHANGE = 0x8013
DEVICE_NOTIFY_WINDOW_HANDLE = 0x00000000


def start_windows_power_watcher(
    on_sleep: Callable[[str], None],
    on_wake: Callable[[str], None],
) -> None:
    if os.name != "nt":
        return

    LRESULT = ctypes.c_ssize_t
    WPARAM = ctypes.c_size_t
    LPARAM = ctypes.c_ssize_t
    WNDPROCTYPE = ctypes.WINFUNCTYPE(LRESULT, wintypes.HWND, wintypes.UINT, WPARAM, LPARAM)

    class WNDCLASSW(ctypes.Structure):
        _fields_ = [
            ("style", wintypes.UINT),
            ("lpfnWndProc", WNDPROCTYPE),
            ("cbClsExtra", ctypes.c_int),
            ("cbWndExtra", ctypes.c_int),
            ("hInstance", wintypes.HINSTANCE),
            ("hIcon", wintypes.HICON),
            ("hCursor", wintypes.HANDLE),
            ("hbrBackground", wintypes.HBRUSH),
            ("lpszMenuName", wintypes.LPCWSTR),
            ("lpszClassName", wintypes.LPCWSTR),
        ]

    user32 = ctypes.windll.user32
    kernel32 = ctypes.windll.kernel32

    user32.DefWindowProcW.argtypes = [wintypes.HWND, wintypes.UINT, WPARAM, LPARAM]
    user32.DefWindowProcW.restype = LRESULT
    user32.RegisterClassW.argtypes = [ctypes.POINTER(WNDCLASSW)]
    user32.RegisterClassW.restype = wintypes.ATOM
    user32.CreateWindowExW.argtypes = [
        wintypes.DWORD,
        wintypes.LPCWSTR,
        wintypes.LPCWSTR,
        wintypes.DWORD,
        ctypes.c_int,
        ctypes.c_int,
        ctypes.c_int,
        ctypes.c_int,
        wintypes.HWND,
        wintypes.HMENU,
        wintypes.HINSTANCE,
        wintypes.LPVOID,
    ]
    user32.CreateWindowExW.restype = wintypes.HWND
    user32.RegisterPowerSettingNotification.argtypes = [
        wintypes.HANDLE,
        ctypes.POINTER(GUID),
        wintypes.DWORD,
    ]
    user32.RegisterPowerSettingNotification.restype = wintypes.HANDLE
    user32.GetMessageW.argtypes = [
        ctypes.POINTER(wintypes.MSG),
        wintypes.HWND,
        wintypes.UINT,
        wintypes.UINT,
    ]
    user32.GetMessageW.restype = wintypes.BOOL
    user32.TranslateMessage.argtypes = [ctypes.POINTER(wintypes.MSG)]
    user32.DispatchMessageW.argtypes = [ctypes.POINTER(wintypes.MSG)]
    kernel32.GetModuleHandleW.argtypes = [wintypes.LPCWSTR]
    kernel32.GetModuleHandleW.restype = wintypes.HMODULE

    def _thread_main() -> None:
        initial_notify_seen = False

        @WNDPROCTYPE
        def wnd_proc(hwnd: int, msg: int, wparam: int, lparam: int) -> int:
            nonlocal initial_notify_seen
            try:
                if msg == WM_POWERBROADCAST:
                    if wparam == PBT_APMSUSPEND:
                        on_sleep("apm_suspend")
                        return 1
                    if wparam in (PBT_APMRESUMEAUTOMATIC, PBT_APMRESUMESUSPEND):
                        on_wake("apm_resume")
                        return 1
                    if wparam == PBT_POWERSETTINGCHANGE and lparam:
                        setting = ctypes.cast(
                            lparam, ctypes.POINTER(POWERBROADCAST_SETTING)
                        ).contents
                        if (
                            setting.PowerSetting.Data1 == GUID_CONSOLE_DISPLAY_STATE.Data1
                            and setting.PowerSetting.Data2 == GUID_CONSOLE_DISPLAY_STATE.Data2
                        ):
                            state = int(setting.Data[0])
                            # Windows fires one immediate callback with current state on registration
                            if not initial_notify_seen:
                                initial_notify_seen = True
                                if state == 0:
                                    on_sleep("display_off_init")
                                return 1
                            if state == 0:
                                on_sleep("display_off")
                            elif state == 1:
                                on_wake("display_on")
                            return 1
                elif msg == WM_DESTROY:
                    user32.PostQuitMessage(0)
                    return 0
            except Exception as exc:
                log(f"Power watcher callback error: {exc}")
            return user32.DefWindowProcW(hwnd, msg, wparam, lparam)

        try:
            hinst = kernel32.GetModuleHandleW(None)
            cls_name = f"AntigravityQuotaPowerWatcher_{os.getpid()}"
            wc = WNDCLASSW()
            wc.lpfnWndProc = wnd_proc
            wc.hInstance = hinst
            wc.lpszClassName = cls_name
            user32.RegisterClassW(ctypes.byref(wc))

            hwnd = user32.CreateWindowExW(
                0, cls_name, cls_name, 0, 0, 0, 0, 0, None, None, hinst, None
            )
            if not hwnd:
                log("Power watcher failed to create hidden HWND")
                return

            hnotify = user32.RegisterPowerSettingNotification(
                hwnd,
                ctypes.byref(GUID_CONSOLE_DISPLAY_STATE),
                DEVICE_NOTIFY_WINDOW_HANDLE,
            )
            log(f"Power watcher active (hwnd={hwnd}, notify={bool(hnotify)})")

            msg = wintypes.MSG()
            while user32.GetMessageW(ctypes.byref(msg), None, 0, 0) > 0:
                user32.TranslateMessage(ctypes.byref(msg))
                user32.DispatchMessageW(ctypes.byref(msg))
        except Exception as exc:
            log(f"Power watcher thread error: {exc}")

    t = threading.Thread(target=_thread_main, name="WinPowerWatcher", daemon=True)
    t.start()


# ============================================================================
# Quota & Serial Helpers
# ============================================================================

def find_agy_executable(explicit_path: str | None = None) -> str:
    if explicit_path and os.path.isfile(explicit_path):
        return explicit_path
    found = shutil.which("agy")
    if found:
        return found
    local_app = os.environ.get("LOCALAPPDATA", "")
    candidate = os.path.join(local_app, "agy", "bin", "agy.exe")
    if os.path.isfile(candidate):
        return candidate
    raise FileNotFoundError(
        "agy CLI not found. Install via: irm https://antigravity.google/cli/install.ps1 | iex"
    )


def find_serial_port(explicit_port: str | None = None) -> str | None:
    if explicit_port and explicit_port.lower() != "auto":
        return explicit_port

    ports = list(list_ports.comports())
    for p in ports:
        if p.vid == CH340_VID and p.pid == CH340_PID:
            return p.device
    for p in ports:
        desc = (p.description or "").upper()
        if "CH340" in desc:
            return p.device
    return None


def short_group_name(name: str) -> str:
    lower = name.lower()
    if "gemini" in lower:
        return "Gemini"
    if "claude" in lower or "gpt" in lower:
        return "Claude / GPT"
    return name[:22]


def window_label(window: str, bucket_name: str) -> str:
    w = (window or "").strip().lower()
    if w == "5h":
        return "5h Window"
    if w == "weekly":
        return "Weekly"
    if bucket_name:
        return bucket_name[:15]
    return w[:15]


def parse_reset_sec(reset_time: str | None) -> tuple[int, str]:
    if not reset_time:
        return -1, "Full"
    try:
        iso = reset_time.replace("Z", "+00:00")
        target = dt.datetime.fromisoformat(iso)
        now = dt.datetime.now(dt.timezone.utc)
        delta = int((target - now).total_seconds())
        return max(0, delta), ""
    except Exception:
        return -1, reset_time[:16]


def fetch_quota_frame(agy_bin: str, include_all_models: bool = False) -> dict[str, Any]:
    proc = subprocess.run(
        [agy_bin, "usage", "--json"],
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        timeout=25,
        creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0),
    )
    if proc.returncode != 0:
        err = (proc.stderr or proc.stdout or f"exit {proc.returncode}").strip()
        return {"v": 1, "type": "error", "msg": err[:90]}

    raw = proc.stdout.strip()
    json_start = raw.find("{")
    if json_start < 0:
        return {"v": 1, "type": "error", "msg": "agy output is not JSON"}

    data = json.loads(raw[json_start:])
    if data.get("status") != "SUCCESS":
        return {
            "v": 1,
            "type": "error",
            "msg": str(data.get("error") or data.get("status") or "agy error")[:90],
        }

    cmd_data = (data.get("command") or {}).get("data") or {}
    groups = cmd_data.get("groups") or []

    def bucket_sort_key(b: dict[str, Any]) -> int:
        w = (b.get("window") or "").lower()
        if w == "5h":
            return 0
        if w == "weekly":
            return 1
        return 2

    items: list[dict[str, Any]] = []
    for grp in groups:
        raw_name = str(grp.get("name") or "Model")
        if not include_all_models and "gemini" not in raw_name.lower():
            continue
        gname = short_group_name(raw_name)
        buckets = sorted(grp.get("buckets") or [], key=bucket_sort_key)
        for b in buckets:
            w_raw = str(b.get("window") or "")
            w_lbl = window_label(w_raw, str(b.get("name") or ""))
            frac = b.get("remaining_fraction")
            pct = int(round(float(frac) * 100)) if frac is not None else -1
            reset_sec, reset_lbl = parse_reset_sec(b.get("reset_time"))
            card_name = f"{gname} ({'5h' if w_raw == '5h' else '7d' if w_raw == 'weekly' else w_lbl})"
            items.append(
                {
                    "name": card_name[:30],
                    "window": w_lbl,
                    "pct": max(0, min(100, pct)) if pct >= 0 else -1,
                    "reset_sec": reset_sec,
                    "reset_label": reset_lbl,
                }
            )

    credits_val = cmd_data.get("credits") or cmd_data.get("model_credits") or ""
    plan_val = cmd_data.get("plan") or cmd_data.get("tier") or ""

    return {
        "v": 1,
        "type": "quota",
        "ts": int(time.time()),
        "plan": str(plan_val)[:28],
        "credits": str(credits_val)[:20] if credits_val else "",
        "items": items[:6],
    }


def open_serial(port: str, baud: int) -> serial.Serial:
    ser = serial.Serial()
    ser.port = port
    ser.baudrate = baud
    ser.timeout = 0.5
    ser.write_timeout = 2.0
    ser.dtr = False
    ser.rts = False
    ser.open()
    return ser


def inject_local_clock(payload: dict[str, Any]) -> dict[str, Any]:
    now_local = dt.datetime.now()
    payload["clock_sec"] = (
        now_local.hour * 3600 + now_local.minute * 60 + now_local.second
    )
    payload["date"] = now_local.strftime("%Y-%m-%d\n%A").upper()
    return payload


def send_frame(ser: serial.Serial, payload: dict[str, Any]) -> None:
    inject_local_clock(payload)
    line = json.dumps(payload, separators=(",", ":"), ensure_ascii=True) + "\n"
    ser.write(line.encode("ascii"))
    ser.flush()
    try:
        resp = ser.readline().decode("utf-8", errors="ignore").strip()
        if resp:
            log(f"ESP32 -> {resp}")
    except Exception:
        pass


def main() -> int:
    parser = argparse.ArgumentParser(description="Antigravity Quota Display PC Sender")
    parser.add_argument("--port", default="auto", help="COM port (e.g. COM3) or 'auto'")
    parser.add_argument("--baud", type=int, default=DEFAULT_BAUD, help="Serial baud rate")
    parser.add_argument("--interval", type=int, default=DEFAULT_INTERVAL_SEC, help="Poll interval in seconds")
    parser.add_argument("--agy", default=None, help="Explicit path to agy.exe")
    parser.add_argument("--once", action="store_true", help="Fetch once, print frame, send if port found, then exit")
    parser.add_argument("--dry-run", action="store_true", help="Fetch and print JSON frame without opening serial")
    parser.add_argument("--all-models", action="store_true", help="Include third-party models (Claude/GPT) in addition to Gemini")
    parser.add_argument("--send-cmd", choices=["sleep", "wake"], default=None, help="Send a one-shot sleep or wake command and exit")
    args = parser.parse_args()

    agy_bin = find_agy_executable(args.agy)
    log(f"Using agy CLI: {agy_bin}")

    if args.dry_run:
        frame = inject_local_clock(fetch_quota_frame(agy_bin, include_all_models=args.all_models))
        print(json.dumps(frame, indent=2, ensure_ascii=False))
        return 0

    if args.send_cmd:
        port = find_serial_port(args.port)
        if not port:
            log("CH340 serial port not found.")
            return 1
        ser = open_serial(port, args.baud)
        send_frame(ser, {"v": 1, "type": args.send_cmd})
        ser.close()
        return 0

    ser: serial.Serial | None = None
    serial_lock = threading.Lock()
    wake_event = threading.Event()
    pc_sleeping = False
    force_wake_push = False

    def handle_pc_sleep(reason: str) -> None:
        nonlocal pc_sleeping
        if pc_sleeping:
            return
        pc_sleeping = True
        log(f"PC sleep/display-off detected ({reason}) -> sending sleep to ESP32")
        if serial_lock.acquire(timeout=0.8):
            try:
                if ser is not None and ser.is_open:
                    send_frame(ser, {"v": 1, "type": "sleep"})
            except Exception as exc:
                log(f"Sleep send failed: {exc}")
            finally:
                serial_lock.release()
        wake_event.set()

    def handle_pc_wake(reason: str) -> None:
        nonlocal pc_sleeping, force_wake_push
        was_sleeping = pc_sleeping
        pc_sleeping = False
        force_wake_push = True
        if was_sleeping:
            log(f"PC wake/display-on detected ({reason}) -> waking ESP32")
        wake_event.set()

    if not args.once:
        start_windows_power_watcher(handle_pc_sleep, handle_pc_wake)

    last_fetch = 0.0
    last_ping = 0.0
    last_wall_ts = time.time()
    cached_frame: dict[str, Any] | None = None

    while True:
        try:
            now_wall = time.time()
            # Detect wall-clock jump after deep S3 sleep / hibernate
            if now_wall - last_wall_ts > 25.0 and not pc_sleeping:
                log("Wall-clock jump detected after system resume -> waking ESP32")
                force_wake_push = True
            last_wall_ts = now_wall

            if pc_sleeping:
                wake_event.wait(timeout=2.0)
                wake_event.clear()
                continue

            if ser is None or not ser.is_open:
                port = find_serial_port(args.port)
                if not port:
                    log("Waiting for Guition 4848S040 (CH340 serial port)...")
                    if args.once:
                        return 1
                    wake_event.wait(timeout=3.0)
                    wake_event.clear()
                    continue
                log(f"Connecting to {port} @ {args.baud}...")
                with serial_lock:
                    ser = open_serial(port, args.baud)
                time.sleep(2.2)
                log(f"Connected to {port}.")
                last_fetch = 0.0

            if force_wake_push:
                force_wake_push = False
                with serial_lock:
                    if ser is not None and ser.is_open:
                        send_frame(ser, {"v": 1, "type": "wake"})
                last_ping = time.monotonic()
                last_fetch = 0.0  # Also trigger immediate fresh quota fetch

            now = time.monotonic()
            if now - last_fetch >= args.interval or cached_frame is None:
                # Keep ESP32 45s watchdog alive before blocking on `agy usage`
                if now - last_ping >= 8.0 and not args.once:
                    with serial_lock:
                        if ser is not None and ser.is_open:
                            send_frame(ser, {"v": 1, "type": "ping"})
                    last_ping = time.monotonic()

                log("Fetching quota via `agy usage --json`...")
                try:
                    cached_frame = fetch_quota_frame(agy_bin, include_all_models=args.all_models)
                except Exception as exc:
                    cached_frame = {"v": 1, "type": "error", "msg": str(exc)[:90]}

                # Re-check in case PC entered sleep while `agy usage` was running
                if pc_sleeping:
                    continue

                with serial_lock:
                    if ser is not None and ser.is_open:
                        send_frame(ser, cached_frame)
                last_fetch = time.monotonic()
                last_ping = last_fetch
                if cached_frame.get("type") == "quota":
                    summary = ", ".join(
                        f"{it['name']}={it['pct']}%" for it in cached_frame.get("items", [])
                    )
                    log(f"Pushed quota: {summary}")
                else:
                    log(f"Pushed error: {cached_frame.get('msg')}")
                if args.once:
                    with serial_lock:
                        ser.close()
                    return 0

            elif now - last_ping >= HEARTBEAT_SEC:
                with serial_lock:
                    if ser is not None and ser.is_open:
                        send_frame(ser, {"v": 1, "type": "ping"})
                last_ping = time.monotonic()

            wake_event.wait(timeout=1.0)
            wake_event.clear()

        except (serial.SerialException, OSError) as exc:
            log(f"Serial disconnected ({exc}); will auto-reconnect...")
            with serial_lock:
                if ser is not None:
                    try:
                        ser.close()
                    except Exception:
                        pass
                    ser = None
            if args.once:
                return 1
            wake_event.wait(timeout=3.0)
            wake_event.clear()
        except KeyboardInterrupt:
            log("Stopped by user.")
            with serial_lock:
                if ser is not None:
                    try:
                        ser.close()
                    except Exception:
                        pass
            return 0
        except Exception as exc:
            log(f"Unexpected error ({exc}); retrying in 5s...")
            if args.once:
                return 1
            wake_event.wait(timeout=5.0)
            wake_event.clear()


if __name__ == "__main__":
    raise SystemExit(main())
