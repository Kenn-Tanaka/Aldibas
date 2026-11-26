"""Hit-test probe; defaults to a private desktop without injecting input.

Pass --active-desktop to briefly show small, non-activating probe windows on
the current desktop. The caller remains responsible for choosing a safe time.
Pass --test-input with --active-desktop to inject two mouse drags; the cursor
is restored only if it has not moved externally. Pass --modal-owner to introduce an enabled dialog-like
owner for the input window while its own owner remains disabled.
Pass --real-modal with --active-desktop --test-input to use a real DialogBox;
--nested-modal additionally opens and closes a second modal dialog.
--common-dialog exercises a real common file-open dialog and cancels it.
"""
import ctypes as c
from ctypes import wintypes as w
import sys
import os
import time
import struct

u = c.WinDLL('user32', use_last_error=True)
g = c.WinDLL('gdi32', use_last_error=True)
dwm = c.WinDLL('dwmapi', use_last_error=True)
def api(name, restype, *args):
    f = getattr(u, name)
    f.restype, f.argtypes = restype, args
    return f

create_desktop = api('CreateDesktopW', w.HANDLE, w.LPCWSTR, w.LPCWSTR, c.c_void_p, w.DWORD, w.DWORD, c.c_void_p)
set_desktop = api('SetThreadDesktop', w.BOOL, w.HANDLE)
close_desktop = api('CloseDesktop', w.BOOL, w.HANDLE)
create = api('CreateWindowExW', w.HWND, w.DWORD, w.LPCWSTR, w.LPCWSTR, w.DWORD, c.c_int, c.c_int, c.c_int, c.c_int, w.HWND, w.HMENU, w.HINSTANCE, c.c_void_p)
destroy = api('DestroyWindow', w.BOOL, w.HWND)
enable = api('EnableWindow', w.BOOL, w.HWND, w.BOOL)
show = api('ShowWindow', w.BOOL, w.HWND, c.c_int)
set_alpha = api('SetLayeredWindowAttributes', w.BOOL, w.HWND, w.DWORD, w.BYTE, w.DWORD)
window_from = api('WindowFromPoint', w.HWND, w.POINT)
update = api('UpdateWindow', w.BOOL, w.HWND)
redraw = api('RedrawWindow', w.BOOL, w.HWND, c.c_void_p, w.HANDLE, w.UINT)
place = api('SetWindowPos', w.BOOL, w.HWND, w.HWND, c.c_int, c.c_int, c.c_int, c.c_int, w.UINT)
rect_for = api('GetWindowRect', w.BOOL, w.HWND, c.POINTER(w.RECT))
visible = api('IsWindowVisible', w.BOOL, w.HWND)
get_class = api('GetClassNameW', c.c_int, w.HWND, w.LPWSTR, c.c_int)
get_pid = api('GetWindowThreadProcessId', w.DWORD, w.HWND, c.POINTER(w.DWORD))
get_cursor = api('GetCursorPos', w.BOOL, c.POINTER(w.POINT))
set_cursor = api('SetCursorPos', w.BOOL, c.c_int, c.c_int)
capture = api('SetCapture', w.HWND, w.HWND)
get_capture = api('GetCapture', w.HWND)
release_capture = api('ReleaseCapture', w.BOOL)
class MouseInput(c.Structure):
    _fields_ = [('dx', w.LONG), ('dy', w.LONG), ('mouseData', w.DWORD),
                ('dwFlags', w.DWORD), ('time', w.DWORD), ('dwExtraInfo', c.c_size_t)]
class KeyboardInput(c.Structure):
    _fields_ = [('wVk', w.WORD), ('wScan', w.WORD), ('dwFlags', w.DWORD),
                ('time', w.DWORD), ('dwExtraInfo', c.c_size_t)]
class HardwareInput(c.Structure):
    _fields_ = [('uMsg', w.DWORD), ('wParamL', w.WORD), ('wParamH', w.WORD)]
class InputData(c.Union):
    _fields_ = [('mi', MouseInput), ('ki', KeyboardInput), ('hi', HardwareInput)]
class Input(c.Structure):
    _fields_ = [('type', w.DWORD), ('data', InputData)]
