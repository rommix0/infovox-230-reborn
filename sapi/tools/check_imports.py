#!/usr/bin/env python3
"""Check that a Windows module can load on Windows XP.

Reads the PE header and the import table (no other program needed) and checks:
  - the operating system and subsystem version the module asks for
    (5.1 or lower for 32-bit, 5.2 or lower for 64-bit);
  - that every imported DLL is one Windows XP has;
  - that every imported function is on the list below of functions Windows XP
    (Service Pack 2 and later; 64-bit: Windows XP x64 / Server 2003) exports.

A function that is not on the list is reported; it is then either added to the list
after checking Microsoft's documentation ("Minimum supported client"), or removed
from the code.

    python check_imports.py [-v] file.dll file.exe ...

Exit code 0: all files pass. 1: something to fix.
"""
import struct
import sys

# Functions known to be exported by Windows XP's system DLLs. Lower-case DLL names.
XP = {
    "kernel32.dll": """
        CloseHandle CreateDirectoryW CreateEventA CreateEventW CreateFileA CreateFileW
        CreateMutexW CreateSemaphoreA CreateSemaphoreW CreateThread
        DeleteCriticalSection DeleteFileW DisableThreadLibraryCalls DuplicateHandle
        EnterCriticalSection ExitProcess ExitThread ExpandEnvironmentStringsW
        FindClose FindFirstFileW FindNextFileW FlushFileBuffers FormatMessageW FreeLibrary
        GetCPInfo GetCommandLineW GetCurrentDirectoryW GetCurrentProcess GetCurrentProcessId
        GetCurrentThread GetCurrentThreadId GetEnvironmentVariableW GetExitCodeProcess
        GetExitCodeThread GetFileAttributesExW GetFileAttributesW GetFileSize GetFullPathNameW
        GetHandleInformation GetLastError GetModuleFileNameW GetModuleHandleA GetModuleHandleW
        GetProcAddress GetProcessAffinityMask GetProcessHeap GetStartupInfoA GetStartupInfoW
        GetStdHandle GetSystemDirectoryW GetSystemInfo GetSystemTimeAsFileTime GetTempPathW
        GetThreadContext GetThreadPriority GetTickCount GetVersion GetVersionExW
        GlobalAlloc GlobalFree GlobalLock GlobalUnlock
        HeapAlloc HeapFree HeapReAlloc HeapSize
        InitializeCriticalSection InitializeCriticalSectionAndSpinCount
        InterlockedCompareExchange InterlockedDecrement InterlockedExchange
        InterlockedExchangeAdd InterlockedIncrement IsDBCSLeadByteEx IsDebuggerPresent
        IsProcessorFeaturePresent
        LeaveCriticalSection LoadLibraryA LoadLibraryExW LoadLibraryW LocalAlloc LocalFree
        MoveFileExW MulDiv MultiByteToWideChar OpenProcess OutputDebugStringA
        OutputDebugStringW QueryPerformanceCounter QueryPerformanceFrequency RaiseException
        ReadFile ReleaseMutex ReleaseSemaphore ResetEvent ResumeThread
        RtlAddFunctionTable RtlCaptureContext RtlLookupFunctionEntry RtlUnwindEx
        RtlVirtualUnwind
        SetEndOfFile SetEvent SetFilePointer SetLastError SetProcessAffinityMask
        SetThreadContext SetThreadPriority SetUnhandledExceptionFilter Sleep SuspendThread
        TerminateProcess TerminateThread TlsAlloc TlsFree TlsGetValue TlsSetValue
        TryEnterCriticalSection UnhandledExceptionFilter
        VirtualAlloc VirtualFree VirtualProtect VirtualQuery
        WaitForMultipleObjects WaitForSingleObject WideCharToMultiByte WriteFile
        lstrcmpW lstrcmpiW lstrcpyW lstrcpynW lstrlenA lstrlenW
    """,
    "msvcrt.dll": """
        ___lc_codepage_func ___mb_cur_max_func __lc_codepage __p___mb_cur_max __p___winitenv
        __p___initenv __p__environ __p__wenviron
        __C_specific_handler __dllonexit __getmainargs __initenv __iob_func __lconv_init __p__iob
        __mb_cur_max __p__acmdln __p__commode __p__fmode __p__wcmdln __set_app_type
        __setusermatherr __wgetmainargs __winitenv _acmdln _amsg_exit _assert _beginthreadex
        _cexit _close _commode _control87 _controlfp _endthreadex _errno _exit _fdopen
        _filelengthi64 _fileno _fmode _fpreset _fstat _fstat64 _fstati64 _ftime _get_osfhandle
        _initterm _iob _isatty _isctype _lock _lseeki64 _onexit _open _open_osfhandle
        _pctype _read _setjmp _setmode _snprintf _snwprintf _stat _stati64 _strdup _stricmp
        _strnicmp _unlock _vsnprintf _vsnwprintf _wcmdln _wcsdup _wcsicmp _wcsnicmp _wfopen _wtoi
        _wtol _write
        abort acos asin atan atan2 atexit atof atoi atol bsearch calloc ceil clock cos cosh
        exit exp fabs fclose feof ferror fflush fgetc fgetpos fgets floor fmod fopen fprintf
        fputc fputs fread free frexp fseek fsetpos ftell fwprintf fwrite getc getenv
        isalnum isalpha isdigit islower isprint ispunct isspace isupper iswalnum iswalpha
        iswctype iswdigit iswlower iswspace iswupper isxdigit ldexp localeconv log log10
        longjmp malloc mbstowcs memchr memcmp memcpy memmove memset modf perror pow printf
        putc putchar puts qsort raise rand realloc remove rename rewind setlocale setvbuf
        signal sin sinh sprintf sqrt srand sscanf strcat strchr strcmp strcoll strcpy
        strcspn strerror strftime strlen strncat strncmp strncpy strpbrk strrchr strspn
        strstr strtod strtol strtoul swprintf tan tanh time tolower toupper towlower
        towupper ungetc vfprintf vsprintf wcscat wcschr wcscmp wcscpy wcslen wcsncmp
        wcsncpy wcspbrk wcsrchr wcsstr wcstol wcstombs wcstoul wprintf
    """,
    "advapi32.dll": """
        RegCloseKey RegCreateKeyExW RegDeleteKeyW RegDeleteValueW RegEnumKeyExW
        RegEnumValueW RegOpenKeyExW RegOverridePredefKey RegQueryInfoKeyW RegQueryValueExW RegSetValueExW
        OpenProcessToken GetTokenInformation AllocateAndInitializeSid FreeSid
        CheckTokenMembership
    """,
    "ole32.dll": """
        CLSIDFromString CoCreateInstance CoInitialize CoInitializeEx CoTaskMemAlloc
        CoTaskMemFree CoUninitialize StringFromGUID2
    """,
    "oleaut32.dll": "SysAllocString SysFreeString SysStringLen VariantClear VariantInit",
    "shell32.dll": """
        CommandLineToArgvW SHGetFolderPathW ShellExecuteExW ShellExecuteW
    """,
    "comdlg32.dll": "CommDlgExtendedError GetOpenFileNameW GetSaveFileNameW",
    "comctl32.dll": "InitCommonControls InitCommonControlsEx",
    "winmm.dll": """
        timeGetTime waveOutClose waveOutGetNumDevs waveOutOpen waveOutPause
        waveOutPrepareHeader waveOutReset waveOutRestart waveOutUnprepareHeader waveOutWrite
        PlaySoundW
    """,
    "gdi32.dll": "CreateFontIndirectW DeleteObject GetDeviceCaps GetObjectW GetStockObject",
    "user32.dll": """
        AdjustWindowRectEx BeginPaint CallWindowProcW CharLowerW CharUpperW CheckDlgButton
        CreateDialogIndirectParamW CreateDialogParamW CreateWindowExW DefDlgProcW
        DefWindowProcW DestroyWindow DialogBoxIndirectParamW DialogBoxParamW DispatchMessageW
        EnableWindow EndDialog EndPaint GetClientRect GetDC GetDesktopWindow GetDlgCtrlID
        GetDlgItem GetDlgItemInt GetDlgItemTextW GetFocus GetMessageW GetParent
        GetSysColorBrush GetSystemMetrics GetWindowLongPtrW GetWindowLongW GetWindowRect
        GetWindowTextLengthW GetWindowTextW InvalidateRect IsDialogMessageW
        IsDlgButtonChecked IsWindow IsWindowEnabled KillTimer LoadCursorW LoadIconW
        LoadStringW MapDialogRect MessageBeep MessageBoxA MessageBoxW MoveWindow
        MsgWaitForMultipleObjects PeekMessageW PostMessageW PostQuitMessage
        RegisterClassExW RegisterClassW ReleaseDC SendDlgItemMessageW SendMessageW SetDlgItemInt
        SetDlgItemTextW SetFocus SetForegroundWindow SetTimer SetWindowLongPtrW
        SetWindowLongW SetWindowPos SetWindowTextW ShowWindow SystemParametersInfoW
        TranslateMessage UpdateWindow
    """,
}
XP = {dll: set(names.split()) for dll, names in XP.items()}

