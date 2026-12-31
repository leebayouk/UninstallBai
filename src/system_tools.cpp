#include "system_tools.hpp"
#include "logic.hpp"
#include "settings.hpp"
#include "win_utils.hpp"

#include <Windows.h>
#include <ObjIdl.h>
#include <ShObjIdl.h>
#include <ShlObj.h>
#include <SoftPub.h>
#include <TlHelp32.h>
#include <WinTrust.h>
#include <shellapi.h>
#include <wincrypt.h>

#include <algorithm>
#include <filesystem>
#include <unordered_set>

namespace fs = std::filesystem;

namespace ub {

namespace {

std::wstring normalize_dir_w(std::wstring p) {
    for (wchar_t& c : p) {
        if (c == L'/') c = L'\\';
        c = static_cast<wchar_t>(towlower(c));
    }
    while (p.size() > 3 && p.back() == L'\\') p.pop_back();
    return p;
}

std::wstring query_process_image_path(DWORD pid) {
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h) return {};
    wchar_t buf[1024]{};
    DWORD sz = static_cast<DWORD>(std::size(buf));
    std::wstring out;
    if (QueryFullProcessImageNameW(h, 0, buf, &sz)) {
        out.assign(buf, sz);
    }
    CloseHandle(h);
    return out;
}

std::wstring extract_first_exe(const std::string& raw_utf8) {
    if (raw_utf8.empty()) return {};
    std::wstring s = utf8_to_wide(raw_utf8);
    s = expand_env_w(s);

    size_t comma = s.rfind(L',');
    if (comma != std::wstring::npos && comma + 1 < s.size()) {
        wchar_t ch = s[comma + 1];
        if (ch == L'-' || iswdigit(ch)) s = s.substr(0, comma);
    }

    while (!s.empty() && s.front() == L' ') s.erase(s.begin());
    std::wstring path;
    if (!s.empty() && s.front() == L'"') {
        size_t q = s.find(L'"', 1);
        if (q != std::wstring::npos) path = s.substr(1, q - 1);
    } else {
        std::wstring lower = s;
        for (wchar_t& c : lower) c = static_cast<wchar_t>(towlower(c));
        size_t exe = lower.find(L".exe");
        if (exe != std::wstring::npos) path = s.substr(0, exe + 4);
    }

    std::wstring lower = path;
    for (wchar_t& c : lower) c = static_cast<wchar_t>(towlower(c));
    if (lower.find(L"msiexec.exe") != std::wstring::npos ||
        lower.find(L"cmd.exe") != std::wstring::npos ||
        lower.find(L"powershell.exe") != std::wstring::npos ||
        lower.find(L"rundll32.exe") != std::wstring::npos) {
        return {};
    }
    return path;
}

std::string query_signer_name(const std::wstring& exe_path) {
    DWORD encoding = 0, content_type = 0, format_type = 0;
    HCERTSTORE store = nullptr;
    HCRYPTMSG msg = nullptr;
    if (!CryptQueryObject(
            CERT_QUERY_OBJECT_FILE,
            exe_path.c_str(),
            CERT_QUERY_CONTENT_FLAG_PKCS7_SIGNED_EMBED,
            CERT_QUERY_FORMAT_FLAG_BINARY,
            0, &encoding, &content_type, &format_type,
            &store, &msg, nullptr)) {
        return {};
    }

    std::string signer_name;
    DWORD signer_size = 0;
    if (CryptMsgGetParam(msg, CMSG_SIGNER_INFO_PARAM, 0, nullptr, &signer_size) && signer_size > 0) {
        std::vector<BYTE> buf(signer_size);
        if (CryptMsgGetParam(msg, CMSG_SIGNER_INFO_PARAM, 0, buf.data(), &signer_size)) {
            auto* si = reinterpret_cast<PCMSG_SIGNER_INFO>(buf.data());
            CERT_INFO ci{};
            ci.Issuer = si->Issuer;
            ci.SerialNumber = si->SerialNumber;
            PCCERT_CONTEXT cert = CertFindCertificateInStore(
                store, X509_ASN_ENCODING | PKCS_7_ASN_ENCODING, 0, CERT_FIND_SUBJECT_CERT, &ci, nullptr
            );
            if (cert) {
                wchar_t name_buf[256]{};
                if (CertGetNameStringW(cert, CERT_NAME_SIMPLE_DISPLAY_TYPE, 0, nullptr, name_buf, 256) > 1) {
                    signer_name = wide_to_utf8(name_buf);
                }
                CertFreeCertificateContext(cert);
            }
        }
    }

    if (msg) CryptMsgClose(msg);
    if (store) CertCloseStore(store, 0);
    return signer_name;
}

bool read_startup_approved_enabled(HKEY root, const wchar_t* approved_subkey, REGSAM sam, const std::wstring& value_name) {
    HKEY key = nullptr;
    if (RegOpenKeyExW(root, approved_subkey, 0, KEY_READ | sam, &key) != ERROR_SUCCESS) {
        return true;
    }
    BYTE data[32]{};
    DWORD sz = sizeof(data);
    DWORD type = 0;
    bool enabled = true;
    if (RegQueryValueExW(key, value_name.c_str(), nullptr, &type, data, &sz) == ERROR_SUCCESS &&
        type == REG_BINARY && sz >= 4) {
        // Windows Task Manager convention: even first byte (0x02/0x06) = enabled, odd (0x03/0x07) = disabled
        enabled = ((data[0] & 1) == 0);
    }
    RegCloseKey(key);
    return enabled;
}

void enumerate_run_key(
    HKEY root,
    const wchar_t* run_subkey,
    const wchar_t* approved_subkey,
    REGSAM sam,
    StartupSource src,
    const std::string& label,
    std::vector<StartupItem>& out
) {
    HKEY key = nullptr;
    if (RegOpenKeyExW(root, run_subkey, 0, KEY_READ | sam, &key) != ERROR_SUCCESS) return;

    DWORD val_count = 0, max_name = 0, max_data = 0;
    if (RegQueryInfoKeyW(key, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
                         &val_count, &max_name, &max_data, nullptr, nullptr) == ERROR_SUCCESS) {
        if (val_count > 512) val_count = 512;
        std::wstring name_buf(max_name + 2, L'\0');
        std::vector<BYTE> data_buf(max_data + 4, 0);

        for (DWORD i = 0; i < val_count; ++i) {
            DWORD name_len = static_cast<DWORD>(name_buf.size());
            DWORD data_len = static_cast<DWORD>(data_buf.size());
            DWORD type = 0;
            if (RegEnumValueW(key, i, name_buf.data(), &name_len, nullptr, &type, data_buf.data(), &data_len) != ERROR_SUCCESS) {
                continue;
            }
            if (type != REG_SZ && type != REG_EXPAND_SZ) continue;

            std::wstring wname(name_buf.data(), name_len);
            std::wstring wcmd(reinterpret_cast<const wchar_t*>(data_buf.data()), data_len / sizeof(wchar_t));
            while (!wcmd.empty() && wcmd.back() == L'\0') wcmd.pop_back();

            StartupItem item;
            item.source = src;
            item.name = wide_to_utf8(wname);
            item.command = wide_to_utf8(wcmd);
            item.location_label = label;
            item.id = label + "\\" + item.name;
            item.enabled = read_startup_approved_enabled(root, approved_subkey, sam, wname);
            out.push_back(std::move(item));
        }
    }
    RegCloseKey(key);
}

void enumerate_startup_folder(
    REFKNOWNFOLDERID folder_id,
    HKEY approved_root,
    StartupSource src,
    const std::string& label,
    std::vector<StartupItem>& out
) {
    std::wstring dir = get_known_folder_w(folder_id);
    if (dir.empty()) return;
    std::error_code ec;
    if (!fs::exists(dir, ec) || !fs::is_directory(dir, ec)) return;

    for (const auto& entry : fs::directory_iterator(dir, fs::directory_options::skip_permission_denied, ec)) {
        if (!entry.is_regular_file(ec)) continue;
        std::wstring fname = entry.path().filename().wstring();
        std::string lower = to_lower_ascii(wide_to_utf8(fname));
        if (lower == "desktop.ini") continue;

        StartupItem item;
        item.source = src;
        item.name = wide_to_utf8(fname);
        item.file_path = wide_to_utf8(entry.path().wstring());
        item.command = item.file_path;
        item.location_label = label;
        item.id = label + "\\" + item.name;
        item.enabled = read_startup_approved_enabled(
            approved_root,
            L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\StartupFolder",
            0,
            fname
        );
        out.push_back(std::move(item));
    }
}

bool is_protected_empty_dir(const std::wstring& wpath) {
    std::string lower = to_lower_ascii(wide_to_utf8(wpath));
    if (lower.size() <= 8) return true;
    static const char* kSkip[] = {
        "\\microsoft", "\\windows", "\\common files", "\\windowsapps",
        "\\packages", "\\temp", "\\cache", "\\crashdumps", "\\nvidia", "\\amd", "\\intel"
    };
    for (const char* s : kSkip) {
        if (lower.find(s) != std::string::npos) return true;
    }
    return false;
}

bool is_directory_empty_safe(const fs::path& dir) {
    std::error_code ec;
    auto it = fs::directory_iterator(dir, fs::directory_options::skip_permission_denied, ec);
    if (ec) return false;
    return it == fs::directory_iterator();
}

bool is_dead_shortcut(IShellLinkW* sl, IPersistFile* pf, const std::wstring& lnk_path, std::string& out_target) {
    if (FAILED(pf->Load(lnk_path.c_str(), STGM_READ))) return false;

    wchar_t target[MAX_PATH]{};
    WIN32_FIND_DATAW wfd{};
    HRESULT hr = sl->GetPath(target, MAX_PATH, &wfd, SLGP_RAWPATH);
    if (FAILED(hr) || target[0] == L'\0') return false;

    std::wstring expanded = target;
    if (expanded.find(L'%') != std::wstring::npos) {
        DWORD needed = ExpandEnvironmentStringsW(expanded.c_str(), nullptr, 0);
        if (needed > 1) {
            std::wstring tmp(needed, L'\0');
            if (ExpandEnvironmentStringsW(expanded.c_str(), tmp.data(), needed) > 0) {
                while (!tmp.empty() && tmp.back() == L'\0') tmp.pop_back();
                expanded = std::move(tmp);
            }
        }
    }

    // Only flag local drive paths (skip network/UNC or shell URIs)
    if (expanded.size() < 3 || expanded[1] != L':' || expanded[2] != L'\\') return false;

    // Ignore WOW64 System32 redirection false positives
    std::string lower = to_lower_ascii(wide_to_utf8(expanded));
    if (lower.find("\\windows\\system32\\") != std::string::npos) return false;

    DWORD attr = GetFileAttributesW(expanded.c_str());
    if (attr == INVALID_FILE_ATTRIBUTES) {
        DWORD err = GetLastError();
        if (err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND) {
            out_target = wide_to_utf8(expanded);
            return true;
        }
    }
    return false;
}

} // namespace

