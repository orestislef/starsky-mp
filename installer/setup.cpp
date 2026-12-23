// starsky-mp-setup.exe: finds the game, puts the mod and the asi loader next to it, offers to start it.
//
// without arguments it shows its windows, greek first, english is one click away.
// --install <StarskyPC.exe> and --remove <StarskyPC.exe> do the file work with no windows and return a
// win32 error code. the program starts itself again as admin with these when the folder needs it.
#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <tlhelp32.h>

#include <algorithm>
#include <cstring>
#include <deque>
#include <string>
#include <vector>

namespace {

const wchar_t kGame[] = L"StarskyPC.exe";
const wchar_t kAsi[] = L"starsky_mp.asi";
const wchar_t kLicenses[] = L"starsky_mp_licenses.txt";
const wchar_t kTitle[] = L"Starsky & Hutch online";

// names the loader works under, in the order we prefer them
const wchar_t* const kLoaderNames[] = {L"dinput8.dll", L"dsound.dll", L"winmm.dll", L"dinput.dll",
                                       L"d3d9.dll",    L"d3d8.dll",   L"ddraw.dll", L"version.dll"};

bool g_greek = true;

const wchar_t* tr(const wchar_t* el, const wchar_t* en) { return g_greek ? el : en; }

// ---- files ----

std::wstring dirOf(const std::wstring& path) {
    size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? L"." : path.substr(0, slash);
}

std::wstring baseOf(const std::wstring& path) {
    size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? path : path.substr(slash + 1);
}

bool isFile(const std::wstring& path) {
    DWORD a = GetFileAttributesW(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

bool readFile(const std::wstring& path, std::string& out) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0,
                           nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size;
    bool ok = GetFileSizeEx(h, &size) && size.QuadPart < 256 * 1024 * 1024;
    if (ok) {
        out.resize(static_cast<size_t>(size.QuadPart));
        DWORD got = 0;
        ok = ReadFile(h, out.data(), static_cast<DWORD>(out.size()), &got, nullptr) && got == out.size();
    }
    CloseHandle(h);
    return ok;
}

// writes next to the target first, so a failure never leaves half a file behind
DWORD writeFile(const std::wstring& path, const std::string& data) {
    std::wstring tmp = path + L".new";
    HANDLE h = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return GetLastError();
    DWORD put = 0;
    DWORD err = 0;
    if (!WriteFile(h, data.data(), static_cast<DWORD>(data.size()), &put, nullptr)) err = GetLastError();
    else if (put != data.size()) err = ERROR_DISK_FULL;
    CloseHandle(h);
    if (!err && !MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) err = GetLastError();
    if (err) DeleteFileW(tmp.c_str());
    return err;
}

DWORD removeFile(const std::wstring& path) {
    if (DeleteFileW(path.c_str())) return 0;
    DWORD err = GetLastError();
    return err == ERROR_FILE_NOT_FOUND ? 0 : err;
}

std::string resource(const wchar_t* name) {
    HRSRC r = FindResourceW(nullptr, name, RT_RCDATA);
    HGLOBAL g = r ? LoadResource(nullptr, r) : nullptr;
    const void* p = g ? LockResource(g) : nullptr;
    return p ? std::string(static_cast<const char*>(p), SizeofResource(nullptr, r)) : std::string();
}

// ---- the game's exe ----

template <class T>
bool readAt(const std::string& f, size_t off, T& out) {
    if (off > f.size() || f.size() - off < sizeof(T)) return false;
    memcpy(&out, f.data() + off, sizeof(T));
    return true;
}

// true for a 32-bit windows program. fills in the dlls it imports, lower case.
bool readExe(const std::string& f, std::vector<std::string>& imports) {
    IMAGE_DOS_HEADER dos;
    IMAGE_NT_HEADERS32 nt;
    if (!readAt(f, 0, dos) || dos.e_magic != IMAGE_DOS_SIGNATURE || dos.e_lfanew < 0) return false;
    size_t ntOff = static_cast<size_t>(dos.e_lfanew);
    if (!readAt(f, ntOff, nt) || nt.Signature != IMAGE_NT_SIGNATURE) return false;
    if (nt.FileHeader.Machine != IMAGE_FILE_MACHINE_I386 || (nt.FileHeader.Characteristics & IMAGE_FILE_DLL))
        return false;

    std::vector<IMAGE_SECTION_HEADER> sections;
    size_t secOff = ntOff + offsetof(IMAGE_NT_HEADERS32, OptionalHeader) + nt.FileHeader.SizeOfOptionalHeader;
    for (unsigned i = 0; i < nt.FileHeader.NumberOfSections; i++) {
        IMAGE_SECTION_HEADER s;
        if (!readAt(f, secOff + i * sizeof(s), s)) break;
        sections.push_back(s);
    }
    auto toFile = [&](DWORD rva) -> size_t {
        for (const auto& s : sections)
            if (rva >= s.VirtualAddress && rva - s.VirtualAddress < s.SizeOfRawData)
                return static_cast<size_t>(s.PointerToRawData) + (rva - s.VirtualAddress);
        return static_cast<size_t>(-1);
    };

    DWORD dir = nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
    size_t off = dir ? toFile(dir) : static_cast<size_t>(-1);
    if (off == static_cast<size_t>(-1)) return true;
    for (int i = 0; i < 256; i++) {
        IMAGE_IMPORT_DESCRIPTOR d;
        if (!readAt(f, off + i * sizeof(d), d) || !d.Name) break;
        std::string name;
        for (size_t p = toFile(d.Name); p < f.size() && f[p] && name.size() < 64; p++)
            name += static_cast<char>(f[p] >= 'A' && f[p] <= 'Z' ? f[p] + 32 : f[p]);
        imports.push_back(name);
    }
    return true;
}

bool isGame(const std::wstring& exe) {
    std::string f;
    std::vector<std::string> imports;
    return _wcsicmp(baseOf(exe).c_str(), kGame) == 0 && readFile(exe, f) && readExe(f, imports);
}

bool gameRunning() {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return false;
    PROCESSENTRY32W e;
    e.dwSize = sizeof(e);
    bool found = false;
    for (BOOL ok = Process32FirstW(snap, &e); ok && !found; ok = Process32NextW(snap, &e))
        found = _wcsicmp(e.szExeFile, kGame) == 0;
    CloseHandle(snap);
    return found;
}

// ---- install and remove ----

DWORD install(const std::wstring& exe) {
    std::string game;
    std::vector<std::string> imports;
    if (!isFile(exe) || _wcsicmp(baseOf(exe).c_str(), kGame) != 0) return ERROR_FILE_NOT_FOUND;
    if (!readFile(exe, game)) return GetLastError();
    if (!readExe(game, imports)) return ERROR_BAD_EXE_FORMAT;

    // windows only picks up the loader under the name of a dll the game asks for. first the names the
    // exe imports, then the usual one, for a packed exe that does not show its imports.
    std::vector<std::wstring> names;
    for (const wchar_t* n : kLoaderNames)
        for (const auto& i : imports)
            if (std::wstring(i.begin(), i.end()) == n) names.push_back(n);
    if (names.empty()) names.push_back(kLoaderNames[0]);

    const std::string loader = resource(L"LOADER");
    const std::string asi = resource(L"ASI");
    if (loader.empty() || asi.empty()) return ERROR_RESOURCE_DATA_NOT_FOUND;

    const std::wstring dir = dirOf(exe) + L"\\";
    std::wstring target;
    bool present = false;
    for (const auto& n : names) {
        std::string have;
        if (!isFile(dir + n)) {
            if (target.empty()) target = dir + n;
        } else if (readFile(dir + n, have) && have.find("IsUltimateASILoader") != std::string::npos) {
            present = true; // a loader is already there, any version of it will do
        }
    }
    // every name is taken by some other file. that file is not ours, leave it alone.
    if (!present && target.empty()) return ERROR_FILE_EXISTS;

    if (DWORD err = writeFile(dir + kAsi, asi)) return err;
    if (!present)
        if (DWORD err = writeFile(target, loader)) return err;
    return writeFile(dir + kLicenses, resource(L"LICENSES"));
}

DWORD removeMod(const std::wstring& exe) {
    if (_wcsicmp(baseOf(exe).c_str(), kGame) != 0) return ERROR_FILE_NOT_FOUND;
    const std::wstring dir = dirOf(exe) + L"\\";
    const std::string loader = resource(L"LOADER");
    if (DWORD err = removeFile(dir + kAsi)) return err;
    for (const wchar_t* n : kLoaderNames) {
        std::string have;
        // only the exact file we ship, another loader may serve other mods
        if (isFile(dir + n) && readFile(dir + n, have) && have == loader)
            if (DWORD err = removeFile(dir + n)) return err;
    }
    return removeFile(dir + kLicenses);
}

// tries as the normal user, asks for admin only if the folder needs it. the game is then
// started from here and not as admin.
DWORD runAction(const wchar_t* action, const std::wstring& exe) {
    DWORD err = wcscmp(action, L"--install") == 0 ? install(exe) : removeMod(exe);
    if (err != ERROR_ACCESS_DENIED) return err;

    wchar_t self[MAX_PATH];
    GetModuleFileNameW(nullptr, self, MAX_PATH);
    std::wstring args = std::wstring(action) + L" \"" + exe + L"\"";
    SHELLEXECUTEINFOW s = {sizeof(s)};
    s.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC;
    s.lpVerb = L"runas";
    s.lpFile = self;
    s.lpParameters = args.c_str();
    s.nShow = SW_SHOWNORMAL;
    if (!ShellExecuteExW(&s)) return GetLastError();
    if (!s.hProcess) return ERROR_ACCESS_DENIED;
    WaitForSingleObject(s.hProcess, INFINITE);
    if (!GetExitCodeProcess(s.hProcess, &err)) err = GetLastError();
    CloseHandle(s.hProcess);
    return err;
}

// ---- finding the game ----

class Finder {
public:
    std::wstring find() {
        wchar_t self[MAX_PATH];
        GetModuleFileNameW(nullptr, self, MAX_PATH);
        if (tryDir(dirOf(self))) return found_;

        for (int id : {CSIDL_DESKTOPDIRECTORY, CSIDL_COMMON_DESKTOPDIRECTORY, CSIDL_PROGRAMS, CSIDL_COMMON_PROGRAMS}) {
            wchar_t dir[MAX_PATH];
            if (SHGetFolderPathW(nullptr, id, nullptr, 0, dir) == S_OK && walk(dir, 4, true)) return found_;
        }
        if (uninstallEntries(HKEY_LOCAL_MACHINE, KEY_WOW64_32KEY) ||
            uninstallEntries(HKEY_LOCAL_MACHINE, KEY_WOW64_64KEY) || uninstallEntries(HKEY_CURRENT_USER, 0))
            return found_;

        DWORD drives = GetLogicalDrives();
        for (int i = 0; i < 26; i++) {
            wchar_t root[] = {static_cast<wchar_t>(L'A' + i), L':', L'\\', 0};
            if ((drives >> i & 1) && GetDriveTypeW(root) == DRIVE_FIXED && walk(std::wstring(root, 2), 4, false))
                return found_;
        }
        return {};
    }

private:
    std::wstring found_;
    ULONGLONG end_ = GetTickCount64() + 10000; // then the user picks the file

    bool tryDir(std::wstring dir) {
        while (!dir.empty() && (dir.back() == L'\\' || dir.back() == L'"')) dir.pop_back();
        // no network paths, a dead one can hang for a long time
        if (dir.size() < 2 || dir[1] != L':') return false;
        std::wstring exe = dir + L"\\" + kGame;
        if (!isFile(exe) || !isGame(exe)) return false;
        found_ = exe;
        return true;
    }

    bool tryShortcut(const std::wstring& lnk) {
        IShellLinkW* link = nullptr;
        if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&link)))) return false;
        bool ok = false;
        IPersistFile* file = nullptr;
        if (SUCCEEDED(link->QueryInterface(IID_PPV_ARGS(&file)))) {
            wchar_t path[MAX_PATH] = L"";
            if (SUCCEEDED(file->Load(lnk.c_str(), STGM_READ))) {
                if (link->GetPath(path, MAX_PATH, nullptr, 0) == S_OK) ok = tryDir(dirOf(path));
                if (!ok && link->GetWorkingDirectory(path, MAX_PATH) == S_OK) ok = tryDir(path);
            }
            file->Release();
        }
        link->Release();
        return ok;
    }

    // nearest folders first. looks at shortcuts, or for the game itself.
    bool walk(const std::wstring& root, int depth, bool shortcuts) {
        std::deque<std::pair<std::wstring, int>> todo{{root, 0}};
        while (!todo.empty() && GetTickCount64() < end_) {
            auto [dir, level] = todo.front();
            todo.pop_front();
            WIN32_FIND_DATAW d;
            HANDLE h = FindFirstFileExW((dir + L"\\*").c_str(), FindExInfoBasic, &d, FindExSearchNameMatch, nullptr,
                                        FIND_FIRST_EX_LARGE_FETCH);
            if (h == INVALID_HANDLE_VALUE) continue;
            bool ok = false;
            do {
                std::wstring name = d.cFileName;
                if (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                    bool skip = name == L"." || name == L".." || name[0] == L'$' ||
                                (d.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) ||
                                (level == 0 && !shortcuts && _wcsicmp(name.c_str(), L"Windows") == 0);
                    if (!skip && level < depth) todo.push_back({dir + L"\\" + name, level + 1});
                } else if (shortcuts) {
                    size_t n = name.size();
                    ok = n > 4 && _wcsicmp(name.c_str() + n - 4, L".lnk") == 0 && tryShortcut(dir + L"\\" + name);
                } else {
                    ok = _wcsicmp(name.c_str(), kGame) == 0 && tryDir(dir);
                }
            } while (!ok && FindNextFileW(h, &d));
            FindClose(h);
            if (ok) return true;
        }
        return false;
    }

    bool uninstallEntries(HKEY root, REGSAM view) {
        HKEY list;
        if (RegOpenKeyExW(root, L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall", 0, KEY_READ | view, &list))
            return false;
        bool ok = false;
        wchar_t name[256];
        for (DWORD i = 0; !ok; i++) {
            DWORD len = 256;
            if (RegEnumKeyExW(list, i, name, &len, nullptr, nullptr, nullptr, nullptr)) break;
            for (const wchar_t* value : {L"InstallLocation", L"DisplayIcon"}) {
                wchar_t buf[1024];
                DWORD size = sizeof(buf);
                if (ok || RegGetValueW(list, name, value, RRF_RT_REG_SZ, nullptr, buf, &size)) continue;
                std::wstring path = buf[0] == L'"' ? buf + 1 : buf;
                ok = tryDir(value[0] == L'I' ? path : dirOf(path));
            }
        }
        RegCloseKey(list);
        return ok;
    }
};

std::wstring pickGame() {
    std::wstring result;
    IFileOpenDialog* dlg = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg)))) return result;
    COMDLG_FILTERSPEC filter = {kGame, kGame};
    dlg->SetFileTypes(1, &filter);
    dlg->SetTitle(tr(L"Βρες το StarskyPC στον φάκελο του παιχνιδιού", L"Find StarskyPC in the game folder"));
    IShellItem* item = nullptr;
    if (dlg->Show(nullptr) == S_OK && SUCCEEDED(dlg->GetResult(&item))) {
        wchar_t* path = nullptr;
        if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
            result = path;
            CoTaskMemFree(path);
        }
        item->Release();
    }
    dlg->Release();
    return result;
}

