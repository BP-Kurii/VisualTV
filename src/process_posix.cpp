#include <mutex>
#include <map>
#include <set>
// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
// Child processes on Linux/macOS: fork + exec with pipes. (Windows: process_win.cpp)
#include "util.hpp"

#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <sys/stat.h>
#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>
#ifdef __linux__
#include <sys/prctl.h>
#endif

namespace visualtv {

static std::vector<char*> to_argv(const std::vector<std::string>& args) {
    std::vector<char*> v;
    for (auto& a : args) v.push_back(const_cast<char*>(a.c_str()));
    v.push_back(nullptr);
    return v;
}

int run_capture(const std::vector<std::string>& argv, std::string& out) {
    int fds[2];
    if (pipe(fds) != 0) return -1;
    pid_t pid = fork();
    if (pid < 0) { close(fds[0]); close(fds[1]); return -1; }
    if (pid == 0) {
        int devnull = open("/dev/null", O_RDWR);
        dup2(devnull, STDIN_FILENO);
        dup2(devnull, STDERR_FILENO);
        dup2(fds[1], STDOUT_FILENO);
        close(fds[0]); close(fds[1]);
        auto v = to_argv(argv);
        execvp(v[0], v.data());
        _exit(127);
    }
    close(fds[1]);
    char buf[8192];
    ssize_t n;
    while ((n = read(fds[0], buf, sizeof buf)) > 0) out.append(buf, (size_t)n);
    close(fds[0]);
    int status = 0;
    waitpid(pid, &status, 0);
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

int run_capture_err(const std::vector<std::string>& argv, std::string& err) {
    int fds[2];
    if (pipe(fds) != 0) return -1;
    pid_t pid = fork();
    if (pid < 0) { close(fds[0]); close(fds[1]); return -1; }
    if (pid == 0) {
        int devnull = open("/dev/null", O_RDWR);
        dup2(devnull, STDIN_FILENO);
        dup2(devnull, STDOUT_FILENO);
        dup2(fds[1], STDERR_FILENO);
        close(fds[0]); close(fds[1]);
        auto v = to_argv(argv);
        execvp(v[0], v.data());
        _exit(127);
    }
    close(fds[1]);
    char buf[8192];
    ssize_t n;
    while ((n = read(fds[0], buf, sizeof buf)) > 0) err.append(buf, (size_t)n);
    close(fds[0]);
    int status = 0;
    waitpid(pid, &status, 0);
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

pid_t spawn_reader(const std::vector<std::string>& argv, int& out_fd, const std::string& stderr_file) {
    int fds[2];
    if (pipe2(fds, O_CLOEXEC) != 0) return -1;
    pid_t pid = fork();
    if (pid < 0) { close(fds[0]); close(fds[1]); return -1; }
    if (pid == 0) {
        #ifdef __linux__
        prctl(PR_SET_PDEATHSIG, SIGTERM);  // never outlive the parent
#endif
        int devnull = open("/dev/null", O_RDONLY);
        dup2(devnull, STDIN_FILENO);
        int err = open(stderr_file.c_str(), O_WRONLY | O_CREAT | O_APPEND, 0600);
        if (err >= 0) dup2(err, STDERR_FILENO);
        dup2(fds[1], STDOUT_FILENO);
        auto v = to_argv(argv);
        execvp(v[0], v.data());
        _exit(127);
    }
    close(fds[1]);
    out_fd = fds[0];
    return pid;
}

pid_t spawn_writer(const std::vector<std::string>& argv, int& in_fd, const std::string& stderr_file) {
    int fds[2];
    if (pipe2(fds, O_CLOEXEC) != 0) return -1;
    pid_t pid = fork();
    if (pid < 0) { close(fds[0]); close(fds[1]); return -1; }
    if (pid == 0) {
#ifdef __linux__
        prctl(PR_SET_PDEATHSIG, SIGTERM);
#endif
        int err = open(stderr_file.c_str(), O_WRONLY | O_CREAT | O_APPEND, 0600);
        if (err >= 0) dup2(err, STDERR_FILENO);
        dup2(fds[0], STDIN_FILENO);
        auto v = to_argv(argv);
        execvp(v[0], v.data());
        _exit(127);
    }
    close(fds[0]);
    in_fd = fds[1];
    return pid;
}

std::string sibling_executable(const std::string& name) {
    char buf[4096];
    const ssize_t n = ::readlink("/proc/self/exe", buf, sizeof buf - 1);
    if (n > 0) {
        std::string dir(buf, size_t(n));
        const std::string cand = dir.substr(0, dir.find_last_of('/')) + "/" + name;
        if (::access(cand.c_str(), X_OK) == 0) return cand;
    }
    return name;
}

// symlink with a plain name in the cache directory
std::string filter_safe_path(const std::string& source) {
    const std::string dir = cache_dir() + "/sublinks";
    ::mkdir(dir.c_str(), 0700);
    char name[48];
    std::snprintf(name, sizeof name, "/%016zx.%s", std::hash<std::string>{}(source), extension_of(source).c_str());
    const std::string link = dir + name;
    ::unlink(link.c_str());
    char* abs = ::realpath(source.c_str(), nullptr);  // the link must not depend on the cwd
    const std::string target = abs ? abs : source;
    std::free(abs);
    if (::symlink(target.c_str(), link.c_str()) != 0) return source;
    return link;
}

std::string filter_path(const std::string& path) {
    return path.find_first_of(":'\\,[];") == std::string::npos ? path : filter_safe_path(path);
}

std::string drawtext_font_option(const std::string& text) {
    static const std::string def = [] {
        std::string font;
        run_capture({"fc-match", "-f", "%{file}", "Sans:bold"}, font);
        font = trim(font);
        return font.empty() ? std::string("font=Sans") : "fontfile=" + filter_path(font);
    }();
    // characters the default font may lack: everything beyond Latin-1 / general punctuation
    std::set<uint32_t> need;
    for (uint32_t cp : utf8_codepoints(text))
        if (cp >= 0x250 && !(cp >= 0x2000 && cp <= 0x206F)) need.insert(cp);
    if (need.empty()) return def;
    std::string charset;
    for (uint32_t cp : need) {
        if (charset.size() > 600) break;  // a sample is enough to find the script's font
        char b[12];
        std::snprintf(b, sizeof b, "%s%x", charset.empty() ? "" : " ", cp);
        charset += b;
    }
    static std::mutex m;
    static std::map<std::string, std::string> cache;
    std::lock_guard<std::mutex> lk(m);
    if (auto it = cache.find(charset); it != cache.end()) return it->second;
    // every font that has all of them; prefer Noto (proper OpenType shaping for Indic scripts), bold, sans-serif
    std::string list;
    run_capture({"fc-list", ":charset=" + charset, "file", "style"}, list);
    std::string best;
    int bestScore = -100;
    size_t pos = 0;
    while (pos < list.size()) {
        size_t nl = list.find('\n', pos);
        if (nl == std::string::npos) nl = list.size();
        const std::string line = list.substr(pos, nl - pos);
        pos = nl + 1;
        const size_t colon = line.find(": ");
        const std::string file = line.substr(0, colon == std::string::npos ? line.size() : colon);
        if (file.empty()) continue;
        const std::string style = colon == std::string::npos ? "" : line.substr(colon);
        int score = 0;
        if (file.find("Noto") != std::string::npos) score += 4;
        if (style.find("Bold") != std::string::npos && style.find("Semi") == std::string::npos && style.find("Extra") == std::string::npos) score += 3;
        if (file.find("Sans") != std::string::npos) score += 2;
        if (file.find("Serif") != std::string::npos || file.find("Mono") != std::string::npos) score -= 3;
        if (file.find("UI") != std::string::npos) score -= 1;
        if (score > bestScore) { bestScore = score; best = file; }
    }
    return cache[charset] = best.empty() ? std::string() : "fontfile=" + filter_path(best);  // "": nothing can show it
}

void terminate_process(pid_t pid) {
    if (pid > 0) ::kill(pid, SIGTERM);
}

int wait_process(pid_t pid) {
    if (pid <= 0) return -1;
    int status = 0;
    if (::waitpid(pid, &status, 0) < 0) return -1;
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

}  // namespace visualtv