bool is_process_elevated() {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
        return false;
    }
    TOKEN_ELEVATION elev{};
    DWORD sz = sizeof(elev);
    bool elevated = false;
    if (GetTokenInformation(token, TokenElevation, &elev, sizeof(elev), &sz)) {
        elevated = (elev.TokenIsElevated != 0);
    }
    CloseHandle(token);
    return elevated;
}

bool relaunch_as_admin() {
    std::wstring self = get_self_exe_path();
    if (self.empty()) return false;
    HINSTANCE res = ShellExecuteW(nullptr, L"runas", self.c_str(), L"--relaunch", nullptr, SW_SHOWNORMAL);
    return reinterpret_cast<intptr_t>(res) > 32;
}

std::vector<RunningProcInfo> find_running_processes_in_dir(const std::string& install_dir) {
    std::vector<RunningProcInfo> result;
    if (install_dir.empty()) return result;

    std::wstring target_dir = normalize_dir_w(utf8_to_wide(install_dir));
    if (target_dir.size() <= 5) return result;
    target_dir.push_back(L'\\');

    DWORD self_pid = GetCurrentProcessId();
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return result;

    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    if (Process32FirstW(snap, &pe)) {
        do {
            if (pe.th32ProcessID == 0 || pe.th32ProcessID == self_pid) continue;
            std::wstring img = query_process_image_path(pe.th32ProcessID);
            if (img.empty()) continue;

            std::wstring img_norm = normalize_dir_w(img);
            if (img_norm.rfind(target_dir, 0) == 0) {
                RunningProcInfo info;
                info.pid = pe.th32ProcessID;
                info.name = wide_to_utf8(pe.szExeFile);
                info.exe_path = wide_to_utf8(img);
                result.push_back(std::move(info));
            }
        } while (Process32NextW(snap, &pe));
    }

    CloseHandle(snap);
    return result;
}

