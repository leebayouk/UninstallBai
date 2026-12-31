#include "updater.hpp"
#include "logic.hpp"
#include "win_utils.hpp"

#include <Windows.h>
#include <bcrypt.h>
#include <winhttp.h>

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <vector>

namespace ub {

namespace {

struct ScopedWinHttp {
    HINTERNET h = nullptr;
    ScopedWinHttp() = default;
    explicit ScopedWinHttp(HINTERNET handle) : h(handle) {}
    ~ScopedWinHttp() {
        if (h) WinHttpCloseHandle(h);
    }
    ScopedWinHttp(const ScopedWinHttp&) = delete;
    ScopedWinHttp& operator=(const ScopedWinHttp&) = delete;
};

bool http_get_to_string(const std::wstring& url, std::string& out_body, std::string& out_error) {
    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    wchar_t host[256]{};
    wchar_t path[2048]{};
    uc.lpszHostName = host;
    uc.dwHostNameLength = 256;
    uc.lpszUrlPath = path;
    uc.dwUrlPathLength = 2048;

    if (!WinHttpCrackUrl(url.c_str(), 0, 0, &uc)) {
        out_error = "Invalid URL.";
        return false;
    }

    ScopedWinHttp session(WinHttpOpen(L"UninstallBai-Updater/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0));
    if (!session.h) {
        out_error = "WinHttpOpen failed.";
        return false;
    }
    WinHttpSetTimeouts(session.h, 8000, 8000, 10000, 15000);

    ScopedWinHttp connect(WinHttpConnect(session.h, host, uc.nPort, 0));
    if (!connect.h) {
        out_error = "Connection failed.";
        return false;
    }

    DWORD flags = (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
    ScopedWinHttp req(WinHttpOpenRequest(connect.h, L"GET", path, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags));
    if (!req.h) {
        out_error = "Request open failed.";
        return false;
    }

    DWORD redir_policy = WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP;
    WinHttpSetOption(req.h, WINHTTP_OPTION_REDIRECT_POLICY, &redir_policy, sizeof(redir_policy));
    WinHttpAddRequestHeaders(req.h, L"Accept: application/vnd.github+json\r\n", static_cast<DWORD>(-1), WINHTTP_ADDREQ_FLAG_ADD);

    if (!WinHttpSendRequest(req.h, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !WinHttpReceiveResponse(req.h, nullptr)) {
        out_error = "Network request failed.";
        return false;
    }

    DWORD status = 0;
    DWORD status_sz = sizeof(status);
    if (!WinHttpQueryHeaders(req.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &status, &status_sz, nullptr)) {
        out_error = "Failed to read HTTP status.";
        return false;
    }
    if (status == 404) {
        out_error = "No published releases found yet.";
        return false;
    }
    if (status != 200) {
        out_error = "HTTP status " + std::to_string(status);
        return false;
    }

    out_body.clear();
    char buf[8192];
    DWORD read = 0;
    while (WinHttpReadData(req.h, buf, sizeof(buf), &read) && read > 0) {
        out_body.append(buf, read);
        if (out_body.size() > 4 * 1024 * 1024) break;
    }
    return true;
}

bool http_download_file(const std::wstring& url, const std::wstring& dest_path, UpdateDownloadProgress& progress, std::string& out_error) {
    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    wchar_t host[256]{};
    wchar_t path[2048]{};
    uc.lpszHostName = host;
    uc.dwHostNameLength = 256;
    uc.lpszUrlPath = path;
    uc.dwUrlPathLength = 2048;

    if (!WinHttpCrackUrl(url.c_str(), 0, 0, &uc)) {
        out_error = "Invalid download URL.";
        return false;
    }

    ScopedWinHttp session(WinHttpOpen(L"UninstallBai-Updater/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0));
    if (!session.h) {
        out_error = "WinHttpOpen failed.";
        return false;
    }
    WinHttpSetTimeouts(session.h, 10000, 10000, 15000, 30000);

    ScopedWinHttp connect(WinHttpConnect(session.h, host, uc.nPort, 0));
    if (!connect.h) {
        out_error = "Download connection failed.";
        return false;
    }

    DWORD flags = (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
    ScopedWinHttp req(WinHttpOpenRequest(connect.h, L"GET", path, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags));
    if (!req.h) {
        out_error = "Download request open failed.";
        return false;
    }

    DWORD redir_policy = WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP;
    WinHttpSetOption(req.h, WINHTTP_OPTION_REDIRECT_POLICY, &redir_policy, sizeof(redir_policy));

    if (!WinHttpSendRequest(req.h, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !WinHttpReceiveResponse(req.h, nullptr)) {
        out_error = "Download network error.";
        return false;
    }

    DWORD status = 0;
    DWORD status_sz = sizeof(status);
    if (!WinHttpQueryHeaders(req.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &status, &status_sz, nullptr) ||
        status != 200) {
        out_error = "Download HTTP " + std::to_string(status);
        return false;
    }

    DWORD content_len = 0;
    DWORD len_sz = sizeof(content_len);
    WinHttpQueryHeaders(req.h, WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &content_len, &len_sz, nullptr);

    std::ofstream ofs{ std::filesystem::path(dest_path), std::ios::binary | std::ios::trunc };
    if (!ofs.is_open()) {
        out_error = "Cannot write update file.";
        return false;
    }

    char buf[16384];
    DWORD read = 0;
    uint64_t total_read = 0;
    bool write_ok = true;
    constexpr uint64_t kMaxUpdateBytes = 64ULL * 1024ULL * 1024ULL;
    while (!progress.cancel.load() && WinHttpReadData(req.h, buf, sizeof(buf), &read) && read > 0) {
        if (total_read + read > kMaxUpdateBytes) {
            ofs.close();
            DeleteFileW(dest_path.c_str());
            out_error = "Update binary exceeds 64 MB safety limit.";
            return false;
        }
        ofs.write(buf, static_cast<std::streamsize>(read));
        if (!ofs.good()) {
            write_ok = false;
            break;
        }
        total_read += read;
        if (content_len > 0) {
            progress.fraction.store(std::min(0.95f, static_cast<float>(total_read) / static_cast<float>(content_len)));
        } else {
            progress.fraction.store(std::min(0.90f, static_cast<float>(total_read) / (4.0f * 1024.0f * 1024.0f)));
        }
    }

    ofs.flush();
    write_ok = write_ok && ofs.good();
    ofs.close();

    if (progress.cancel.load()) {
        DeleteFileW(dest_path.c_str());
        out_error = "Update cancelled.";
        return false;
    }
    if (!write_ok) {
        DeleteFileW(dest_path.c_str());
        out_error = "Disk write failed while saving update.";
        return false;
    }
    if (total_read < 65536) {
        DeleteFileW(dest_path.c_str());
        out_error = "Downloaded binary is unexpectedly small.";
        return false;
    }
    return true;
}

std::string compute_file_sha256(const std::wstring& path) {
    std::ifstream ifs{ std::filesystem::path(path), std::ios::binary };
    if (!ifs.is_open()) return {};

    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    if (!BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0))) {
        return {};
    }

    DWORD obj_len = 0, data_len = 0, hash_len = 0;
    bool props_ok =
        BCRYPT_SUCCESS(BCryptGetProperty(alg, BCRYPT_OBJECT_LENGTH, reinterpret_cast<PUCHAR>(&obj_len), sizeof(obj_len), &data_len, 0)) &&
        BCRYPT_SUCCESS(BCryptGetProperty(alg, BCRYPT_HASH_LENGTH, reinterpret_cast<PUCHAR>(&hash_len), sizeof(hash_len), &data_len, 0)) &&
        obj_len > 0 && hash_len > 0;

    if (!props_ok) {
        BCryptCloseAlgorithmProvider(alg, 0);
        return {};
    }

    std::vector<UCHAR> obj(obj_len);
    std::vector<UCHAR> digest(hash_len);

    if (!BCRYPT_SUCCESS(BCryptCreateHash(alg, &hash, obj.data(), obj_len, nullptr, 0, 0))) {
        BCryptCloseAlgorithmProvider(alg, 0);
        return {};
    }

    char buf[16384];
    bool hash_ok = true;
    while (ifs.good()) {
        ifs.read(buf, sizeof(buf));
        std::streamsize n = ifs.gcount();
        if (n > 0) {
            if (!BCRYPT_SUCCESS(BCryptHashData(hash, reinterpret_cast<PUCHAR>(buf), static_cast<ULONG>(n), 0))) {
                hash_ok = false;
                break;
            }
        }
    }

    std::string hex_out;
    if (hash_ok && BCRYPT_SUCCESS(BCryptFinishHash(hash, digest.data(), hash_len, 0))) {
        static constexpr char hex[] = "0123456789abcdef";
        hex_out.reserve(static_cast<size_t>(hash_len) * 2u);
        for (UCHAR b : digest) {
            hex_out.push_back(hex[b >> 4]);
            hex_out.push_back(hex[b & 0x0F]);
        }
    }

    BCryptDestroyHash(hash);
    BCryptCloseAlgorithmProvider(alg, 0);
    return hex_out;
}

} // namespace

void cleanup_previous_update_files() {
    std::wstring self = get_self_exe_path();
    if (self.empty()) return;
    DeleteFileW((self + L".old").c_str());
    DeleteFileW((self + L".new").c_str());
}

UpdateInfo check_for_updates(const std::string& current_version, const std::string& github_repo) {
    UpdateInfo info;
    if (github_repo.empty() || github_repo.find('/') == std::string::npos) {
        info.error = "GitHub repository not configured.";
        return info;
    }

    std::wstring url = L"https://api.github.com/repos/" + utf8_to_wide(github_repo) + L"/releases/latest";
    std::string body;
    if (!http_get_to_string(url, body, info.error)) {
        return info;
    }

    info.latest_version = extract_json_string(body, "tag_name");
    info.release_notes = extract_json_string(body, "body");
    if (info.latest_version.empty()) {
        info.error = "No published releases found.";
        return info;
    }

    size_t pos = 0;
    while (true) {
        size_t next = 0;
        std::string dl = extract_json_string(body, "browser_download_url", pos, &next);
        if (dl.empty()) break;
        pos = next;

        std::string lower = to_lower_ascii(dl);
        if (lower.ends_with("uninstallbai.exe")) {
            info.download_url = dl;
        } else if (lower.ends_with("uninstallbai.exe.sha256")) {
            info.sha256_url = dl;
        }
    }

    if (is_newer_version(info.latest_version, current_version) && !info.download_url.empty()) {
        info.available = true;
    }
    return info;
}

UpdateApplyResult download_and_apply_update(const UpdateInfo& info, UpdateDownloadProgress& progress) {
    UpdateApplyResult result;
    std::wstring self_path = get_self_exe_path();
    if (self_path.empty()) {
        result.error = "Could not resolve executable path.";
        return result;
    }

    std::wstring new_path = self_path + L".new";
    if (!http_download_file(utf8_to_wide(info.download_url), new_path, progress, result.error)) {
        return result;
    }

    if (!info.sha256_url.empty()) {
        std::string expected_body;
        std::string sha_err;
        if (!http_get_to_string(utf8_to_wide(info.sha256_url), expected_body, sha_err)) {
            DeleteFileW(new_path.c_str());
            result.error = "Could not fetch SHA-256 checksum: " + sha_err;
            return result;
        }
        std::string expected;
        for (char c : expected_body) {
            if (std::isxdigit(static_cast<unsigned char>(c))) {
                expected.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
                if (expected.size() == 64) break;
            } else if (!expected.empty()) {
                break;
            }
        }
        std::string actual = compute_file_sha256(new_path);
        if (expected.size() != 64 || actual != expected) {
            DeleteFileW(new_path.c_str());
            result.error = "SHA-256 verification failed. Update aborted.";
            return result;
        }
    }

    progress.fraction.store(1.0f);

    std::wstring old_path = self_path + L".old";
    DeleteFileW(old_path.c_str());
    if (!MoveFileExW(self_path.c_str(), old_path.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        DeleteFileW(new_path.c_str());
        result.error = "Could not stage executable swap.";
        return result;
    }
    if (!MoveFileExW(new_path.c_str(), self_path.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        MoveFileExW(old_path.c_str(), self_path.c_str(), MOVEFILE_REPLACE_EXISTING);
        result.error = "Could not place updated binary.";
        return result;
    }

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    std::wstring launch = L"\"" + self_path + L"\" --relaunch";
    if (!CreateProcessW(nullptr, launch.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
        // Roll back so the user is never left with a non-launchable binary
        MoveFileExW(self_path.c_str(), new_path.c_str(), MOVEFILE_REPLACE_EXISTING);
        MoveFileExW(old_path.c_str(), self_path.c_str(), MOVEFILE_REPLACE_EXISTING);
        DeleteFileW(new_path.c_str());
        result.error = "Failed to relaunch updated binary. Rolled back safely.";
        return result;
    }

    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    result.applied = true;
    return result;
}

} // namespace ub
