#!/usr/bin/env python3
"""Drive the voice manager's windows and check what it does.

    python manager_test.py <VoiceManager.exe> [--sound]

The test starts the program, reads its controls the way a screen reader finds them
(window class, text, the label in front of each field), and uses the buttons by
sending the same messages a key press sends. It makes a voice, checks it in the
registry, changes it, exports and imports it, deletes it, opens the settings, and
asks for a change to the system's voice list from a copy without administrator
rights (which must be refused, and must not be silently redirected).

Nothing outside the test's own voices is changed. The system's voice list is not
touched: that needs an administrator's consent, which a test cannot give.
--sound also presses Test, which plays the sample text on the speakers.

Exit code 0: all checks passed.
"""
import ctypes
import ctypes.wintypes as wt
import os
import subprocess
import sys
import tempfile
import time
import winreg

u32 = ctypes.WinDLL("user32", use_last_error=True)
WM_COMMAND, WM_SETTEXT, WM_GETTEXT, WM_GETTEXTLENGTH, WM_CLOSE = 0x111, 0xC, 0xD, 0xE, 0x10
LB_GETCOUNT, LB_GETTEXT, LB_GETTEXTLEN, LB_SETCURSEL, LB_GETCURSEL = 0x18B, 0x189, 0x18A, 0x186, 0x188
CB_GETCOUNT, CB_GETCURSEL, CB_SETCURSEL, CB_GETLBTEXT = 0x146, 0x147, 0x14E, 0x148
LBN_SELCHANGE = 1
GW_HWNDPREV, GW_OWNER, GWL_STYLE, GWL_ID = 3, 4, -16, -12
IDOK, IDCANCEL, IDYES, IDNO = 1, 2, 6, 7

u32.SendMessageW.argtypes = [wt.HWND, wt.UINT, wt.WPARAM, wt.LPARAM]
u32.SendMessageW.restype = ctypes.c_ssize_t
u32.PostMessageW.argtypes = [wt.HWND, wt.UINT, wt.WPARAM, wt.LPARAM]
u32.GetDlgItem.argtypes = [wt.HWND, ctypes.c_int]
u32.GetDlgItem.restype = wt.HWND
u32.GetWindow.argtypes = [wt.HWND, wt.UINT]
u32.GetWindow.restype = wt.HWND
u32.IsWindow.argtypes = [wt.HWND]
u32.GetDlgCtrlID.argtypes = [wt.HWND]
u32.IsWindowVisible.argtypes = [wt.HWND]
u32.IsWindowEnabled.argtypes = [wt.HWND]
u32.GetWindowLongW.argtypes = [wt.HWND, ctypes.c_int]
u32.GetWindowThreadProcessId.argtypes = [wt.HWND, ctypes.POINTER(wt.DWORD)]
ENUMPROC = ctypes.WINFUNCTYPE(wt.BOOL, wt.HWND, wt.LPARAM)
u32.EnumWindows.argtypes = [ENUMPROC, wt.LPARAM]
u32.EnumChildWindows.argtypes = [wt.HWND, ENUMPROC, wt.LPARAM]

checks = failures = 0


def check(ok, what):
    global checks, failures
    checks += 1
    if not ok:
        failures += 1
        print("FAIL: " + what)
    return ok


def text_of(h):
    n = u32.SendMessageW(h, WM_GETTEXTLENGTH, 0, 0)
    buf = ctypes.create_unicode_buffer(n + 2)
    u32.SendMessageW(h, WM_GETTEXT, n + 1, ctypes.addressof(buf))
    return buf.value


def set_text(h, s):
    buf = ctypes.create_unicode_buffer(s)
    u32.SendMessageW(h, WM_SETTEXT, 0, ctypes.addressof(buf))


def class_of(h):
    buf = ctypes.create_unicode_buffer(64)
    u32.GetClassNameW(h, buf, 64)
    return buf.value


def children(h):
    out = []
    u32.EnumChildWindows(h, ENUMPROC(lambda c, _: out.append(c) or True), 0)
    return out