int kill_processes(const std::vector<DWORD>& pids) {
    int killed = 0;
    for (DWORD pid : pids) {
        HANDLE h = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, pid);
        if (!h) continue;
        if (TerminateProcess(h, 1)) {
            WaitForSingleObject(h, 2000);
            ++killed;
        }
        CloseHandle(h);
    }
    return killed;
}

SignatureInfo verify_app_signature(const InstalledApp& app) {
    SignatureInfo info;
    info.checked = true;

    std::wstring target = extract_first_exe(app.uninstall_string);
    if (target.empty()) target = extract_first_exe(app.display_icon);
    if (target.empty() || GetFileAttributesW(target.c_str()) == INVALID_FILE_ATTRIBUTES) {
        info.status = "No verifiable binary";
        return info;
    }

    WINTRUST_FILE_INFO file_info{};
    file_info.cbStruct = sizeof(file_info);
    file_info.pcwszFilePath = target.c_str();

    WINTRUST_DATA wt{};
    wt.cbStruct = sizeof(wt);
    wt.dwUIChoice = WTD_UI_NONE;
    wt.fdwRevocationChecks = WTD_REVOKE_NONE;
    wt.dwUnionChoice = WTD_CHOICE_FILE;
    wt.pFile = &file_info;
    wt.dwStateAction = WTD_STATEACTION_VERIFY;
    wt.dwProvFlags = WTD_CACHE_ONLY_URL_RETRIEVAL;

    GUID action = WINTRUST_ACTION_GENERIC_VERIFY_V2;
    LONG st = WinVerifyTrust(nullptr, &action, &wt);

    wt.dwStateAction = WTD_STATEACTION_CLOSE;
    WinVerifyTrust(nullptr, &action, &wt);

    if (st == ERROR_SUCCESS) {
        info.valid = true;
        info.signer = query_signer_name(target);
        info.status = info.signer.empty() ? "Signed (Verified)" : ("Signed: " + info.signer);
    } else if (st == TRUST_E_NOSIGNATURE) {
        info.valid = false;
        info.status = "Unsigned";
    } else {
        info.valid = false;
        info.status = "Signature untrusted";
    }
    return info;
}