// ---- windows ----

enum { kInstall = 100, kPick, kRemove, kLanguage, kPlay };

int ask(const std::wstring& head, const std::wstring& text, const std::vector<TASKDIALOG_BUTTON>& buttons,
        PCWSTR icon = nullptr) {
    TASKDIALOGCONFIG c = {sizeof(c)};
    c.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION | (buttons.empty() ? 0 : TDF_USE_COMMAND_LINKS);
    c.dwCommonButtons = buttons.empty() ? TDCBF_OK_BUTTON : 0;
    c.pszWindowTitle = kTitle;
    c.pszMainIcon = icon;
    c.pszMainInstruction = head.c_str();
    c.pszContent = text.c_str();
    c.pButtons = buttons.data();
    c.cButtons = static_cast<UINT>(buttons.size());
    int pressed = IDCANCEL;
    TaskDialogIndirect(&c, &pressed, nullptr, nullptr);
    return pressed;
}

void showError(DWORD err) {
    std::wstring text;
    switch (err) {
    case ERROR_CANCELLED:
        text = tr(L"Δεν δόθηκε άδεια. Ξαναδοκίμασε και πάτα «Ναι» όταν ρωτήσουν τα Windows.",
                  L"Permission was not given. Try again and press Yes when Windows asks.");
        break;
    case ERROR_FILE_EXISTS:
        text = tr(L"Στον φάκελο του παιχνιδιού υπάρχει ήδη άλλο mod που πιάνει τη θέση. Δεν το πείραξα.",
                  L"Another mod in the game folder already takes the place. I left it alone.");
        break;
    case ERROR_VIRUS_INFECTED:
    case ERROR_VIRUS_DELETED:
        text = tr(L"Το σταμάτησε το antivirus.", L"The antivirus stopped it.");
        break;
    default: {
        wchar_t* msg = nullptr;
        FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                       nullptr, err, 0, reinterpret_cast<wchar_t*>(&msg), 0, nullptr);
        text = msg ? msg : L"";
        LocalFree(msg);
    }
    }
    text += tr(L"\n\nΚωδικός: ", L"\n\nCode: ") + std::to_wstring(err);
    ask(tr(L"Κάτι δεν πήγε καλά", L"Something went wrong"), text, {}, TD_ERROR_ICON);
}