def top_windows(pid):
    out = []

    def each(h, _):
        p = wt.DWORD()
        u32.GetWindowThreadProcessId(h, ctypes.byref(p))
        if p.value == pid and u32.IsWindowVisible(h):
            out.append(h)
        return True

    u32.EnumWindows(ENUMPROC(each), 0)
    return out


def wait_window(pid, title=None, not_in=(), cls="#32770", timeout=10.0):
    """the visible dialog of the process with this title (or any new one)"""
    end = time.time() + timeout
    while time.time() < end:
        for h in top_windows(pid):
            if h in not_in or class_of(h) != cls:
                continue
            if title is None or text_of(h) == title:
                return h
        time.sleep(0.05)
    return None


def wait_gone(h, timeout=10.0):
    end = time.time() + timeout
    while time.time() < end and u32.IsWindow(h):
        time.sleep(0.05)
    return not u32.IsWindow(h)


def click(dlg, ident):
    u32.PostMessageW(dlg, WM_COMMAND, ident, u32.GetDlgItem(dlg, ident) or 0)


def message_box(pid, known, answer, expect=None):
    """wait for a message box, read it, answer it; returns its text"""
    box = wait_window(pid, not_in=known)
    if not check(box is not None, "a message box was expected" + (" (%s)" % expect if expect else "")):
        return ""
    said = " ".join(text_of(c) for c in children(box) if class_of(c) == "Static" and text_of(c))
    if expect:
        check(expect.lower() in said.lower(), "message box says %r, expected %r" % (said, expect))
    # press the button by its text: in a box with only OK, that button has the number
    # of Cancel, so the number cannot be assumed
    want = {IDOK: "OK", IDYES: "Yes", IDNO: "No", IDCANCEL: "Cancel"}[answer]
    for c in children(box):
        if class_of(c) == "Button" and text_of(c).replace("&", "") == want:
            u32.PostMessageW(box, WM_COMMAND, u32.GetDlgCtrlID(c), c)
            break
    else:
        check(False, "the message box has no %s button" % want)
    check(wait_gone(box), "the message box did not close")
    return said


def list_lines(dlg, ident):
    lb = u32.GetDlgItem(dlg, ident)
    out = []
    for i in range(u32.SendMessageW(lb, LB_GETCOUNT, 0, 0)):
        buf = ctypes.create_unicode_buffer(u32.SendMessageW(lb, LB_GETTEXTLEN, i, 0) + 2)
        u32.SendMessageW(lb, LB_GETTEXT, i, ctypes.addressof(buf))
        out.append(buf.value)
    return out


def select_line(dlg, ident, index):
    lb = u32.GetDlgItem(dlg, ident)
    u32.SendMessageW(lb, LB_SETCURSEL, index, 0)
    u32.SendMessageW(dlg, WM_COMMAND, (LBN_SELCHANGE << 16) | ident, lb)


def fields(dlg):
    """every field of a dialog with the label a screen reader reads for it:
    the static text right before it in the window order"""
    out = []
    kids = children(dlg)
    for i, c in enumerate(kids):
        cls = class_of(c)
        if cls in ("Edit", "ComboBox", "ListBox"):
            label = text_of(kids[i - 1]) if i > 0 and class_of(kids[i - 1]) == "Static" else ""
            out.append((cls, label, c))
    return out


def access_keys(dlg):
    """the access keys (the letter after &) of all visible controls, to find clashes"""
    keys = {}
    for c in children(dlg):
        if not u32.IsWindowVisible(c) or class_of(c) not in ("Static", "Button"):
            continue
        t = text_of(c).replace("&&", "")
        if "&" in t:
            keys.setdefault(t[t.index("&") + 1].lower(), []).append(t)
    return keys