std::vector<StartupItem> scan_startup_items() {
    std::vector<StartupItem> items;
    items.reserve(64);

    constexpr const wchar_t* kRunKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
    constexpr const wchar_t* kAppRun = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\Run";
    constexpr const wchar_t* kAppRun32 = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\Run32";

    enumerate_run_key(HKEY_CURRENT_USER,  kRunKey, kAppRun,   0,               StartupSource::HKCU_Run,   "HKCU Run",        items);
    enumerate_run_key(HKEY_LOCAL_MACHINE, kRunKey, kAppRun,   KEY_WOW64_64KEY, StartupSource::HKLM_Run64, "HKLM Run (64)",   items);
    enumerate_run_key(HKEY_LOCAL_MACHINE, kRunKey, kAppRun32, KEY_WOW64_32KEY, StartupSource::HKLM_Run32, "HKLM Run (32)",   items);
    enumerate_startup_folder(FOLDERID_Startup,       HKEY_CURRENT_USER,  StartupSource::UserFolder,   "Startup (User)", items);
    enumerate_startup_folder(FOLDERID_CommonStartup, HKEY_LOCAL_MACHINE, StartupSource::CommonFolder, "Startup (All)",  items);

    std::sort(items.begin(), items.end(), [](const StartupItem& a, const StartupItem& b) {
        return _stricmp(a.name.c_str(), b.name.c_str()) < 0;
    });
    return items;
}

bool set_startup_item_enabled(StartupItem& item, bool enabled) {
    HKEY root = HKEY_CURRENT_USER;
    const wchar_t* subkey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\Run";
    REGSAM sam = 0;

    switch (item.source) {
        case StartupSource::HKCU_Run:
            root = HKEY_CURRENT_USER;
            subkey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\Run";
            break;
        case StartupSource::HKLM_Run64:
            root = HKEY_LOCAL_MACHINE;
            subkey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\Run";
            sam = KEY_WOW64_64KEY;
            break;
        case StartupSource::HKLM_Run32:
            root = HKEY_LOCAL_MACHINE;
            subkey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\Run32";
            sam = KEY_WOW64_32KEY;
            break;
        case StartupSource::UserFolder:
            root = HKEY_CURRENT_USER;
            subkey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\StartupFolder";
            break;
        case StartupSource::CommonFolder:
            root = HKEY_LOCAL_MACHINE;
            subkey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\StartupFolder";
            break;
    }

    HKEY key = nullptr;
    if (RegCreateKeyExW(root, subkey, 0, nullptr, 0, KEY_SET_VALUE | sam, nullptr, &key, nullptr) != ERROR_SUCCESS) {
        return false;
    }

    BYTE blob[12]{};
    blob[0] = enabled ? 0x02 : 0x03;
    std::wstring wname = utf8_to_wide(item.name);
    LSTATUS st = RegSetValueExW(key, wname.c_str(), 0, REG_BINARY, blob, sizeof(blob));
    RegCloseKey(key);

    if (st == ERROR_SUCCESS) {
        item.enabled = enabled;
        return true;
    }
    return false;
}

