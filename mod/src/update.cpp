// keeps a tester on the newest test build without installing again.
//
// the .asi in the game folder looks for a newer build on github when the game starts, and loads it
// from %LOCALAPPDATA%\starsky-mp. a build only runs when its signature fits the public key compiled in
// here, so nobody without the private key can put code on a tester's pc, whatever the download says.
// a build that made the game close within 30 seconds twice is not tried again.
//
// file: 64 bytes ecdsa p-256 signature over the rest, 4 bytes build number, the dll.
#include "update.h"

#include <windows.h>
#include <bcrypt.h>
#include <shlobj.h>
#include <winhttp.h>

#include <cstring>
#include <vector>

#include "log.h"

namespace shmp {

namespace {

constexpr size_t kSig = 64, kHead = kSig + 4;
constexpr size_t kMaxFile = 16 * 1024 * 1024;
const wchar_t kUrl[] = L"https://github.com/orestislef/starsky-mp/releases/download/dev/starsky_mp_dev.bin";

bool readAll(const std::wstring& path, std::string& out) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD size = GetFileSize(h, nullptr), got = 0;
    bool ok = size != INVALID_FILE_SIZE && size <= kMaxFile;
    if (ok) {
        out.resize(size);
        ok = ReadFile(h, out.data(), size, &got, nullptr) && got == size;
    }
    CloseHandle(h);
    return ok;
}

bool writeAll(const std::wstring& path, const char* data, size_t n) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD put = 0;
    bool ok = WriteFile(h, data, static_cast<DWORD>(n), &put, nullptr) && put == n;
    CloseHandle(h);
    return ok;
}

bool download(const std::wstring& url, std::string& out) {
    wchar_t host[256], path[2048];
    URL_COMPONENTS u = {sizeof(u)};
    u.lpszHostName = host;
    u.dwHostNameLength = 256;
    u.lpszUrlPath = path;
    u.dwUrlPathLength = 2048;
    if (!WinHttpCrackUrl(url.c_str(), 0, 0, &u)) return false;
    HINTERNET s = WinHttpOpen(L"starsky-mp", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0);
    if (!s) return false;
    WinHttpSetTimeouts(s, 5000, 5000, 5000, 10000);
    bool ok = false;
    HINTERNET c = WinHttpConnect(s, host, u.nPort, 0);
    HINTERNET r = c ? WinHttpOpenRequest(c, L"GET", path, nullptr, nullptr, nullptr,
                                         u.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0)
                    : nullptr;
    if (r && WinHttpSendRequest(r, nullptr, 0, nullptr, 0, 0, 0) && WinHttpReceiveResponse(r, nullptr)) {
        DWORD status = 0, size = sizeof(status);
        WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &status, &size, nullptr);
        ok = status == 200;
        if (!ok) logf("update: server answered %lu", status);
        char buf[16384];
        DWORD n = 0;
        while (ok && (ok = WinHttpReadData(r, buf, sizeof(buf), &n) != 0) && n) {
            out.append(buf, n);
            if (out.size() > kMaxFile) ok = false;
        }
    } else {
        logf("update: no answer, error %lu", GetLastError());
    }
    if (r) WinHttpCloseHandle(r);
    if (c) WinHttpCloseHandle(c);
    WinHttpCloseHandle(s);
    return ok;
}

