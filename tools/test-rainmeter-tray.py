"""Check the real Shell tray registration of private and ordinary Rainmeter workers."""
import argparse
import ctypes as C
from ctypes import wintypes as W
from pathlib import Path
import subprocess
import time
import uuid


class IconId(C.Structure):
    _fields_ = [('cbSize', W.DWORD), ('hWnd', W.HWND), ('uID', W.UINT), ('guid', C.c_byte * 16)]


class IconData(C.Structure):
    _fields_ = [('cbSize', W.DWORD), ('hWnd', W.HWND), ('uID', W.UINT), ('uFlags', W.UINT),
               ('uCallbackMessage', W.UINT), ('hIcon', W.HICON), ('szTip', W.WCHAR * 128),
               ('dwState', W.DWORD), ('dwStateMask', W.DWORD), ('szInfo', W.WCHAR * 256),
               ('uVersion', W.UINT), ('szInfoTitle', W.WCHAR * 64), ('dwInfoFlags', W.DWORD),
               ('guid', C.c_byte * 16), ('hBalloonIcon', W.HICON)]


user = C.WinDLL('user32', use_last_error=True)
shell = C.WinDLL('shell32', use_last_error=True)
callback = C.WINFUNCTYPE(W.BOOL, W.HWND, W.LPARAM)
user.EnumWindows.argtypes = [callback, W.LPARAM]
user.GetWindowThreadProcessId.argtypes = [W.HWND, C.POINTER(W.DWORD)]
user.GetClassNameW.argtypes = [W.HWND, W.LPWSTR, C.c_int]
shell.Shell_NotifyIconGetRect.argtypes = [C.POINTER(IconId), C.POINTER(W.RECT)]
shell.Shell_NotifyIconGetRect.restype = C.c_long
shell.Shell_NotifyIconW.argtypes = [W.DWORD, C.POINTER(IconData)]


def tray_window(pid):
    windows = []

    @callback
    def visit(window, _):
        owner = W.DWORD()
        user.GetWindowThreadProcessId(window, C.byref(owner))
        if owner.value == pid:
            name = C.create_unicode_buffer(128)
            user.GetClassNameW(window, name, len(name))
            if name.value == 'RainmeterTrayClass':
                windows.append(window)
        return True

    user.EnumWindows(visit, 0)
    return windows[0] if windows else None


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--engine', type=Path, required=True)
    parser.add_argument('--work', type=Path, required=True)
    args = parser.parse_args()
    work = args.work.resolve()
    work.mkdir(parents=True, exist_ok=False)
    (work / 'Skins').mkdir()
    for private in (True, True, True, False):
        settings = work / (str(uuid.uuid4()) + '.ini')
        marker = 'VesperFramePrefix=' + str(uuid.uuid4()) + '\n' if private else ''
        settings.write_text('[Rainmeter]\n' + marker + 'SkinPath=' + str(work / 'Skins') +
                            '\\\nTrayIcon=0\nDisableVersionCheck=1\nDisableAutoUpdate=1\n', encoding='utf-16')
        process = subprocess.Popen([str(args.engine.resolve()), str(settings)], cwd=args.engine.resolve().parent)
        window = None
        registered = False
        try:
            began = time.monotonic()
            while time.monotonic() - began < 3:
                if process.poll() is not None:
                    raise AssertionError('Engine unexpectedly exited: ' + str(process.returncode))
                window = window or tray_window(process.pid)
                if window:
                    identity = IconId(C.sizeof(IconId), window, 100)
                    rect = W.RECT()
                    registered |= shell.Shell_NotifyIconGetRect(C.byref(identity), C.byref(rect)) >= 0
                time.sleep(0.025)
            assert window, 'Engine did not create its tray command window'
            print(f'private={private} pid={process.pid} icon_registered={registered}', flush=True)
            assert registered != private, 'Private worker registered a tray icon' if private else 'Ordinary engine icon control failed'
        finally:
            # Remove only this test process's icon before forcing a stop, including on old-code failure.
            if window:
                identity = IconData(C.sizeof(IconData), window, 100)
                shell.Shell_NotifyIconW(2, C.byref(identity))
            process.kill()
            process.wait(timeout=5)
    print('PASS: private workers never register an icon; ordinary-engine control still registers one')


if __name__ == '__main__':
    main()