bool delete_startup_item(const StartupItem& item) {
    if (item.source == StartupSource::UserFolder || item.source == StartupSource::CommonFolder) {
        if (item.file_path.empty()) return false;
        return delete_path_shell(utf8_to_wide(item.file_path), true);
    }

    HKEY root = (item.source == StartupSource::HKCU_Run) ? HKEY_CURRENT_USER : HKEY_LOCAL_MACHINE;
    REGSAM sam = (item.source == StartupSource::HKLM_Run64) ? KEY_WOW64_64KEY :
                 (item.source == StartupSource::HKLM_Run32 ? KEY_WOW64_32KEY : 0);

    HKEY key = nullptr;
    if (RegOpenKeyExW(root, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, KEY_SET_VALUE | sam, &key) != ERROR_SUCCESS) {
        return false;
    }
    std::wstring wname = utf8_to_wide(item.name);
    LSTATUS st = RegDeleteValueW(key, wname.c_str());
    RegCloseKey(key);
    return (st == ERROR_SUCCESS || st == ERROR_FILE_NOT_FOUND);
}

namespace {

void scan_broken_app_paths(
    HKEY root,
    REGSAM view,
    const char* hive_label,
    std::vector<JunkItem>& out,
    std::unordered_set<std::string>& seen,
    JunkScanProgress& progress
) {
    if (progress.cancel.load()) return;
    constexpr const wchar_t* kAppPaths = L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\App Paths";
    HKEY key = nullptr;
    if (RegOpenKeyExW(root, kAppPaths, 0, KEY_READ | view, &key) != ERROR_SUCCESS) return;

    DWORD count = 0, max_len = 0;
    if (RegQueryInfoKeyW(key, nullptr, nullptr, nullptr, &count, &max_len,
                         nullptr, nullptr, nullptr, nullptr, nullptr, nullptr) == ERROR_SUCCESS) {
        if (count > 2048) count = 2048;
        std::wstring buf(max_len + 2, L'\0');
        for (DWORD i = 0; i < count && !progress.cancel.load(); ++i) {
            DWORD len = static_cast<DWORD>(buf.size());
            if (RegEnumKeyExW(key, i, buf.data(), &len, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) continue;
            std::wstring sub(buf.data(), len);
            HKEY sub_h = nullptr;
            if (RegOpenKeyExW(key, sub.c_str(), 0, KEY_READ | view, &sub_h) != ERROR_SUCCESS) continue;

            wchar_t val_buf[1024]{};
            DWORD val_sz = sizeof(val_buf);
            DWORD val_type = 0;
            LSTATUS st = RegQueryValueExW(sub_h, nullptr, nullptr, &val_type, reinterpret_cast<BYTE*>(val_buf), &val_sz);
            RegCloseKey(sub_h);

            if (st != ERROR_SUCCESS || (val_type != REG_SZ && val_type != REG_EXPAND_SZ)) continue;
            std::wstring expanded = expand_env_w(val_buf);
            std::string target = extract_registry_file_target(wide_to_utf8(expanded));
            if (target.empty() || !is_safe_reg_cleaner_target(target)) continue;

            std::wstring wtarget = utf8_to_wide(target);
            if (GetFileAttributesW(wtarget.c_str()) == INVALID_FILE_ATTRIBUTES) {
                std::string full_sub = "SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\App Paths\\" + wide_to_utf8(sub);
                std::string disp = std::string(hive_label) + "\\" + full_sub;
                if (seen.insert("regk|" + to_lower_ascii(disp)).second) {
                    JunkItem item;
                    item.kind = JunkKind::BrokenRegKey;
                    item.path = disp;
                    item.detail = "Broken App Path (missing: " + target + ")";
                    item.selected = true;
                    item.reg_root = root;
                    item.reg_view = view;
                    item.reg_subkey = full_sub;
                    out.push_back(std::move(item));
                    progress.found_count.fetch_add(1);
                }
            }
        }
    }
    RegCloseKey(key);
}

void scan_missing_shared_dlls(
    REGSAM view,
    const char* hive_label,
    std::vector<JunkItem>& out,
    std::unordered_set<std::string>& seen,
    JunkScanProgress& progress
) {
    if (progress.cancel.load()) return;
    constexpr const wchar_t* kSharedDlls = L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\SharedDLLs";
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, kSharedDlls, 0, KEY_READ | view, &key) != ERROR_SUCCESS) return;

