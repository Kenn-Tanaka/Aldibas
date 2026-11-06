"""Warm, hidden HWND/Working Set reference; not the specified cold-start benchmark.

Only processes started by this probe are terminated. No image or settings are saved.
Usage: python measure_startup.py previous.exe candidate.exe output.json
"""
import ctypes as C
from ctypes import wintypes as W
import hashlib
import json
from pathlib import Path
import subprocess
import sys
import time

user = C.WinDLL("user32", use_last_error=True)
kernel = C.WinDLL("kernel32", use_last_error=True)
psapi = C.WinDLL("psapi", use_last_error=True)
callback = C.WINFUNCTYPE(W.BOOL, W.HWND, W.LPARAM)
user.GetWindowThreadProcessId.argtypes = [W.HWND, C.POINTER(W.DWORD)]
user.GetClassNameW.argtypes = [W.HWND, W.LPWSTR, C.c_int]
user.EnumWindows.argtypes = [callback, W.LPARAM]
class Memory(C.Structure):
    _fields_ = [("cb", W.DWORD), ("PageFaultCount", W.DWORD)] + [
        (n, C.c_size_t) for n in ("PeakWorkingSetSize", "WorkingSetSize",
        "QuotaPeakPagedPoolUsage", "QuotaPagedPoolUsage", "QuotaPeakNonPagedPoolUsage",
        "QuotaNonPagedPoolUsage", "PagefileUsage", "PeakPagefileUsage", "PrivateUsage")]
psapi.GetProcessMemoryInfo.argtypes = [W.HANDLE, C.POINTER(Memory), W.DWORD]
results = []
for path in sys.argv[1:3]:
    executable = Path(path).resolve()
    runs = []
    for _ in range(5):
        startup = subprocess.STARTUPINFO()
        startup.dwFlags = subprocess.STARTF_USESHOWWINDOW
        startup.wShowWindow = 0
        start = time.perf_counter()
        process = subprocess.Popen([str(executable)], startupinfo=startup)
        try:
            found = []
            @callback
            def visit(hwnd, _):
                pid = W.DWORD()
                user.GetWindowThreadProcessId(hwnd, C.byref(pid))
                name = C.create_unicode_buffer(128)
                user.GetClassNameW(hwnd, name, 128)
                if pid.value == process.pid and name.value == "Aldibas.Frame":
                    found.append(hwnd)
                    return False
                return True
            while not found:
                user.EnumWindows(visit, 0)
                if process.poll() is not None or time.perf_counter()-start > 10:
                    raise RuntimeError("candidate did not create its frame")
                if not found:
                    time.sleep(.001)
            elapsed = (time.perf_counter()-start)*1000
            time.sleep(5)
            memory = Memory()
            memory.cb = C.sizeof(memory)
            if not psapi.GetProcessMemoryInfo(W.HANDLE(int(process._handle)), C.byref(memory), memory.cb):
                raise C.WinError(C.get_last_error())
            runs.append(dict(hwnd_ms=elapsed, working_set=memory.WorkingSetSize,
                             private_bytes=memory.PrivateUsage))
        finally:
            process.terminate()
            process.wait(timeout=10)
    results.append(dict(file=str(executable), bytes=executable.stat().st_size,
                        sha256=hashlib.sha256(executable.read_bytes()).hexdigest(), runs=runs))
Path(sys.argv[3]).write_text(json.dumps(results, indent=2), encoding="utf-8")
print(json.dumps(results, indent=2))
