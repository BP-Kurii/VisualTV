// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
// Child processes on Windows: CreateProcessW with pipes, no console window. All children sit in one job
// object that is killed when VisualTV ends (like PR_SET_PDEATHSIG on Linux). Programs are looked up next to
// the .exe first, then in PATH (CreateProcess rules) – so a bundled ffmpeg.exe / adb.exe is found.
#include "util.hpp"

#include <windows.h>
#include <fcntl.h>
#include <io.h>

#include <cstdio>
#include <cstdlib>
#include <functional>
#include <iterator>
#include <map>
#include <mutex>

namespace visualtv {
namespace {

std::wstring widen(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    std::wstring w(size_t(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), n);
    return w;
}

// one argument quoted the way the Microsoft C runtime splits it again
std::wstring quote(const std::wstring& a) {
    if (!a.empty() && a.find_first_of(L" \t\n\v\"") == std::wstring::npos) return a;
    std::wstring q = L"\"";
    for (size_t i = 0;; ++i) {
        size_t bs = 0;
        while (i < a.size() && a[i] == L'\\') { ++i; ++bs; }
        if (i == a.size()) { q.append(bs * 2, L'\\'); break; }
        if (a[i] == L'"') q.append(bs * 2 + 1, L'\\');
        else q.append(bs, L'\\');
        q.push_back(a[i]);
    }
    q.push_back(L'"');
    return q;
}

std::wstring command_line(const std::vector<std::string>& argv) {
    std::wstring cl;
    for (auto& a : argv) {
        if (!cl.empty()) cl.push_back(L' ');
        cl += quote(widen(a));
    }
    return cl;
}

HANDLE job() {
    static HANDLE j = [] {
        HANDLE h = CreateJobObjectW(nullptr, nullptr);
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION info{};
        info.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if (h) SetInformationJobObject(h, JobObjectExtendedLimitInformation, &info, sizeof info);
        return h;
    }();
    return j;
}

std::mutex mu;
std::map<pid_t, HANDLE> procs;  // pid → process handle (for terminate/wait)

HANDLE inheritable(HANDLE h) {
    SetHandleInformation(h, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
    return h;
}

HANDLE open_nul(bool write) {
    SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE};
    return CreateFileW(L"NUL", write ? GENERIC_WRITE : GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, nullptr);
}

HANDLE open_append(const std::string& path) {
    if (path.empty()) return open_nul(true);
    SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE};
    HANDLE h = CreateFileW(widen(path).c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    return h == INVALID_HANDLE_VALUE ? open_nul(true) : h;
}

// start argv with the given std handles (inheritable); returns pid or -1
pid_t start(const std::vector<std::string>& argv, HANDLE in, HANDLE out, HANDLE err) {
    STARTUPINFOW si{};
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = in;
    si.hStdOutput = out;
    si.hStdError = err;
    PROCESS_INFORMATION pi{};
    std::wstring cl = command_line(argv);
    if (!CreateProcessW(nullptr, cl.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW | CREATE_SUSPENDED, nullptr, nullptr, &si, &pi))
        return -1;
    if (HANDLE j = job()) AssignProcessToJobObject(j, pi.hProcess);
    ResumeThread(pi.hThread);
    CloseHandle(pi.hThread);
    const pid_t pid = pid_t(pi.dwProcessId);
    std::lock_guard<std::mutex> lk(mu);
    procs[pid] = pi.hProcess;
    return pid;
}

int finish(pid_t pid) {
    HANDLE h;
    {
        std::lock_guard<std::mutex> lk(mu);
        auto it = procs.find(pid);
        if (it == procs.end()) return -1;
        h = it->second;
        procs.erase(it);
    }
    WaitForSingleObject(h, INFINITE);
    DWORD code = DWORD(-1);
    GetExitCodeProcess(h, &code);
    CloseHandle(h);
    return int(code);
}

// run, capture one stream (stdout or stderr) completely, return the exit code
int run_capturing(const std::vector<std::string>& argv, std::string& sink, bool capture_stderr) {
    SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE};
    HANDLE rd, wr;
    if (!CreatePipe(&rd, &wr, &sa, 0)) return -1;
    SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
    HANDLE nin = open_nul(false), nout = open_nul(true);
    const pid_t pid = start(argv, nin, capture_stderr ? nout : wr, capture_stderr ? wr : nout);
    CloseHandle(wr);
    CloseHandle(nin);
    CloseHandle(nout);
    if (pid < 0) {
        CloseHandle(rd);
        return -1;
    }
    char buf[8192];
    DWORD n;
    while (ReadFile(rd, buf, sizeof buf, &n, nullptr) && n > 0) sink.append(buf, n);
    CloseHandle(rd);
    return finish(pid);
}

}  // namespace

int run_capture(const std::vector<std::string>& argv, std::string& out) { return run_capturing(argv, out, false); }
int run_capture_err(const std::vector<std::string>& argv, std::string& err) { return run_capturing(argv, err, true); }

pid_t spawn_reader(const std::vector<std::string>& argv, int& out_fd, const std::string& stderr_file) {
    SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE};
    HANDLE rd, wr;
    if (!CreatePipe(&rd, &wr, &sa, 1 << 20)) return -1;
    SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
    HANDLE nin = open_nul(false), err = open_append(stderr_file);
    const pid_t pid = start(argv, nin, wr, err);
    CloseHandle(wr);
    CloseHandle(nin);
    CloseHandle(err);
    if (pid < 0) {
        CloseHandle(rd);
        return -1;
    }
    out_fd = _open_osfhandle(intptr_t(rd), _O_RDONLY | _O_BINARY);
    return pid;
}