    DWORD val_count = 0, max_name_len = 0;
    if (RegQueryInfoKeyW(key, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
                         &val_count, &max_name_len, nullptr, nullptr, nullptr) == ERROR_SUCCESS) {
        if (val_count > 4096) val_count = 4096;
        std::wstring name_buf(max_name_len + 2, L'\0');
        for (DWORD i = 0; i < val_count && !progress.cancel.load(); ++i) {
            DWORD nlen = static_cast<DWORD>(name_buf.size());
            DWORD type = 0;
            if (RegEnumValueW(key, i, name_buf.data(), &nlen, nullptr, &type, nullptr, nullptr) != ERROR_SUCCESS) continue;
            std::wstring wname(name_buf.data(), nlen);
            std::string raw_name = wide_to_utf8(wname);
            std::string target = extract_registry_file_target(raw_name);
            if (target.empty() || !is_safe_reg_cleaner_target(target)) continue;

            if (GetFileAttributesW(utf8_to_wide(target).c_str()) == INVALID_FILE_ATTRIBUTES) {
                std::string disp = std::string(hive_label) + "\\SharedDLLs -> " + raw_name;
                if (seen.insert("regv|" + to_lower_ascii(disp)).second) {
                    JunkItem item;
                    item.kind = JunkKind::BrokenRegValue;
                    item.path = disp;
                    item.detail = "Missing Shared DLL";
                    item.selected = true;
                    item.reg_root = HKEY_LOCAL_MACHINE;
                    item.reg_view = view;
                    item.reg_subkey = "SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\SharedDLLs";
                    item.reg_value_name = raw_name;
                    out.push_back(std::move(item));
                    progress.found_count.fetch_add(1);
                }
            }
        }
    }
    RegCloseKey(key);
}

void scan_stale_mui_cache(
    std::vector<JunkItem>& out,
    std::unordered_set<std::string>& seen,
    JunkScanProgress& progress
) {
    if (progress.cancel.load()) return;
    constexpr const wchar_t* kMuiKey = L"Software\\Classes\\Local Settings\\Software\\Microsoft\\Windows\\Shell\\MuiCache";
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kMuiKey, 0, KEY_READ, &key) != ERROR_SUCCESS) return;

    DWORD val_count = 0, max_name_len = 0;
    if (RegQueryInfoKeyW(key, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
                         &val_count, &max_name_len, nullptr, nullptr, nullptr) == ERROR_SUCCESS) {
        if (val_count > 4096) val_count = 4096;
        std::wstring name_buf(max_name_len + 2, L'\0');
        for (DWORD i = 0; i < val_count && !progress.cancel.load(); ++i) {
            DWORD nlen = static_cast<DWORD>(name_buf.size());
            DWORD type = 0;
            if (RegEnumValueW(key, i, name_buf.data(), &nlen, nullptr, &type, nullptr, nullptr) != ERROR_SUCCESS) continue;
            std::wstring wname(name_buf.data(), nlen);
            std::string raw_name = wide_to_utf8(wname);
            std::string target = extract_registry_file_target(raw_name);
            if (target.empty() || !is_safe_reg_cleaner_target(target)) continue;
            if (!to_lower_ascii(target).ends_with(".exe")) continue;

            if (GetFileAttributesW(utf8_to_wide(target).c_str()) == INVALID_FILE_ATTRIBUTES) {
                std::string disp = "HKCU\\MuiCache -> " + raw_name;
                if (seen.insert("regv|" + to_lower_ascii(disp)).second) {
                    JunkItem item;
                    item.kind = JunkKind::BrokenRegValue;
                    item.path = disp;
                    item.detail = "Stale MUI Cache (missing exe)";
                    item.selected = true;
                    item.reg_root = HKEY_CURRENT_USER;
                    item.reg_view = 0;
                    item.reg_subkey = "Software\\Classes\\Local Settings\\Software\\Microsoft\\Windows\\Shell\\MuiCache";
                    item.reg_value_name = raw_name;
                    out.push_back(std::move(item));
                    progress.found_count.fetch_add(1);
                }
            }
        }
    }
    RegCloseKey(key);
}

} // namespace