send_input = api('SendInput', w.UINT, w.UINT, c.POINTER(Input), c.c_int)

def inject_mouse(flag):
    item = Input(type=0, data=InputData(mi=MouseInput(dwFlags=flag)))
    count = send_input(1, c.byref(item), c.sizeof(item))
    print(f'SendInput flag=0x{flag:04x} accepted={count}')
    if count != 1:
        raise RuntimeError(f'SendInput failed, Windows error {c.get_last_error()}')
key_state = api('GetAsyncKeyState', c.c_short, c.c_int)
peek = api('PeekMessageW', w.BOOL, c.POINTER(w.MSG), w.HWND, w.UINT, w.UINT, w.UINT)
translate = api('TranslateMessage', w.BOOL, c.POINTER(w.MSG))
dispatch = api('DispatchMessageW', c.c_ssize_t, c.POINTER(w.MSG))
subclass_proc = c.WINFUNCTYPE(c.c_ssize_t, w.HWND, w.UINT, w.WPARAM, w.LPARAM, c.c_size_t, c.c_size_t)
comctl = c.WinDLL('comctl32', use_last_error=True)
comctl.SetWindowSubclass.argtypes = [w.HWND, subclass_proc, c.c_size_t, c.c_size_t]
comctl.SetWindowSubclass.restype = w.BOOL
comctl.RemoveWindowSubclass.argtypes = [w.HWND, subclass_proc, c.c_size_t]
comctl.RemoveWindowSubclass.restype = w.BOOL
comctl.DefSubclassProc.argtypes = [w.HWND, w.UINT, w.WPARAM, w.LPARAM]
comctl.DefSubclassProc.restype = c.c_ssize_t
get_dc = api('GetDC', w.HDC, w.HWND)
release_dc = api('ReleaseDC', c.c_int, w.HWND, w.HDC)
get_pixel = g.GetPixel
get_pixel.restype, get_pixel.argtypes = w.DWORD, [w.HDC, c.c_int, c.c_int]
dwm.DwmFlush.restype, dwm.DwmFlush.argtypes = c.c_long, []

def screen_pixel(point):
    if dwm.DwmFlush() < 0:
        raise RuntimeError('DwmFlush failed')
    dc = check(get_dc(None), 'GetDC')
    try:
        value = get_pixel(dc, point.x, point.y)
        if value == 0xffffffff:
            raise RuntimeError('GetPixel failed')
        return value
    finally:
        release_dc(None, dc)

def check(value, what):
    if not value:
        raise c.WinError(c.get_last_error(), what)
    return value

active = '--active-desktop' in sys.argv
measure_pixels = '--measure-pixels' in sys.argv
test_input = '--test-input' in sys.argv
modal_owner = '--modal-owner' in sys.argv
guard_probe = '--guard-probe' in sys.argv
real_modal = '--real-modal' in sys.argv
nested_modal = '--nested-modal' in sys.argv
common_dialog = '--common-dialog' in sys.argv
if nested_modal and not real_modal:
    sys.exit('--nested-modal requires --real-modal')
if common_dialog and not real_modal:
    sys.exit('--common-dialog requires --real-modal')
if real_modal and (not active or not test_input):
    sys.exit('--real-modal requires --active-desktop --test-input')
if guard_probe and not modal_owner:
    sys.exit('--guard-probe requires --modal-owner')
if (measure_pixels or test_input) and not active:
    sys.exit('--measure-pixels and --test-input require --active-desktop')
if not active:
    desktop = create_desktop('AldibasCompositeHitProbe', None, None, 0, 0x10000000, None)
    if not desktop:
        print('SKIP: CreateDesktopW failed:', c.get_last_error())
        sys.exit(2)
    if not set_desktop(desktop):
        print('SKIP: SetThreadDesktop failed:', c.get_last_error())
        close_desktop(desktop)
        sys.exit(2)