# functions that came after Windows XP and are easy to pull in by accident
TOO_NEW = {
    "FlsAlloc", "FlsFree", "FlsGetValue", "FlsSetValue",          # Server 2003 / Vista
    "GetTickCount64", "InitializeCriticalSectionEx", "InitOnceExecuteOnce",
    "InitializeSRWLock", "AcquireSRWLockExclusive", "ReleaseSRWLockExclusive",
    "InitializeConditionVariable", "SleepConditionVariableCS", "WakeConditionVariable",
    "RegDeleteKeyExW", "RegDeleteTreeW", "RegGetValueW", "GetFileInformationByHandleEx",
    "CompareStringEx", "LCMapStringEx", "GetLocaleInfoEx", "CreateEventExW",
    "CreateSemaphoreExW", "SetThreadStackGuarantee", "GetSystemTimePreciseAsFileTime",
    "_except_handler4_common", "__CxxFrameHandler3", "_ftime64", "_time64", "_stat64",
    "_fstat64i32", "_stat64i32", "_wfopen_s", "fopen_s", "strcpy_s", "memcpy_s", "_snprintf_s",
}


def read_pe(path):
    data = open(path, "rb").read()
    if data[:2] != b"MZ":
        raise ValueError("not a Windows program")
    pe = struct.unpack_from("<I", data, 0x3C)[0]
    if data[pe:pe + 4] != b"PE\0\0":
        raise ValueError("no PE header")
    machine, nsections = struct.unpack_from("<HH", data, pe + 4)
    opt_size = struct.unpack_from("<H", data, pe + 20)[0]
    opt = pe + 24
    magic = struct.unpack_from("<H", data, opt)[0]
    pe64 = magic == 0x20B
    os_major, os_minor = struct.unpack_from("<HH", data, opt + 40)
    sub_major, sub_minor = struct.unpack_from("<HH", data, opt + 48)
    dirs = opt + (112 if pe64 else 96)
    import_rva = struct.unpack_from("<I", data, dirs + 8)[0]
    sections = []
    table = opt + opt_size
    for i in range(nsections):
        vsize, vaddr, rsize, raddr = struct.unpack_from("<IIII", data, table + 40 * i + 8)
        sections.append((vaddr, max(vsize, rsize), raddr))

    def off(rva):
        for vaddr, size, raddr in sections:
            if vaddr <= rva < vaddr + size:
                return rva - vaddr + raddr
        raise ValueError("address outside the file")

    def cstr(rva):
        o = off(rva)
        return data[o:data.index(b"\0", o)].decode("ascii", "replace")

    imports = {}
    if import_rva:
        o = off(import_rva)
        while True:
            ilt, _, _, name, iat = struct.unpack_from("<IIIII", data, o)
            if not name:
                break
            dll = cstr(name).lower()
            names = imports.setdefault(dll, [])
            t = off(ilt or iat)
            step, fmt, flag = (8, "<Q", 1 << 63) if pe64 else (4, "<I", 1 << 31)
            while True:
                v = struct.unpack_from(fmt, data, t)[0]
                if not v:
                    break
                names.append("#%d" % (v & 0xFFFF) if v & flag else cstr((v & 0x7FFFFFFF) + 2))
                t += step
            o += 20
    return {"machine": machine, "pe64": pe64, "os": (os_major, os_minor),
            "subsystem": (sub_major, sub_minor), "imports": imports}