bool signedByUs(const std::string& f) {
    static const char hex[] = SHMP_UPDATE_KEY; // x and y, 64 bytes
    static_assert(sizeof(hex) == 129, "public key size");
    unsigned char blob[sizeof(BCRYPT_ECCKEY_BLOB) + 64];
    BCRYPT_ECCKEY_BLOB head = {BCRYPT_ECDSA_PUBLIC_P256_MAGIC, 32};
    memcpy(blob, &head, sizeof(head));
    auto nib = [](char c) { return c <= '9' ? c - '0' : c - 'a' + 10; };
    for (int i = 0; i < 64; i++)
        blob[sizeof(head) + i] = static_cast<unsigned char>(nib(hex[i * 2]) << 4 | nib(hex[i * 2 + 1]));

    if (f.size() <= kHead) return false;
    auto bytes = [&](size_t off) { return reinterpret_cast<unsigned char*>(const_cast<char*>(f.data() + off)); };
    BCRYPT_ALG_HANDLE sha = nullptr, ec = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    BCRYPT_KEY_HANDLE key = nullptr;
    unsigned char digest[32];
    bool ok = BCryptOpenAlgorithmProvider(&sha, BCRYPT_SHA256_ALGORITHM, nullptr, 0) == 0 &&
              BCryptCreateHash(sha, &hash, nullptr, 0, nullptr, 0, 0) == 0 &&
              BCryptHashData(hash, bytes(kSig), static_cast<ULONG>(f.size() - kSig), 0) == 0 &&
              BCryptFinishHash(hash, digest, sizeof(digest), 0) == 0 &&
              BCryptOpenAlgorithmProvider(&ec, BCRYPT_ECDSA_P256_ALGORITHM, nullptr, 0) == 0 &&
              BCryptImportKeyPair(ec, nullptr, BCRYPT_ECCPUBLIC_BLOB, &key, blob, sizeof(blob), 0) == 0 &&
              BCryptVerifySignature(key, nullptr, digest, sizeof(digest), bytes(0), kSig, 0) == 0;
    if (key) BCryptDestroyKey(key);
    if (hash) BCryptDestroyHash(hash);
    if (ec) BCryptCloseAlgorithmProvider(ec, 0);
    if (sha) BCryptCloseAlgorithmProvider(sha, 0);
    return ok;
}

// the build number, 0 for anything that is not a build of ours
uint32_t buildOf(const std::string& f) {
    uint32_t n = 0;
    if (!signedByUs(f)) return 0;
    memcpy(&n, f.data() + kSig, 4);
    return n;
}

struct Tries {
    uint32_t build, count;
};

std::wstring g_triesFile;

DWORD WINAPI survived(LPVOID) {
    Sleep(30000);
    DeleteFileW(g_triesFile.c_str());
    return 0;
}

} // namespace

bool runNewerBuild() {
    wchar_t local[MAX_PATH];
    if (SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, local) != S_OK) return false;
    const std::wstring dir = std::wstring(local) + L"\\starsky-mp";
    CreateDirectoryW(dir.c_str(), nullptr);
    const std::wstring file = dir + L"\\dev.bin", dll = dir + L"\\starsky_mp_dev.dll";
    g_triesFile = dir + L"\\tries";

    // the signature decides, so where it comes from may be changed for testing
    wchar_t url[1024];
    DWORD n = GetEnvironmentVariableW(L"SHMP_UPDATE_URL", url, 1024);
    std::string have, got;
    readAll(file, have);
    uint32_t haveBuild = buildOf(have);
    if (download(n > 0 && n < 1024 ? url : kUrl, got)) {
        uint32_t gotBuild = buildOf(got);
        if (!gotBuild) logf("update: the download is not signed by us, ignored");
        if (gotBuild > haveBuild) {
            have.swap(got);
            haveBuild = gotBuild;
            if (!writeAll(file, have.data(), have.size())) logf("update: cannot save, error %lu", GetLastError());
        }
    }
    logf("update: this is build %d, newest is %u", SHMP_DEV_BUILD, haveBuild);
    if (haveBuild <= SHMP_DEV_BUILD) return false;

    Tries t = {haveBuild, 0};
    std::string old;
    if (readAll(g_triesFile, old) && old.size() == sizeof(t)) {
        Tries o;
        memcpy(&o, old.data(), sizeof(o));
        if (o.build == haveBuild) t.count = o.count;
    }
    if (t.count >= 2) {
        logf("update: build %u closed the game early twice, not using it", haveBuild);
        return false;
    }
    t.count++;
    writeAll(g_triesFile, reinterpret_cast<const char*>(&t), sizeof(t));

    if (!writeAll(dll, have.data() + kHead, have.size() - kHead) || !LoadLibraryW(dll.c_str())) {
        logf("update: cannot load build %u, error %lu", haveBuild, GetLastError());
        return false;
    }
    logf("update: build %u took over", haveBuild);
    HANDLE h = CreateThread(nullptr, 0, survived, nullptr, 0, nullptr);
    if (h) CloseHandle(h);
    return true;
}

} // namespace shmp