void startGame(const std::wstring& exe) {
    std::wstring dir = dirOf(exe);
    SHELLEXECUTEINFOW s = {sizeof(s)};
    s.fMask = SEE_MASK_NOASYNC;
    s.lpFile = exe.c_str();
    s.lpDirectory = dir.c_str();
    s.nShow = SW_SHOWNORMAL;
    if (!ShellExecuteExW(&s)) showError(GetLastError());
}

void showWindows() {
    std::wstring exe = Finder().find();
    for (;;) {
        bool installed = !exe.empty() && isFile(dirOf(exe) + L"\\" + kAsi);
        std::vector<TASKDIALOG_BUTTON> b;
        if (!exe.empty())
            b.push_back({kInstall, installed ? tr(L"Εγκατάσταση ξανά", L"Install again") : tr(L"Εγκατάσταση", L"Install")});
        if (installed) b.push_back({kRemove, tr(L"Αφαίρεση του mod", L"Remove the mod")});
        b.push_back({kPick, exe.empty() ? tr(L"Θα το βρω εγώ", L"Let me find it")
                                        : tr(L"Είναι σε άλλον φάκελο", L"It is in another folder")});
        b.push_back({kLanguage, tr(L"English", L"Ελληνικά")});

        int pressed =
            exe.empty()
                ? ask(tr(L"Δεν βρήκα το παιχνίδι", L"I did not find the game"),
                      tr(L"Πάτα «Θα το βρω εγώ» και διάλεξε το StarskyPC μέσα στον φάκελο του παιχνιδιού.",
                         L"Press \"Let me find it\" and pick StarskyPC inside the game folder."),
                      b)
                : ask(tr(L"Βρήκα το παιχνίδι", L"Found the game"), dirOf(exe), b);

        if (pressed == kLanguage) {
            g_greek = !g_greek;
        } else if (pressed == kPick) {
            std::wstring picked = pickGame();
            if (picked.empty()) continue;
            if (isGame(picked)) exe = picked;
            else ask(tr(L"Δεν είναι αυτό το αρχείο", L"That is not the file"),
                     tr(L"Χρειάζομαι το StarskyPC.exe του παιχνιδιού.", L"I need the game's StarskyPC.exe."), {},
                     TD_WARNING_ICON);
        } else if (pressed == kInstall || pressed == kRemove) {
            if (gameRunning()) {
                ask(tr(L"Το παιχνίδι είναι ανοιχτό", L"The game is running"),
                    tr(L"Κλείσε το και ξαναδοκίμασε.", L"Close it and try again."), {}, TD_WARNING_ICON);
                continue;
            }
            DWORD err = runAction(pressed == kInstall ? L"--install" : L"--remove", exe);
            if (err) {
                showError(err);
                continue;
            }
            if (pressed == kRemove) {
                ask(tr(L"Το mod αφαιρέθηκε", L"The mod is removed"), L"", {});
                return;
            }
            std::vector<TASKDIALOG_BUTTON> end = {{kPlay, tr(L"Άνοιξε το παιχνίδι", L"Start the game")},
                                                  {IDCANCEL, tr(L"Όχι τώρα", L"Not now")}};
            if (ask(tr(L"Έτοιμο! Να ανοίξω το παιχνίδι;", L"Done! Start the game?"),
                    tr(L"Άφησέ το ανοιχτό τουλάχιστον μισό λεπτό, για να δούμε αν συνδέεται.\n\n"
                       L"Δεν θα δεις άλλους παίκτες ακόμα, αυτό δεν είναι έτοιμο.",
                       L"Leave it open for at least half a minute, so we can see if it connects.\n\n"
                       L"You will not see other players yet, that part is not ready."),
                    end) == kPlay)
                startGame(exe);
            return;
        } else {
            return;
        }
    }
}

} // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argc == 3 && wcscmp(argv[1], L"--install") == 0) return static_cast<int>(install(argv[2]));
    if (argc == 3 && wcscmp(argv[1], L"--remove") == 0) return static_cast<int>(removeMod(argv[2]));
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 1;
    showWindows();
    CoUninitialize();
    return 0;
}