def check(path, verbose):
    info = read_pe(path)
    problems = []
    limit = (5, 2) if info["pe64"] else (5, 1)
    for what in ("os", "subsystem"):
        if info[what] > limit:
            problems.append("%s version %d.%d is above %d.%d" % ((what,) + info[what] + limit))
    count = 0
    for dll, names in sorted(info["imports"].items()):
        known = XP.get(dll)
        if known is None:
            problems.append("imports %s, which is not on the list of Windows XP DLLs" % dll)
            continue
        for n in names:
            count += 1
            if n in TOO_NEW:
                problems.append("%s!%s came after Windows XP" % (dll, n))
            elif n not in known:
                problems.append("%s!%s is not on the Windows XP list" % (dll, n))
    bits = "64-bit" if info["pe64"] else "32-bit"
    print("%s: %s, os %d.%d, subsystem %d.%d, %d functions from %s" % (
        path, bits, info["os"][0], info["os"][1], info["subsystem"][0], info["subsystem"][1],
        count, ", ".join(sorted(info["imports"])) or "no DLL"))
    if verbose:
        for dll, names in sorted(info["imports"].items()):
            print("  %s: %s" % (dll, " ".join(sorted(names))))
    for p in problems:
        print("  PROBLEM: " + p)
    return not problems


def main(argv):
    verbose = "-v" in argv
    files = [a for a in argv if a != "-v"]
    if not files:
        print(__doc__)
        return 1
    ok = True
    for f in files:
        try:
            ok = check(f, verbose) and ok
        except (OSError, ValueError, struct.error) as e:
            print("%s: cannot check: %s" % (f, e))
            ok = False
    print("XP import check: %s" % ("passed" if ok else "FAILED"))
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