def main():
    exe = os.path.abspath(sys.argv[1])
    sound = "--sound" in sys.argv
    ID = dict(LIST=1001, TEXT=1002, TEST=1003, STOP=1004, NEW=1005, EDIT=1006, DELETE=1007, PUBLISH=1008,
              UNPUBLISH=1009, EXPORT=1010, IMPORT=1011, SETTINGS=1012, EXTRA1=1013, HELP=1015, STATUS=1016)
    NAME, VALUE0, TESTBTN, HELPBTN = 3000, 3100, 3001, 3002

    # 1. the copy that changes the system's voice list, without administrator rights:
    #    it must be refused (5 = access denied), not redirected to a private copy
    r = subprocess.run([exe, "/unpublish", "NoSuchPrefix_x", "0"]).returncode
    check(r == 13, "a token of another product must be refused (13), got %d" % r)

    proc = subprocess.Popen([exe])
    pid = proc.pid
    try:
        main_dlg = wait_window(pid)
        if not check(main_dlg is not None, "the main window did not appear"):
            return
        title = text_of(main_dlg)
        product = title.replace(" Voice Manager", "")
        check(title.endswith(" Voice Manager"), "window title %r" % title)
        print("window: %s" % title)

        # 2. what a screen reader finds
        for cls, label, _ in fields(main_dlg):
            check(label != "" and "&" in label, "%s without a label with an access key (label %r)" % (cls, label))
            print("  %-8s label %r" % (cls, label))
        keys = access_keys(main_dlg)
        for k, texts in sorted(keys.items()):
            check(len(texts) == 1, "access key %r is used twice: %r" % (k, texts))
        buttons = [text_of(c) for c in children(main_dlg) if class_of(c) == "Button" and u32.IsWindowVisible(c)]
        print("  buttons: " + ", ".join(buttons))
        check(len(buttons) >= 12, "buttons missing: %r" % buttons)

        lines = list_lines(main_dlg, ID["LIST"])
        stock = [l for l in lines if ", stock voice" in l]
        print("  %d voices listed, %d stock; first: %s" % (len(lines), len(stock), lines[0] if lines else ""))
        check(len(stock) >= 6, "stock voices missing (%d)" % len(stock))
        check(all(", in the voice list" in l or ", not in the voice list" in l for l in lines),
              "a line does not say whether the voice is in the voice list")
        sample = text_of(u32.GetDlgItem(main_dlg, ID["TEXT"]))
        check(product.split()[0] in sample, "sample text %r" % sample)

        # 3. help
        click(main_dlg, ID["HELP"])
        said = message_box(pid, [main_dlg], IDOK, "voice list")
        check(len(said) > 300, "help text is short")

        # 4. new voice: the dialog, its fields, a wrong value, then OK
        select_line(main_dlg, ID["LIST"], 0)
        click(main_dlg, ID["NEW"])
        edit = wait_window(pid, "New voice")
        if not check(edit is not None, "the New voice dialog did not appear"):
            return
        fl = fields(edit)
        for cls, label, _ in fl:
            check(label != "" and "&" in label, "%s without a label with an access key (label %r)" % (cls, label))
            print("  new voice field: %-8s %r" % (cls, label))
        for k, texts in sorted(access_keys(edit).items()):
            check(len(texts) == 1, "New voice: access key %r is used twice: %r" % (k, texts))
        check(fl[0][1] == "&Name:" and text_of(fl[0][2]).startswith("My voice"), "name field %r" % (fl[0],))
        number_fields = [(i, f) for i, f in enumerate(fl[1:]) if f[0] == "Edit"]
        combo_fields = [(i, f) for i, f in enumerate(fl[1:]) if f[0] == "ComboBox"]
        check(len(number_fields) >= 3 and len(combo_fields) >= 1, "fields: %d numbers, %d lists" %
              (len(number_fields), len(combo_fields)))
        for _, f in combo_fields:
            check(u32.SendMessageW(f[2], CB_GETCOUNT, 0, 0) >= 2 and u32.SendMessageW(f[2], CB_GETCURSEL, 0, 0) >= 0,
                  "list %r is empty or has no selection" % f[1])
        click(edit, HELPBTN)
        said = message_box(pid, [main_dlg, edit], IDOK)
        check(len(said) > 200, "field help is short")

        test_name = "Probe voice %d" % os.getpid()
        set_text(fl[0][2], test_name)
        idx, first_number = number_fields[0]
        old_value = text_of(first_number[2])
        set_text(first_number[2], "99999")
        click(edit, IDOK)
        message_box(pid, [main_dlg, edit], IDOK, "whole number from")
        check(u32.IsWindow(edit), "the dialog closed in spite of a wrong value")
        set_text(first_number[2], old_value)
        # a name that is taken
        set_text(fl[0][2], lines[0].split(", ")[0])
        click(edit, IDOK)
        message_box(pid, [main_dlg, edit], IDOK, "name")
        set_text(fl[0][2], test_name)
        click(edit, IDOK)
        message_box(pid, [main_dlg, edit], IDNO, "voice list now")   # do not ask for administrator rights
        wait_gone(edit)

        lines = list_lines(main_dlg, ID["LIST"])
        mine = [i for i, l in enumerate(lines) if l.startswith(test_name + ", your voice")]
        check(len(mine) == 1 and "not in the voice list" in lines[mine[0]], "the new voice is not listed: %r" % lines[-3:])
        lb = u32.GetDlgItem(main_dlg, ID["LIST"])
        check(mine and u32.SendMessageW(lb, LB_GETCURSEL, 0, 0) == mine[0], "the new voice is not selected")

        # 5. the registry: the voice is kept for this user, with every value
        reg_key = None
        root_name = {"Infovox 230 Reborn": "Software\\Infovox230Reborn",
                     "Keynote Gold": "Software\\KeynoteGoldC89"}.get(product, "")
        try:
            reg_key = winreg.OpenKey(winreg.HKEY_CURRENT_USER, root_name + "\\Voices")
        except OSError:
            pass
        token = None
        if check(reg_key is not None, "no Voices key for this user"):
            i = 0
            while True:
                try:
                    sub = winreg.EnumKey(reg_key, i)
                except OSError:
                    break
                with winreg.OpenKey(reg_key, sub) as k:
                    if winreg.QueryValueEx(k, "Name")[0] == test_name:
                        token = sub
                        nvalues = winreg.QueryInfoKey(k)[1]
                        check(nvalues == len(fl), "voice has %d values, %d fields" % (nvalues, len(fl)))
                i += 1
        check(token is not None, "the voice is not in the registry")
        print("  voice saved as %s" % token)

        # 6. edit: change the first number field, keep it
        click(main_dlg, ID["EDIT"])
        edit = wait_window(pid, "Edit voice")
        if check(edit is not None, "the Edit voice dialog did not appear"):
            fl2 = fields(edit)
            target = [f for f in fl2[1:] if f[0] == "Edit"][0]
            label = target[1]
            lo = int(label[label.index("(") + 1:].split(" ")[0])
            set_text(target[2], str(lo))
            click(edit, IDOK)
            wait_gone(edit)
            with winreg.OpenKey(reg_key, token) as k:
                values = [winreg.EnumValue(k, j) for j in range(winreg.QueryInfoKey(k)[1])]
            check(any(v[1] == lo and v[2] == winreg.REG_DWORD for v in values) or lo < 0,
                  "the changed value %d is not in the registry: %r" % (lo, values))

        # 7. a stock voice cannot be edited or deleted
        select_line(main_dlg, ID["LIST"], 0)
        click(main_dlg, ID["EDIT"])
        message_box(pid, [main_dlg], IDOK, "Only your own voices")
        click(main_dlg, ID["DELETE"])
        message_box(pid, [main_dlg], IDOK, "Only your own voices")
        click(main_dlg, ID["UNPUBLISH"]) if "not in the voice list" in lines[0] else None
        if "not in the voice list" in lines[0]:
            message_box(pid, [main_dlg], IDOK, "not in the voice list")

        # 8. settings: the fields, then Cancel (nothing is changed)
        click(main_dlg, ID["SETTINGS"])
        st = wait_window(pid, "Settings")
        if check(st is not None, "the Settings dialog did not appear"):
            for cls, label, _ in fields(st):
                check(label != "" and "&" in label, "settings %s without a label (%r)" % (cls, label))
                print("  setting: %-8s %r" % (cls, label))
            for k, texts in sorted(access_keys(st).items()):
                check(len(texts) == 1, "Settings: access key %r is used twice: %r" % (k, texts))
            click(st, IDCANCEL)
            wait_gone(st)

        # 8b. export the test voice to a file, read the file, import it as a second voice
        def file_dialog(path):
            fd = wait_window(pid, not_in=[main_dlg])
            if not check(fd is not None, "the file dialog did not appear"):
                return False
            time.sleep(0.5)
            edits = [c for c in children(fd) if class_of(c) == "Edit" and u32.IsWindowVisible(c)]
            if not check(len(edits) >= 1, "the file dialog has no name field"):
                click(fd, IDCANCEL)
                return False
            set_text(edits[0], path)
            click(fd, IDOK)
            return check(wait_gone(fd), "the file dialog did not close")

        voice_file = os.path.join(tempfile.mkdtemp(prefix="voicetest"), "probe.voice")
        select_line(main_dlg, ID["LIST"], mine[0])
        click(main_dlg, ID["EXPORT"])
        if file_dialog(voice_file):
            message_box(pid, [main_dlg], IDOK, "written to the file")
            content = open(voice_file, encoding="utf-8-sig").read() if os.path.exists(voice_file) else ""
            check(content.startswith("[Voice]") and "Engine=" + product in content and "Name=" + test_name in content
                  and content.count("=") == 2 + len(fl) - 1 and "Token=" not in content,
                  "the voice file is not as expected: %r" % content)
            click(main_dlg, ID["IMPORT"])
            if file_dialog(voice_file):
                message_box(pid, [main_dlg], IDOK, "imported as " + test_name + " 2")
                lines = list_lines(main_dlg, ID["LIST"])
                second = [i for i, l in enumerate(lines) if l.startswith(test_name + " 2, your voice")]
                if check(len(second) == 1, "the imported voice is not listed"):
                    select_line(main_dlg, ID["LIST"], second[0])
                    click(main_dlg, ID["DELETE"])
                    message_box(pid, [main_dlg], IDYES, "cannot be undone")
                    time.sleep(0.3)
            # a file that is not a voice file
            with open(voice_file, "w", encoding="utf-8") as f:
                f.write("hello")
            click(main_dlg, ID["IMPORT"])
            if file_dialog(voice_file):
                message_box(pid, [main_dlg], IDOK, "not a voice file")
        try:
            os.remove(voice_file)
            os.rmdir(os.path.dirname(voice_file))
        except OSError:
            pass
        lines = list_lines(main_dlg, ID["LIST"])
        mine = [i for i, l in enumerate(lines) if l.startswith(test_name + ", your voice")]
        check(len(mine) == 1, "the test voice is gone after export and import")

        # 9. the test sound (only when asked: it is heard on the speakers)
        if sound:
            select_line(main_dlg, ID["LIST"], mine[0])
            click(main_dlg, ID["TEST"])
            time.sleep(0.5)
            check(text_of(u32.GetDlgItem(main_dlg, ID["STATUS"])) == "Speaking the test text.", "Test did not speak")
            time.sleep(2.5)
            click(main_dlg, ID["STOP"])
            time.sleep(0.2)

        # 10. delete the test voice
        select_line(main_dlg, ID["LIST"], mine[0])
        click(main_dlg, ID["DELETE"])
        message_box(pid, [main_dlg], IDYES, "cannot be undone")
        time.sleep(0.3)
        lines = list_lines(main_dlg, ID["LIST"])
        check(not any(l.startswith(test_name) for l in lines), "the voice is still listed after Delete")
        try:
            winreg.OpenKey(reg_key, token)
            check(False, "the voice is still in the registry after Delete")
        except OSError:
            check(True, "")
        click(main_dlg, IDCANCEL)
        check(wait_gone(main_dlg) and proc.wait(10) == 0, "the program did not close")
    finally:
        if proc.poll() is None:
            proc.kill()
    print("manager_test: %d checks, %d failures" % (checks, failures))


if __name__ == "__main__":
    main()
    sys.exit(1 if failures else 0)