std::vector<JunkItem> scan_junk_items(JunkScanProgress& progress) {
    HRESULT com_hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    bool com_init = SUCCEEDED(com_hr);

    progress.fraction.store(0.05f);
    progress.found_count.store(0);
    std::vector<JunkItem> out;
    std::unordered_set<std::string> seen;

    struct DirTarget { KNOWNFOLDERID id; const char* label; float prog; };
    const DirTarget empty_roots[] = {
        { FOLDERID_ProgramFiles,    "Program Files",    0.14f },
        { FOLDERID_ProgramFilesX86, "Program Files x86",0.22f },
        { FOLDERID_RoamingAppData,  "AppData\\Roaming", 0.30f },
        { FOLDERID_LocalAppData,    "AppData\\Local",   0.38f }
    };

    for (const auto& t : empty_roots) {
        if (progress.cancel.load()) break;
        std::wstring base = get_known_folder_w(t.id);
        std::error_code ec;
        if (!base.empty() && fs::exists(base, ec)) {
            for (const auto& e : fs::directory_iterator(base, fs::directory_options::skip_permission_denied, ec)) {
                if (progress.cancel.load()) break;
                if (!e.is_directory(ec)) continue;
                DWORD attr = GetFileAttributesW(e.path().c_str());
                if (attr == INVALID_FILE_ATTRIBUTES || (attr & FILE_ATTRIBUTE_REPARSE_POINT)) continue;
                if (is_protected_empty_dir(e.path().wstring())) continue;

                if (is_directory_empty_safe(e.path())) {
                    std::string p = wide_to_utf8(e.path().wstring());
                    if (seen.insert(to_lower_ascii(p)).second) {
                        JunkItem item;
                        item.kind = JunkKind::EmptyDirectory;
                        item.path = std::move(p);
                        item.detail = t.label;
                        item.selected = true;
                        out.push_back(std::move(item));
                        progress.found_count.fetch_add(1);
                    }
                }
            }
        }
        progress.fraction.store(t.prog);
    }

    // Dead .lnk shortcuts
    IShellLinkW* sl = nullptr;
    IPersistFile* pf = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW, reinterpret_cast<void**>(&sl))) && sl) {
        sl->QueryInterface(IID_IPersistFile, reinterpret_cast<void**>(&pf));
    }

    if (sl && pf) {
        const DirTarget lnk_roots[] = {
            { FOLDERID_Desktop,        "Desktop",          0.48f },
            { FOLDERID_Programs,       "Start Menu (User)",0.56f },
            { FOLDERID_CommonPrograms, "Start Menu (All)", 0.64f }
        };
        for (const auto& t : lnk_roots) {
            if (progress.cancel.load()) break;
            std::wstring base = get_known_folder_w(t.id);
            std::error_code ec;
            if (!base.empty() && fs::exists(base, ec)) {
                fs::recursive_directory_iterator it(base, fs::directory_options::skip_permission_denied, ec);
                fs::recursive_directory_iterator end;
                for (; !ec && it != end && !progress.cancel.load(); it.increment(ec)) {
                    if (!it->is_regular_file(ec)) continue;
                    std::string ext = to_lower_ascii(wide_to_utf8(it->path().extension().wstring()));
                    if (ext != ".lnk") continue;

                    std::string missing_target;
                    if (is_dead_shortcut(sl, pf, it->path().wstring(), missing_target)) {
                        std::string p = wide_to_utf8(it->path().wstring());
                        if (seen.insert(to_lower_ascii(p)).second) {
                            JunkItem item;
                            item.kind = JunkKind::DeadShortcut;
                            item.path = std::move(p);
                            item.detail = "Missing: " + missing_target;
                            item.selected = true;
                            out.push_back(std::move(item));
                            progress.found_count.fetch_add(1);
                        }
                    }
                }
            }
            progress.fraction.store(t.prog);
        }
    }

    if (pf) pf->Release();
    if (sl) sl->Release();
    if (com_init) CoUninitialize();

    // Registry Cleaner (safe broken App Paths, missing SharedDLLs, stale MuiCache)
    scan_broken_app_paths(HKEY_LOCAL_MACHINE, KEY_WOW64_64KEY, "HKLM", out, seen, progress);
    progress.fraction.store(0.74f);
    scan_broken_app_paths(HKEY_LOCAL_MACHINE, KEY_WOW64_32KEY, "HKLM (32-bit)", out, seen, progress);
    scan_broken_app_paths(HKEY_CURRENT_USER,  0,               "HKCU", out, seen, progress);
    progress.fraction.store(0.84f);
    scan_missing_shared_dlls(KEY_WOW64_64KEY, "HKLM", out, seen, progress);
    scan_missing_shared_dlls(KEY_WOW64_32KEY, "HKLM (32-bit)", out, seen, progress);
    progress.fraction.store(0.92f);
    scan_stale_mui_cache(out, seen, progress);

    progress.fraction.store(1.0f);
    return out;
}