windows = []
try:
    # Separate top-level windows reproduce the disabled owner and enabled input layer.
    owner = check(create(0x08000080, 'STATIC', 'owner', 0x80000000, 50, 50, 80, 80, None, None, None, None), 'owner')
    windows.append(owner)
    child = check(create(0, 'STATIC', 'canvas', 0x40000106, 0, 0, 80, 80, owner, None, None, None), 'child')
    show(owner, 4); show(child, 5); update(owner)
    if active:
        check(place(owner, w.HWND(-1), 0, 0, 0, 0, 0x0013), 'topmost owner')
    bounds = w.RECT(); check(rect_for(owner, c.byref(bounds)), 'owner rect')
    print('owner rect:', bounds.left, bounds.top, bounds.right, bounds.bottom, 'visible:', bool(visible(owner)))
    point = w.POINT(80, 80)
    base_hit = window_from(point)
    print('enabled-owner hit:', 'canvas' if base_hit == child else 'other')
    if base_hit != child:
        print('INCONCLUSIVE: base window was obscured; stopping before pixel measurement or input')
        sys.exit(3)
    if real_modal:
        if key_state(0x01) & 0x8000:
            print('SKIP: left mouse button is already held'); sys.exit(3)
        dialog_proc = c.WINFUNCTYPE(c.c_ssize_t, w.HWND, w.UINT, w.WPARAM, w.LPARAM)
        dialog_box = api('DialogBoxIndirectParamW', c.c_ssize_t, w.HINSTANCE, c.c_void_p, w.HWND, dialog_proc, w.LPARAM)
        end_dialog = api('EndDialog', w.BOOL, w.HWND, c.c_ssize_t)
        set_timer = api('SetTimer', c.c_size_t, w.HWND, c.c_size_t, w.UINT, c.c_void_p)
        kill_timer = api('KillTimer', w.BOOL, w.HWND, c.c_size_t)
        is_enabled = api('IsWindowEnabled', w.BOOL, w.HWND)
        get_foreground = api('GetForegroundWindow', w.HWND)
        set_foreground = api('SetForegroundWindow', w.BOOL, w.HWND)
        get_parent = api('GetParent', w.HWND, w.HWND)
        last_popup = api('GetLastActivePopup', w.HWND, w.HWND)
        post = api('PostMessageW', w.BOOL, w.HWND, w.UINT, w.WPARAM, w.LPARAM)
        k = c.WinDLL('kernel32', use_last_error=True)
        k.GetModuleHandleW.argtypes = [w.LPCWSTR]; k.GetModuleHandleW.restype = w.HINSTANCE
        previous_foreground = get_foreground()
        original = w.POINT(); check(get_cursor(c.byref(original)), 'GetCursorPos')
        state = {'dialog': None, 'input': None, 'step': 0, 'pressed': False, 'events': [], 'error': None}
        @subclass_proc
        def modal_input(hwnd, msg, wp, lp, _id, _data):
            if msg in (0x0201, 0x0203):
                capture(hwnd); state['events'].append(('down', get_capture() == hwnd)); return 0
            if msg == 0x0202:
                state['events'].append(('up', get_capture() == hwnd)); release_capture(); return 0
            if msg == 0x0200 and get_capture() == hwnd:
                state['events'].append(('move', True)); return 0
            return comctl.DefSubclassProc(hwnd, msg, wp, lp)
        @dialog_proc
        def modal_dialog(hwnd, msg, wp, lp):
            try:
                if msg == 0x0110:  # WM_INITDIALOG
                    state['dialog'] = hwnd
                    if is_enabled(owner):
                        raise RuntimeError('DialogBox did not disable its owner')
                    check(place(hwnd, w.HWND(-1), 200, 50, 120, 80, 0x0010), 'place dialog')
                    target = check(create(0x08200080, 'STATIC', 'input-only', 0x80000104,
                                          50, 50, 80, 80, hwnd, None, None, None), 'input-only')
                    state['input'] = target
                    check(comctl.SetWindowSubclass(target, modal_input, 1, 0), 'subclass')
                    show(target, 4)
                    check(place(target, w.HWND(-1), 0, 0, 0, 0, 0x0013), 'topmost input-only')
                    check(set_timer(hwnd, 1, 150, None), 'SetTimer')
                    return 1
                if msg == 0x0113 and wp == 1:  # WM_TIMER
                    step = state['step']; state['step'] += 1
                    target = state['input']
                    if step in (0, 3):
                        check(set_cursor(80, 80), 'SetCursorPos')
                        actual = w.POINT(); check(get_cursor(c.byref(actual)), 'GetCursorPos')
                        if (actual.x, actual.y) != (80, 80) or window_from(actual) != target or (key_state(1) & 0x8000):
                            raise RuntimeError('cursor, input target or button state changed; input cancelled')
                        inject_mouse(0x0002); state['pressed'] = True
                    elif step in (1, 4):
                        check(set_cursor(90, 90), 'SetCursorPos')
                    elif step in (2, 5):
                        inject_mouse(0x0004); state['pressed'] = False
                    else:
                        kill_timer(hwnd, 1)
                        print('real modal owner enabled:', bool(is_enabled(owner)))
                        print('real modal input events:', state['events'])
                        names = [name for name, ok in state['events'] if ok]
                        ok = (not is_enabled(owner) and names.count('down') == 2 and names.count('up') == 2
                              and names.count('move') >= 2
                              and all(ok for name, ok in state['events'] if name in ('down', 'up')))
                        if nested_modal and ok:
                            show(target, 0)
                            nested_error = []
                            @dialog_proc
                            def nested_dialog(nested, nested_msg, nested_wp, nested_lp):
                                if nested_msg == 0x0110:
                                    if is_enabled(hwnd) or visible(target) or window_from(w.POINT(80, 80)) == target:
                                        nested_error.append('outer dialog or input target not suppressed')
                                    if not set_timer(nested, 2, 100, None):
                                        nested_error.append('nested timer creation failed')
                                        end_dialog(nested, 0)
                                    return 1
                                if nested_msg == 0x0113 and nested_wp == 2:
                                    kill_timer(nested, 2); end_dialog(nested, 1); return 1
                                return 0
                            nested_template = c.create_string_buffer(struct.pack('<IIHhhhhHHH', 0x90c80080, 0, 0, 0, 0, 80, 80, 0, 0, 0))
                            nested_result = dialog_box(k.GetModuleHandleW(None), c.addressof(nested_template), hwnd, nested_dialog, 0)
                            show(target, 4)
                            restored = bool(is_enabled(hwnd)) and window_from(w.POINT(80, 80)) == target
                            print('nested modal:', nested_result, 'errors:', nested_error, 'outer/input restored:', restored)
                            ok = nested_result == 1 and not nested_error and restored
                        if common_dialog and ok:
                            show(target, 0)
                            common_errors = []
                            hook_calls = []
                            hook_type = c.WINFUNCTYPE(c.c_size_t, w.HWND, w.UINT, w.WPARAM, w.LPARAM)
                            class OpenFileName(c.Structure):
                                _fields_ = [('size', w.DWORD), ('owner', w.HWND), ('instance', w.HINSTANCE),
                                    ('filter', w.LPCWSTR), ('customFilter', w.LPWSTR), ('maxCustomFilter', w.DWORD),
                                    ('filterIndex', w.DWORD), ('file', w.LPWSTR), ('maxFile', w.DWORD),
                                    ('fileTitle', w.LPWSTR), ('maxFileTitle', w.DWORD), ('initialDir', w.LPCWSTR),
                                    ('title', w.LPCWSTR), ('flags', w.DWORD), ('fileOffset', w.WORD),
                                    ('extensionOffset', w.WORD), ('defaultExt', w.LPCWSTR), ('customData', w.LPARAM),
                                    ('hook', hook_type), ('template', w.LPCWSTR), ('reserved', c.c_void_p),
                                    ('reservedDword', w.DWORD), ('flagsEx', w.DWORD)]
                            @hook_type
                            def common_hook(hook, hook_msg, _hook_wp, _hook_lp):
                                if hook_msg == 0x0110:
                                    hook_calls.append(1)
                                    if is_enabled(hwnd) or visible(target) or window_from(w.POINT(80, 80)) == target:
                                        common_errors.append('outer dialog or input target not suppressed')
                                    parent = get_parent(hook)
                                    if not parent or not post(parent, 0x0111, 2, 0):
                                        common_errors.append('could not post cancel')
                                return 0
                            file_buffer = c.create_unicode_buffer(32768)
                            ofn = OpenFileName(size=c.sizeof(OpenFileName), owner=hwnd,
                                               instance=k.GetModuleHandleW(None), file=c.cast(file_buffer, w.LPWSTR),
                                               maxFile=len(file_buffer), flags=0x00080028, hook=common_hook)
                            comdlg = c.WinDLL('comdlg32', use_last_error=True)
                            comdlg.GetOpenFileNameW.argtypes = [c.POINTER(OpenFileName)]
                            comdlg.GetOpenFileNameW.restype = w.BOOL
                            comdlg.CommDlgExtendedError.restype = w.DWORD
                            check(set_timer(hwnd, 3, 3000, None), 'common dialog watchdog')
                            try:
                                selected = bool(comdlg.GetOpenFileNameW(c.byref(ofn)))
                                error = comdlg.CommDlgExtendedError()
                            finally:
                                kill_timer(hwnd, 3); show(target, 4)
                            restored = bool(is_enabled(hwnd)) and window_from(w.POINT(80, 80)) == target
                            print('common open cancelled:', not selected, 'error:', error,
                                  'hook calls:', len(hook_calls), 'errors:', common_errors, 'outer/input restored:', restored)
                            ok = not selected and error == 0 and bool(hook_calls) and not common_errors and restored
                        end_dialog(hwnd, 1 if ok else 0)
                    return 1
                if msg == 0x0113 and wp == 3:
                    kill_timer(hwnd, 3)
                    popup = last_popup(hwnd)
                    if popup and popup != hwnd:
                        post(popup, 0x0010, 0, 0)
                    return 1
            except BaseException as ex:
                state['error'] = str(ex)
                end_dialog(hwnd, 0)
                return 1
            return 0
        template = c.create_string_buffer(struct.pack('<IIHhhhhHHH', 0x90c80080, 0, 0, 0, 0, 80, 80, 0, 0, 0))
        try:
            result = dialog_box(k.GetModuleHandleW(None), c.addressof(template), owner, modal_dialog, 0)
            print('real modal result:', result, 'error:', state['error'])
            print('owner restored:', bool(is_enabled(owner)))
            if result != 1 or not is_enabled(owner):
                sys.exit(3)
        finally:
            if state['pressed']:
                try: inject_mouse(0x0004)
                except RuntimeError as ex: print('FAILED to release injected button:', ex)
            if get_capture() == state['input']: release_capture()
            if state['input']:
                comctl.RemoveWindowSubclass(state['input'], modal_input, 1)
                destroy(state['input'])
            current = w.POINT()
            if get_cursor(c.byref(current)) and (current.x, current.y) in ((80, 80), (90, 90)):
                set_cursor(original.x, original.y)
            if get_foreground() in (state['dialog'], owner) and previous_foreground:
                set_foreground(previous_foreground)
        sys.exit(0)
    baseline = screen_pixel(point) if measure_pixels else None
    if measure_pixels:
        print(f'baseline pixel: 0x{baseline:06x}')
    enable(owner, False)
    print('disabled-owner hit:', 'canvas' if window_from(point) == child else 'other')
    overlay = check(create(0x08080080, 'STATIC', 'overlay', 0x80000104, 50, 50, 80, 80, None, None, None, None), 'overlay')
    windows.append(overlay)
    print('probe pid:', os.getpid(), 'owner:', owner, 'child:', child, 'overlay:', overlay)
    measured = {}
    for alpha in (0, 1, 255):
        check(set_alpha(overlay, 0, alpha, 2), 'SetLayeredWindowAttributes')
        show(overlay, 4); update(overlay)
        if active:
            check(place(overlay, w.HWND(-1), 0, 0, 0, 0, 0x0013), 'topmost overlay')
        check(redraw(overlay, None, None, 0x0105), 'redraw overlay')
        bounds = w.RECT(); check(rect_for(overlay, c.byref(bounds)), 'overlay rect')
        hit = window_from(point)
        print(f'alpha={alpha} hit:', 'overlay' if hit == overlay else 'other', 'visible:', bool(visible(overlay)), 'handle:', hit)
        if measure_pixels:
            measured[alpha] = screen_pixel(point)
            print(f'alpha={alpha} pixel: 0x{measured[alpha]:06x}')
    if hit != overlay:
        name = c.create_unicode_buffer(128); pid = w.DWORD()
        if hit:
            get_class(hit, name, len(name)); get_pid(hit, c.byref(pid))
            print('actual hit class:', name.value, 'pid:', pid.value)
        print('INCONCLUSIVE: opaque control was not hit on this desktop')
        sys.exit(3)
    if measure_pixels and (baseline != 0xffffff or measured[255] == baseline):
        print('INCONCLUSIVE: pixel controls did not show a white base and a different opaque overlay')
        sys.exit(3)
    check(destroy(overlay), 'destroy layered overlay')
    windows.remove(overlay)
    if measure_pixels:
        restored = screen_pixel(point)
        print(f'after layered destroy pixel: 0x{restored:06x}')
        if restored != baseline:
            print('INCONCLUSIVE: base did not recover after layered overlay')
            sys.exit(3)
    dialog = None
    if modal_owner:
        dialog = check(create(0x08000080, 'STATIC', 'dialog', 0x80000106,
                              160, 50, 80, 80, owner, None, None, None), 'dialog')
        windows.append(dialog)
        show(dialog, 4); update(dialog)
        is_enabled = api('IsWindowEnabled', w.BOOL, w.HWND)
        print('dialog enabled:', bool(is_enabled(dialog)), 'owner enabled:', bool(is_enabled(owner)))
        if not is_enabled(dialog) or is_enabled(owner):
            print('INCONCLUSIVE: unexpected modal owner state')
            sys.exit(3)
    no_redirect = check(create(0x08200080, 'STATIC', 'input-only', 0x80000104,
                               50, 50, 80, 80, dialog, None, None, None), 'input-only')
    windows.append(no_redirect)
    show(no_redirect, 4)
    if active:
        check(place(no_redirect, w.HWND(-1), 0, 0, 0, 0, 0x0013), 'topmost input-only')
    check(redraw(no_redirect, None, None, 0x0105), 'redraw input-only')
    hit = window_from(point)
    print('no-redirection hit:', 'input-only' if hit == no_redirect else 'other')
    if measure_pixels:
        pixel = screen_pixel(point)
        print(f'no-redirection pixel: 0x{pixel:06x}')
        print('pixel equals baseline:', pixel == baseline)
    if hit != no_redirect:
        print('INCONCLUSIVE: input-only window was not hit')
        sys.exit(3)
    if guard_probe:
        rect_region = g.CreateRectRgn
        rect_region.argtypes = [c.c_int, c.c_int, c.c_int, c.c_int]
        rect_region.restype = w.HANDLE
        combine = g.CombineRgn
        combine.argtypes = [w.HANDLE, w.HANDLE, w.HANDLE, c.c_int]
        combine.restype = c.c_int
        delete = g.DeleteObject
        delete.argtypes = [w.HANDLE]; delete.restype = w.BOOL
        set_region = api('SetWindowRgn', c.c_int, w.HWND, w.HANDLE, w.BOOL)
        check(place(dialog, None, 70, 70, 0, 0, 0x0015), 'move dialog')
        overlapping = window_from(point)
        print('overlap before clipping:', 'input-only' if overlapping == no_redirect else 'dialog' if overlapping == dialog else 'other')
        outer = check(rect_region(0, 0, 80, 80), 'outer region')
        cutout = check(rect_region(20, 20, 100, 100), 'dialog cutout')
        clipped = check(rect_region(0, 0, 0, 0), 'clipped region')
        try:
            if combine(clipped, outer, cutout, 4) == 0:
                raise RuntimeError('CombineRgn failed')
            check(set_region(no_redirect, clipped, True), 'SetWindowRgn')
            clipped = None  # Windows owns the successfully installed region.
        finally:
            delete(outer); delete(cutout)
            if clipped:
                delete(clipped)
        overlap_hit = window_from(point)
        outside_hit = window_from(w.POINT(55, 55))
        print('overlap after clipping:', 'dialog' if overlap_hit == dialog else 'other')
        print('outside cutout:', 'input-only' if outside_hit == no_redirect else 'other')
        enable(dialog, False)
        unguarded = window_from(w.POINT(55, 55))
        print('dialog disabled; input window hit:', unguarded == no_redirect)
        enable(no_redirect, False)
        disabled_hit = window_from(w.POINT(55, 55))
        print('dialog and input window disabled; input window hit:', disabled_hit == no_redirect)
        show(no_redirect, 0)
        hidden_hit = window_from(w.POINT(55, 55))
        print('dialog disabled and input window hidden; input window hit:', hidden_hit == no_redirect)
        enable(no_redirect, True); enable(dialog, True); show(no_redirect, 4)
        if overlap_hit != dialog or outside_hit != no_redirect or hidden_hit == no_redirect:
            print('INCONCLUSIVE: expected clipping or disabled-input control did not hold')
            sys.exit(3)
    if test_input:
        if key_state(0x01) & 0x8000:
            print('SKIP: left mouse button is already held')
            sys.exit(3)
        events = []
        @subclass_proc
        def on_input(hwnd, msg, wp, lp, _id, _data):
            if msg in (0x0201, 0x0203):
                capture(hwnd)
                events.append(('double-down' if msg == 0x0203 else 'down', get_capture() == hwnd))
                return 0
            if msg == 0x0202:
                events.append(('up', get_capture() == hwnd))
                release_capture()
                return 0
            if msg == 0x0200 and get_capture() == hwnd:
                events.append(('move', True))
                return 0
            return comctl.DefSubclassProc(hwnd, msg, wp, lp)
        check(comctl.SetWindowSubclass(no_redirect, on_input, 1, 0), 'subclass')
        original = w.POINT(); check(get_cursor(c.byref(original)), 'GetCursorPos')
        def pump():
            end = time.monotonic() + 0.08
            message = w.MSG()
            while time.monotonic() < end:
                while peek(c.byref(message), None, 0, 0, 1):
                    translate(c.byref(message)); dispatch(c.byref(message))
                time.sleep(0.002)
        pressed = False
        try:
            for iteration in range(2):
                first_event = len(events)
                check(set_cursor(80, 80), 'SetCursorPos'); pump()
                actual = w.POINT(); check(get_cursor(c.byref(actual)), 'GetCursorPos')
                if actual.x != 80 or actual.y != 80 or window_from(actual) != no_redirect:
                    raise RuntimeError('cursor or input target changed; mouse click cancelled')
                if key_state(0x01) & 0x8000:
                    raise RuntimeError('left mouse button was pressed externally; mouse click cancelled')
                inject_mouse(0x0002); pressed = True; pump()
                check(set_cursor(90, 90), 'SetCursorPos'); pump()
                inject_mouse(0x0004); pressed = False; pump()
                print(f'drag {iteration + 1} events:', events[first_event:])
            print('OS-input events:', events)
            if sum(name in ('down', 'double-down') for name, _ in events) != 2 or sum(name == 'up' for name, _ in events) != 2:
                print('INCONCLUSIVE: expected two complete drags')
                sys.exit(3)
            if not all(ok for name, ok in events if name in ('down', 'double-down', 'up')) or not any(name == 'move' for name, _ in events):
                print('INCONCLUSIVE: capture or drag motion was not confirmed')
                sys.exit(3)
        finally:
            if pressed:
                try:
                    inject_mouse(0x0004)
                except RuntimeError as ex:
                    print('FAILED to release injected button:', ex)
            if get_capture() == no_redirect:
                release_capture()
            current = w.POINT()
            if get_cursor(c.byref(current)) and (current.x, current.y) in ((80, 80), (90, 90)):
                set_cursor(original.x, original.y)
            else:
                print('cursor changed externally; leaving its position unchanged')
            comctl.RemoveWindowSubclass(no_redirect, on_input, 1)
finally:
    for hwnd in reversed(windows):
        destroy(hwnd)
    # The process exits immediately; Windows releases its desktop association.