pid_t spawn_writer(const std::vector<std::string>& argv, int& in_fd, const std::string& stderr_file) {
    SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE};
    HANDLE rd, wr;
    if (!CreatePipe(&rd, &wr, &sa, 1 << 20)) return -1;
    SetHandleInformation(wr, HANDLE_FLAG_INHERIT, 0);
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE), err = open_append(stderr_file);
    if (out) out = inheritable(out);
    const pid_t pid = start(argv, rd, out, err);
    CloseHandle(rd);
    CloseHandle(err);
    if (pid < 0) {
        CloseHandle(wr);
        return -1;
    }
    in_fd = _open_osfhandle(intptr_t(wr), _O_WRONLY | _O_BINARY);
    return pid;
}

static std::string narrow(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(size_t(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}

std::string sibling_executable(const std::string& name) {
    wchar_t buf[MAX_PATH * 4];
    const DWORD n = GetModuleFileNameW(nullptr, buf, DWORD(std::size(buf)));
    if (n > 0 && n < std::size(buf)) {
        std::wstring dir(buf, n);
        dir = dir.substr(0, dir.find_last_of(L"\\/") + 1);
        const std::wstring cand = dir + widen(name) + L".exe";
        if (GetFileAttributesW(cand.c_str()) != INVALID_FILE_ATTRIBUTES) {
            std::string r = narrow(cand);
            for (auto& c : r) if (c == '\\') c = '/';
            return r;
        }
    }
    return name;  // CreateProcess also looks next to the .exe and in PATH
}

// hard link with a plain name in the cache (same drive); otherwise the path escaped for ffmpeg's filter syntax
std::string filter_safe_path(const std::string& source) {
    const std::string dir = cache_dir() + "/sublinks";
    CreateDirectoryW(widen(dir).c_str(), nullptr);
    char name[48];
    std::snprintf(name, sizeof name, "/%016zx.%s", std::hash<std::string>{}(source), extension_of(source).c_str());
    const std::string link = dir + name;
    DeleteFileW(widen(link).c_str());
    if (CreateHardLinkW(widen(link).c_str(), widen(source).c_str(), nullptr)) return link;
    return filter_path(source);
}

// 'C\:/Users/…' – forward slashes, ':' escaped for the option level, the quotes protect the graph level
std::string filter_path(const std::string& path) {
    std::string esc = "'";
    for (char c : path) {
        if (c == '\\') c = '/';
        if (c == ':') esc += "\\:";
        else if (c == '\'') esc += "'\\''";
        else esc += c;
    }
    return esc + "'";
}

std::string drawtext_font_option(const std::string& text) {
    std::string fonts = "C:/Windows/Fonts";
    if (const char* w = std::getenv("WINDIR"); w && *w) fonts = std::string(w) + "/Fonts";
    auto first = [&](std::initializer_list<const char*> names) -> std::string {
        for (const char* f : names) {
            const std::string p = fonts + "/" + f;
            if (GetFileAttributesW(widen(p).c_str()) != INVALID_FILE_ATTRIBUTES) return "fontfile=" + filter_path(p);
        }
        return {};
    };
    static const std::string def = [&] {
        std::string o = first({"segoeuib.ttf", "arialbd.ttf", "tahomabd.ttf", "verdanab.ttf"});
        return o.empty() ? std::string("font=Arial") : o;
    }();
    // which script needs its own font (Segoe UI covers Latin, Greek, Cyrillic, Arabic, Hebrew)
    bool indic = false, kana = false, hangul = false, han = false, thai = false, ethiopic = false;
    for (uint32_t cp : utf8_codepoints(text)) {
        if (cp >= 0x0900 && cp <= 0x0DFF) indic = true;
        else if (cp >= 0x3040 && cp <= 0x30FF) kana = true;
        else if ((cp >= 0xAC00 && cp <= 0xD7AF) || (cp >= 0x1100 && cp <= 0x11FF)) hangul = true;
        else if (cp >= 0x4E00 && cp <= 0x9FFF) han = true;
        else if (cp >= 0x0E00 && cp <= 0x0EFF) thai = true;
        else if (cp >= 0x1200 && cp <= 0x139F) ethiopic = true;
    }
    std::string o;
    if (indic) o = first({"NirmalaB.ttf", "Nirmala.ttf", "Nirmala.ttc"});
    else if (kana) o = first({"YuGothB.ttc", "meiryob.ttc", "meiryo.ttc", "msgothic.ttc"});
    else if (hangul) o = first({"malgunbd.ttf", "malgun.ttf"});
    else if (han) o = first({"msyhbd.ttc", "msyh.ttc", "YuGothB.ttc", "msjhbd.ttc"});
    else if (thai) o = first({"leelawdb.ttf", "LeelUIsl.ttf", "tahomabd.ttf"});
    else if (ethiopic) o = first({"ebrimabd.ttf", "ebrima.ttf"});
    const bool special = indic || kana || hangul || han || thai || ethiopic;
    return o.empty() ? (special ? std::string() : def) : o;  // "": no installed font for that script
}

void terminate_process(pid_t pid) {
    std::lock_guard<std::mutex> lk(mu);
    auto it = procs.find(pid);
    if (it != procs.end()) TerminateProcess(it->second, 143);  // 143 = like SIGTERM on Linux
}

int wait_process(pid_t pid) { return finish(pid); }

}  // namespace visualtv