CleanReport delete_junk_items(const std::vector<JunkItem>& items, bool use_recycle_bin) {
    HRESULT com_hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    bool com_init = SUCCEEDED(com_hr);
    CleanReport rep;
    std::unordered_set<std::string> backed_up_keys;

    for (const auto& item : items) {
        if (!item.selected) continue;

        if (item.kind == JunkKind::BrokenRegKey) {
            if (!item.reg_root || item.reg_subkey.empty()) {
                ++rep.failed_count;
                continue;
            }
            std::string hive_str = (item.reg_root == HKEY_CURRENT_USER) ? "HKEY_CURRENT_USER" : "HKEY_LOCAL_MACHINE";
            std::string reg_full = hive_str + "\\" + item.reg_subkey;
            bool is_wow32 = (item.reg_view == KEY_WOW64_32KEY);
            std::string bkp = backup_registry_key_to_file(reg_full, "regclean_key", is_wow32);
            if (!bkp.empty() && rep.backup_reg_path.empty()) rep.backup_reg_path = bkp;

            std::wstring wsub = utf8_to_wide(item.reg_subkey);
            size_t slash = wsub.rfind(L'\\');
            if (slash == std::wstring::npos) {
                ++rep.failed_count;
                continue;
            }
            std::wstring parent_path = wsub.substr(0, slash);
            std::wstring leaf = wsub.substr(slash + 1);
            HKEY parent = nullptr;
            LSTATUS st = RegOpenKeyExW(item.reg_root, parent_path.c_str(), 0, DELETE | KEY_ENUMERATE_SUB_KEYS | KEY_QUERY_VALUE | item.reg_view, &parent);
            if (st == ERROR_SUCCESS) {
                LSTATUS dst = RegDeleteTreeW(parent, leaf.c_str());
                RegCloseKey(parent);
                if (dst == ERROR_SUCCESS || dst == ERROR_FILE_NOT_FOUND) ++rep.deleted_count;
                else ++rep.failed_count;
            } else if (st == ERROR_FILE_NOT_FOUND) {
                ++rep.deleted_count;
            } else {
                ++rep.failed_count;
            }
        } else if (item.kind == JunkKind::BrokenRegValue) {
            if (!item.reg_root || item.reg_subkey.empty() || item.reg_value_name.empty()) {
                ++rep.failed_count;
                continue;
            }
            std::string hive_str = (item.reg_root == HKEY_CURRENT_USER) ? "HKEY_CURRENT_USER" : "HKEY_LOCAL_MACHINE";
            std::string reg_full = hive_str + "\\" + item.reg_subkey;
            bool is_wow32 = (item.reg_view == KEY_WOW64_32KEY);
            std::string bkp_id = reg_full + (is_wow32 ? "|32" : "|64");
            if (backed_up_keys.insert(bkp_id).second) {
                std::string bkp = backup_registry_key_to_file(reg_full, "regclean_val", is_wow32);
                if (!bkp.empty() && rep.backup_reg_path.empty()) rep.backup_reg_path = bkp;
            }

            HKEY key = nullptr;
            LSTATUS st = RegOpenKeyExW(item.reg_root, utf8_to_wide(item.reg_subkey).c_str(), 0, KEY_SET_VALUE | item.reg_view, &key);
            if (st == ERROR_SUCCESS) {
                LSTATUS dst = RegDeleteValueW(key, utf8_to_wide(item.reg_value_name).c_str());
                RegCloseKey(key);
                if (dst == ERROR_SUCCESS || dst == ERROR_FILE_NOT_FOUND) ++rep.deleted_count;
                else ++rep.failed_count;
            } else if (st == ERROR_FILE_NOT_FOUND) {
                ++rep.deleted_count;
            } else {
                ++rep.failed_count;
            }
        } else {
            std::wstring wp = utf8_to_wide(item.path);
            if (delete_path_shell(wp, use_recycle_bin)) {
                ++rep.deleted_count;
            } else {
                ++rep.failed_count;
                rep.errors.push_back("Failed to remove: " + item.path);
            }
        }
    }
    if (com_init) CoUninitialize();
    return rep;
}

} // namespace ub
