// ============================================================================
// FM Engine — Core: DirAccess
// Ported line-by-line from Godot core/io/dir_access.{h,cpp},
// drivers/unix/dir_access_unix.{h,cpp} and
// drivers/windows/dir_access_windows.{h,cpp} (MIT).
// ----------------------------------------------------------------------------
// One class, two native back-ends (opendir/readdir + POSIX calls on unix,
// FindFirstFileExW + Win32 *W calls on Windows). Paths are UTF-8 with forward
// slashes everywhere in the API; the Windows back-end converts to "\\?\"
// long UTF-16 paths at the syscall boundary (paths > MAX_PATH work).
//
// Godot behaviour kept:
//   - list_dir_begin/get_next/current_is_dir/current_is_hidden/list_dir_end,
//     d_type with a stat() fallback for DT_UNKNOWN/DT_LNK (links resolved).
//   - make_dir → ALREADY_EXISTS / CANT_CREATE; Windows reserved names
//     (CON, NUL, COM1, "name.", ...) → INVALID_PARAMETER.
//   - make_dir_recursive with "/", "X:/", "//server/share/" and "scheme://"
//     roots; ALREADY_EXISTS of intermediate parts is not an error.
//   - change_dir joins + simplifies relative paths; optional root sandbox
//     (Godot _get_root_path / _get_root_string, e.g. res://).
//   - rename: unix EXDEV → copy + remove; Windows case-only rename juggling
//     through a temp name (ReplaceFileW), existing targets replaced.
//   - remove: lstat → rmdir (real dirs) / unlink (files + links); remove
//     notification callback (Godot remove_notification_func).
//   - is_link/read_link/create_link, space left (statvfs / GetDiskFreeSpaceExW),
//     filesystem type (statfs magic table / GetVolumeInformationW),
//     case sensitivity (FS_CASEFOLD_FL ioctl / NtQueryInformationFile),
//     is_equivalent (st_dev+st_ino / FileIdInfo with ByHandle fallback).
//   - drives: unix "/", /etc/mtab user mounts, $HOME, GTK-3 bookmarks,
//     XDG desktop, sorted; Windows A:..Z: with volume labels, "<network>".
//   - copy (64 KiB chunks, optional chmod; UNAVAILABLE chmod is not an error),
//     copy_dir (optionally recreating symlinks), erase_contents_recursive,
//     create_temp (auto-deleted unless keep), get_files/get_directories
//     (sorted, navigational/hidden filters).
//
// Improvements over Godot:
//   - change_dir never calls chdir(): Godot temporarily changes the process
//     working directory (racy across threads, hence its GLOBAL_LOCK); FM
//     validates with stat()/GetFileAttributesW instead.
//   - Root sandbox checks the *resolved* path (realpath / final path), so a
//     symlink inside the root cannot escape it.
//   - Cross-device rename of a *directory* works (copy_dir + erase); Godot's
//     fallback only handles files.
//   - Windows rename of files uses MoveFileExW(REPLACE_EXISTING|COPY_ALLOWED)
//     (atomic replace, cross-volume) instead of remove-then-move.
//   - Windows remove clears FILE_ATTRIBUTE_READONLY and retries once.
//   - copy_dir / erase never mutate this object's current dir or listing and
//     refuse to follow directory-link cycles (dev/ino set + depth limit).
//   - create_temp checks for collisions inside the temp dir (Godot checks a
//     path relative to the process cwd).
//   - read_link grows its buffer (no PATH_MAX truncation) and the Windows
//     version no longer leaks its handle on failure.
//   - is_case_sensitive checks open() >= 0 (Godot tests `if (fd)`), and is
//     implemented on macOS via pathconf(_PC_CASE_SENSITIVE).
//   - GetVolumeInformationW gets buffer sizes in characters (Godot passes
//     bytes, which overstates the buffers).
//   - Drive list is cached (get_current_drive was O(n²) file reads).
//   - "D:" alone means the drive root on Windows.
//
// License: MIT (ported from Godot Engine) / FM Engine.
// ============================================================================
#pragma once

#include <core/FileAccess.h>
#include <core/PlatformPath.h>
#include <core/RefCounted.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <functional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#if defined(_WIN32)
// <windows.h> comes from FileAccess.h
#else
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>
#if defined(__linux__)
#include <mntent.h>
#include <sys/ioctl.h>
#include <sys/vfs.h>
#endif
#if defined(__APPLE__) || defined(__FreeBSD__) || defined(__OpenBSD__) || defined(__NetBSD__)
#include <sys/mount.h>
#include <sys/param.h>
#endif
#endif

namespace fm {

class DirAccess : public RefCounted {
public:
    enum AccessType : int { ACCESS_RESOURCES, ACCESS_USERDATA, ACCESS_FILESYSTEM, ACCESS_MAX };

    // Values 0..5 are the original FM codes (kept stable); 6+ mirror the
    // Godot errors DirAccess can return.
    enum Error {
        OK = 0,
        FAILED = 1,
        ALREADY_EXISTS = 2,
        NOT_FOUND = 3,
        PERMISSION_DENIED = 4,
        UNKNOWN_ERROR = 5,
        CANT_OPEN = 6,          // ERR_CANT_OPEN
        CANT_CREATE = 7,        // ERR_CANT_CREATE
        INVALID_PARAMETER = 8,  // ERR_INVALID_PARAMETER
        BAD_PATH = 9,           // ERR_FILE_BAD_PATH
        UNAVAILABLE = 10,       // ERR_UNAVAILABLE
        BUG = 11,               // ERR_BUG
    };

    static const char* errorName(Error e) {
        switch (e) {
            case OK: return "OK";
            case FAILED: return "FAILED";
            case ALREADY_EXISTS: return "ALREADY_EXISTS";
            case NOT_FOUND: return "NOT_FOUND";
            case PERMISSION_DENIED: return "PERMISSION_DENIED";
            case UNKNOWN_ERROR: return "UNKNOWN_ERROR";
            case CANT_OPEN: return "CANT_OPEN";
            case CANT_CREATE: return "CANT_CREATE";
            case INVALID_PARAMETER: return "INVALID_PARAMETER";
            case BAD_PATH: return "BAD_PATH";
            case UNAVAILABLE: return "UNAVAILABLE";
            case BUG: return "BUG";
        }
        return "UNKNOWN";
    }

    static Error fromFileError(FileError e) {
        switch (e) {
            case FileError::OK: return OK;
            case FileError::FILE_NOT_FOUND: return NOT_FOUND;
            case FileError::FAIL_OPEN: return CANT_OPEN;
            case FileError::INVALID_PARAMETER: return INVALID_PARAMETER;
            case FileError::UNAVAILABLE: case FileError::ERR_UNSUPPORTED: return UNAVAILABLE;
            default: return FAILED;
        }
    }

    using RemoveNotificationFunc = std::function<void(const std::string&)>;

    // ------------------------------------------------------------------
    DirAccess() { currentDir_ = processCwd(); }
    explicit DirAccess(AccessType pAccess) : DirAccess() { accessType_ = pAccess; }
    ~DirAccess() override {
        listDirEnd();
        deleteTemp();
    }
    DirAccess(const DirAccess&) = delete;
    DirAccess& operator=(const DirAccess&) = delete;

    AccessType getAccessType() const { return accessType_; }

    // ---- Factories (Godot DirAccess::open / create / create_temp) --------
    static Ref<DirAccess> create(AccessType pAccess = ACCESS_FILESYSTEM) {
        return makeRef(new DirAccess(pAccess));
    }

    static Ref<DirAccess> open(const std::string& pPath, Error* rError = nullptr) {
        Ref<DirAccess> da = create();
        Error err = da->changeDir(pPath);
        if (rError) *rError = err;
        lastOpenError() = err;
        if (err != OK) return Ref<DirAccess>();
        return da;
    }
    static Error getOpenError() { return lastOpenError(); }

    static Ref<DirAccess> createTemp(const std::string& pPrefix = "", bool pKeep = false,
                                     Error* rError = nullptr) {
        auto fail = [&](Error e) {
            if (rError) *rError = e;
            lastOpenError() = e;
            return Ref<DirAccess>();
        };
        if (!pPrefix.empty() && !path::isValidFilename(pPrefix)) return fail(BAD_PATH);
        Ref<DirAccess> da = open(tempPath());
        if (da.isNull()) return fail(CANT_OPEN);
        std::string name;
        for (std::uint32_t suffix = 0;; ++suffix) {
            std::time_t t = std::time(nullptr);
            std::tm tmv{};
#if defined(_WIN32)
            localtime_s(&tmv, &t);
#else
            localtime_r(&t, &tmv);
#endif
            char stamp[32];
            std::strftime(stamp, sizeof(stamp), "%Y%m%d%H%M%S", &tmv);
            auto usec = std::chrono::duration_cast<std::chrono::microseconds>(
                            std::chrono::steady_clock::now().time_since_epoch())
                            .count();
            name = (pPrefix.empty() ? "" : pPrefix + "-") + stamp + std::to_string(usec) +
                   (suffix ? std::to_string(suffix) : "");
            if (!path::isValidFilename(name)) return fail(BAD_PATH);
            // FM fix: look inside the temp dir, not the process cwd.
            if (!da->dirExists(name) && !da->fileExists(name)) break;
        }
        Error err = da->makeDir(name);
        if (err != OK) return fail(err);
        err = da->changeDir(name);
        if (err != OK) return fail(err);
        da->isTemp_ = true;
        da->tempKeep_ = pKeep;
        da->tempPath_ = da->getCurrentDir();
        if (rError) *rError = OK;
        lastOpenError() = OK;
        return da;
    }

    static std::string tempPath() {
#if defined(_WIN32)
        wchar_t buf[MAX_PATH + 2];
        DWORD n = GetTempPathW(MAX_PATH + 1, buf);
        if (n == 0 || n > MAX_PATH + 1) return "C:/Windows/Temp";
        std::string p = path::stripWindowsLongPrefix(FileAccessDisk::fromWide(buf));
        while (p.size() > 3 && p.back() == '/') p.pop_back();
        return p;
#else
        const char* t = std::getenv("TMPDIR");
        std::string p = (t && *t) ? t : "/tmp";
        while (p.size() > 1 && p.back() == '/') p.pop_back();
        return p;
#endif
    }

    // ---- Root sandbox (Godot _get_root_path / _get_root_string) ---------
    // pRootPath: real directory; pRootString: virtual prefix shown to users
    // (e.g. "res://"). Paths starting with pRootString map into pRootPath and
    // change_dir refuses to leave pRootPath.
    void setRoot(const std::string& pRootPath, const std::string& pRootString) {
        rootPath_ = path::simplifyPath(pRootPath);
        rootString_ = pRootString;
        if (!rootPath_.empty() && !path::beginsWith(currentDir_, rootPath_)) currentDir_ = rootPath_;
    }
    const std::string& getRootPath() const { return rootPath_; }

    // Godot DirAccess::fix_path (+ the per-driver simplify_path).
    std::string fixPath(const std::string& pPath) const {
        std::string p = pPath;
        if (!rootString_.empty() && path::beginsWith(p, rootString_)) {
            p = path::pathJoin(rootPath_, p.substr(rootString_.size()));
        } else if (isBareDrive(p)) {
            p += "/";
        } else if (path::isRelativePath(p)) {
            p = path::pathJoin(currentDir_, p);
        }
        return path::simplifyPath(p);
    }

    // ---- Directory listing -----------------------------------------------
    Error listDirBegin() {
        listDirEnd();
#if defined(_WIN32)
        std::string glob = path::windowsLongPath(currentDir_);
        glob += (glob.back() == '\\') ? "*" : "\\*";
        findHandle_ = FindFirstFileExW(FileAccessDisk::wide(glob).c_str(), FindExInfoBasic, &findData_,
                                       FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
        if (findHandle_ == INVALID_HANDLE_VALUE) return CANT_OPEN;
        findPending_ = true;
#else
        dirStream_ = ::opendir(currentDir_.c_str());
        if (!dirStream_) return CANT_OPEN;
#endif
        return OK;
    }

    // Godot DirAccess::_get_next(): honours include_navigational/include_hidden
    // (both false by default, as in Godot's scripting API).
    std::string getNext() {
        std::string n = getNextRaw();
        while (!n.empty() && ((!includeNavigational_ && (n == "." || n == "..")) ||
                              (!includeHidden_ && currentIsHidden_))) {
            n = getNextRaw();
        }
        return n;
    }

    // Godot driver get_next(): every entry including "." and "..".
    std::string getNextRaw() {
#if defined(_WIN32)
        if (findHandle_ == INVALID_HANDLE_VALUE || !findPending_) return "";
        currentIsDir_ = (findData_.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        currentIsHidden_ = (findData_.dwFileAttributes & FILE_ATTRIBUTE_HIDDEN) != 0;
        if ((findData_.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) && !currentIsDir_) {
            // A file symlink to a directory: resolve like unix stat() does.
            DWORD a = GetFileAttributesW(FileAccessDisk::wide(path::windowsLongPath(
                path::pathJoin(currentDir_, FileAccessDisk::fromWide(findData_.cFileName)))).c_str());
            if (a != INVALID_FILE_ATTRIBUTES) currentIsDir_ = (a & FILE_ATTRIBUTE_DIRECTORY) != 0;
        }
        std::string name = FileAccessDisk::fromWide(findData_.cFileName);
        if (FindNextFileW(findHandle_, &findData_) == 0) {
            FindClose(findHandle_);
            findHandle_ = INVALID_HANDLE_VALUE;
            findPending_ = false;
        }
        return name;
#else
        if (!dirStream_) return "";
        dirent* entry = ::readdir(dirStream_);
        if (!entry) {
            listDirEnd();
            return "";
        }
        std::string fname = entry->d_name;
#if defined(_DIRENT_HAVE_D_TYPE) || defined(DT_DIR)
        if (entry->d_type == DT_UNKNOWN || entry->d_type == DT_LNK) {
            struct stat st = {};
            currentIsDir_ = ::stat(path::pathJoin(currentDir_, fname).c_str(), &st) == 0 && S_ISDIR(st.st_mode);
        } else {
            currentIsDir_ = (entry->d_type == DT_DIR);
        }
#else
        struct stat st = {};
        currentIsDir_ = ::stat(path::pathJoin(currentDir_, fname).c_str(), &st) == 0 && S_ISDIR(st.st_mode);
#endif
        currentIsHidden_ = isHiddenName(fname);
        return fname;
#endif
    }

    bool currentIsDir() const { return currentIsDir_; }
    bool currentIsHidden() const { return currentIsHidden_; }

    void listDirEnd() {
#if defined(_WIN32)
        if (findHandle_ != INVALID_HANDLE_VALUE) FindClose(findHandle_);
        findHandle_ = INVALID_HANDLE_VALUE;
        findPending_ = false;
#else
        if (dirStream_) ::closedir(dirStream_);
        dirStream_ = nullptr;
#endif
        currentIsDir_ = false;
        currentIsHidden_ = false;
    }

    // Godot DirAccessUnix::is_hidden.
    static bool isHiddenName(const std::string& n) { return n != "." && n != ".." && !n.empty() && n[0] == '.'; }

    void setIncludeNavigational(bool p) { includeNavigational_ = p; }
    bool getIncludeNavigational() const { return includeNavigational_; }
    void setIncludeHidden(bool p) { includeHidden_ = p; }
    bool getIncludeHidden() const { return includeHidden_; }

    std::vector<std::string> getFiles() { return getContents(false); }
    std::vector<std::string> getDirectories() { return getContents(true); }

    static std::vector<std::string> getFilesAt(const std::string& pPath) {
        Ref<DirAccess> da = open(pPath);
        return da.isNull() ? std::vector<std::string>() : da->getFiles();
    }
    static std::vector<std::string> getDirectoriesAt(const std::string& pPath) {
        Ref<DirAccess> da = open(pPath);
        return da.isNull() ? std::vector<std::string>() : da->getDirectories();
    }

    // ---- Drives ------------------------------------------------------------
    int getDriveCount() {
        ensureDrives();
        return static_cast<int>(drives_.size());
    }
    std::string getDrive(int pIdx) {
        ensureDrives();
        return (pIdx < 0 || pIdx >= static_cast<int>(drives_.size())) ? "" : drives_[pIdx].first;
    }
    std::string getDriveLabel(int pIdx) {
        ensureDrives();
        return (pIdx < 0 || pIdx >= static_cast<int>(drives_.size())) ? "" : drives_[pIdx].second;
    }
    void refreshDrives() { drives_.clear(); drivesLoaded_ = false; }

    // Godot DirAccess(Unix)::get_current_drive: longest matching prefix.
    int getCurrentDrive() {
        ensureDrives();
        const std::string cur = path::toLowerAscii(getCurrentDir());
        int drive = 0;
        int maxLen = -1;
        for (int i = 0; i < static_cast<int>(drives_.size()); ++i) {
            std::string d = path::toLowerAscii(drives_[i].first);
            if (maxLen < static_cast<int>(d.size()) && path::beginsWith(cur, d)) {
                maxLen = static_cast<int>(d.size());
                drive = i;
            }
        }
        return drive;
    }

    bool drivesAreShortcuts() const {
#if defined(_WIN32)
        return false;
#else
        return true;
#endif
    }

    // Pure helpers for the unix drive list (unit-tested).
    // Godot _filter_drive: /dev devices mounted under /media, /mnt, /home, /run/media.
    static bool isUserMount(const std::string& pFsName, const std::string& pDir) {
        if (!path::beginsWith(pFsName, "/dev")) return false;
        return path::beginsWith(pDir, "/media") || path::beginsWith(pDir, "/mnt") ||
               path::beginsWith(pDir, "/home") || path::beginsWith(pDir, "/run/media");
    }
    // GTK-3 bookmark line "file:///path%20x Label" → "/path x" ("" if not file://).
    static std::string parseGtkBookmark(const std::string& pLine) {
        if (!path::beginsWith(pLine, "file://")) return "";
        std::string rest = pLine.substr(7);
        std::size_t b = rest.find_first_not_of(" \t");
        if (b == std::string::npos) return "";
        std::size_t e = rest.find_first_of(" \t\r\n", b);
        return path::uriFileDecode(rest.substr(b, e == std::string::npos ? std::string::npos : e - b));
    }
    // XDG user-dirs.dirs line: XDG_DESKTOP_DIR="$HOME/Desktop" (OS::get_system_dir).
    static std::string parseXdgUserDir(const std::string& pContent, const std::string& pKey,
                                       const std::string& pHome) {
        const std::string key = "XDG_" + pKey + "_DIR=";
        std::size_t pos = 0;
        while (pos < pContent.size()) {
            std::size_t eol = pContent.find('\n', pos);
            std::string line = pContent.substr(pos, eol == std::string::npos ? std::string::npos : eol - pos);
            pos = (eol == std::string::npos) ? pContent.size() : eol + 1;
            std::size_t b = line.find_first_not_of(" \t");
            if (b == std::string::npos || line[b] == '#') continue;
            line = line.substr(b);
            if (!path::beginsWith(line, key)) continue;
            std::string v = line.substr(key.size());
            if (v.size() >= 2 && v.front() == '"' && v.back() == '"') v = v.substr(1, v.size() - 2);
            if (path::beginsWith(v, "$HOME")) v = pHome + v.substr(5);
            return v;
        }
        return "";
    }

    // ---- Navigation ----------------------------------------------------------
    Error changeDir(const std::string& pDir) {
        std::string tryDir = fixPath(pDir);
        if (!nativeIsDir(tryDir)) return INVALID_PARAMETER;  // Godot: chdir failure
        if (!rootPath_.empty()) {
            const std::string realRoot = resolveReal(rootPath_);
            // Resolved paths: a symlink inside the root must not escape it.
            if (!isInside(resolveReal(tryDir), realRoot)) return INVALID_PARAMETER;
        }
        currentDir_ = tryDir;
        return OK;
    }

    std::string getCurrentDir(bool pIncludeDrive = true) const {
        if (!rootPath_.empty() && !rootString_.empty()) {
            std::string bd = currentDir_.substr(std::min(currentDir_.size(), rootPath_.size()));
            if (path::beginsWith(bd, "/")) bd = bd.substr(1);
            return rootString_ + bd;
        }
        if (!pIncludeDrive && currentDir_.size() >= 2 && currentDir_[1] == ':') {
            return currentDir_.substr(2);  // Godot Windows get_current_dir(false)
        }
        return currentDir_;
    }

    // ---- Creation ------------------------------------------------------------
    Error makeDir(const std::string& pDir) {
#if defined(_WIN32)
        if (path::isWindowsReservedPath(pDir)) return INVALID_PARAMETER;
#endif
        const std::string d = fixPath(pDir);
#if defined(_WIN32)
        if (CreateDirectoryW(FileAccessDisk::wide(path::windowsLongPath(d)).c_str(), nullptr)) return OK;
        DWORD err = GetLastError();
        if (err == ERROR_ALREADY_EXISTS || err == ERROR_ACCESS_DENIED) return ALREADY_EXISTS;
        return CANT_CREATE;
#else
        if (::mkdir(d.c_str(), S_IRWXU | S_IRWXG | S_IROTH | S_IXOTH) == 0) return OK;
        return errno == EEXIST ? ALREADY_EXISTS : CANT_CREATE;
#endif
    }

    // Godot DirAccess::make_dir_recursive.
    Error makeDirRecursive(const std::string& pDir) {
        if (pDir.empty()) return OK;
        std::string full = path::isRelativePath(pDir) ? path::pathJoin(getCurrentDir(), pDir) : pDir;
        for (char& c : full)
            if (c == '\\') c = '/';
        std::string base;
        std::size_t scheme = full.find("://");
        if (scheme != std::string::npos && scheme > 1) {
            base = full.substr(0, scheme + 3);
        } else if (path::isNetworkSharePath(full)) {
            std::size_t pos = full.find('/', 2);
            if (pos == std::string::npos) return INVALID_PARAMETER;
            pos = full.find('/', pos + 1);
            if (pos == std::string::npos) return INVALID_PARAMETER;
            base = full.substr(0, pos + 1);
        } else if (path::beginsWith(full, "/")) {
            base = "/";
        } else if (full.find(":/") != std::string::npos) {
            base = full.substr(0, full.find(":/") + 2);
        } else {
            return INVALID_PARAMETER;
        }
        std::string rest = path::simplifyPath(full.substr(base.size()));
        std::string cur = base;
        std::size_t start = 0;
        while (start <= rest.size()) {
            std::size_t slash = rest.find('/', start);
            std::string part = rest.substr(start, slash == std::string::npos ? std::string::npos : slash - start);
            start = (slash == std::string::npos) ? rest.size() + 1 : slash + 1;
            if (part.empty()) continue;
            cur = path::pathJoin(cur, part);
            Error err = makeDir(cur);
            if (err != OK && err != ALREADY_EXISTS) return err;
        }
        return OK;
    }

    // ---- Queries -------------------------------------------------------------
    bool fileExists(const std::string& pFile) const {
        const std::string f = fixPath(pFile);
#if defined(_WIN32)
        DWORD a = GetFileAttributesW(FileAccessDisk::wide(path::windowsLongPath(f)).c_str());
        return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
#else
        struct stat st = {};
        return ::stat(f.c_str(), &st) == 0 && !S_ISDIR(st.st_mode);
#endif
    }

    bool dirExists(const std::string& pDir) const { return nativeIsDir(fixPath(pDir)); }

    bool isReadable(const std::string& pPath) const { return accessOk(fixPath(pPath), false); }
    bool isWritable(const std::string& pPath) const { return accessOk(fixPath(pPath), true); }

    std::uint64_t getModifiedTime(const std::string& pFile) const {
        return FileAccess::getModifiedTime(fixPath(pFile));
    }

    // Godot DirAccess::exists: true when change_dir would succeed.
    static bool exists(const std::string& pDir) {
        DirAccess da;
        return da.changeDir(pDir) == OK;
    }

    // ---- Rename / remove -----------------------------------------------------
    Error rename(const std::string& pFrom, const std::string& pTo) {
        std::string from = stripTrailingSlash(fixPath(pFrom));
        std::string to = stripTrailingSlash(fixPath(pTo));
#if defined(_WIN32)
        std::wstring wf = FileAccessDisk::wide(path::windowsLongPath(from));
        std::wstring wt = FileAccessDisk::wide(path::windowsLongPath(to));
        if (path::toLowerAscii(from) == path::toLowerAscii(to) && from != to) {
            if (nativeIsDir(from)) return MoveFileW(wf.c_str(), wt.c_str()) ? OK : FAILED;
            // Case-only rename of a file: juggle through a temp name (no
            // GetTempFileNameW — it is not long-path aware).
            std::uint64_t id = static_cast<std::uint64_t>(
                std::chrono::steady_clock::now().time_since_epoch().count());
            std::wstring tmp;
            for (;;) {
                tmp = FileAccessDisk::wide(path::windowsLongPath(from + std::to_string(id++) + ".tmp"));
                HANDLE h = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
                if (h != INVALID_HANDLE_VALUE) {
                    CloseHandle(h);
                    break;
                }
                DWORD le = GetLastError();
                if (le != ERROR_FILE_EXISTS && le != ERROR_SHARING_VIOLATION) return FAILED;
            }
            if (!ReplaceFileW(tmp.c_str(), wf.c_str(), nullptr, 0, nullptr, nullptr)) {
                DeleteFileW(tmp.c_str());
                return FAILED;
            }
            return MoveFileW(tmp.c_str(), wt.c_str()) ? OK : FAILED;
        }
        if (!nativeIsDir(from)) {
            return MoveFileExW(wf.c_str(), wt.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED) ? OK : FAILED;
        }
        if (fileExists(to) && remove(to) != OK) return FAILED;
        if (MoveFileW(wf.c_str(), wt.c_str())) return OK;
        if (GetLastError() == ERROR_NOT_SAME_DEVICE) return moveAcrossDevices(from, to);
        return FAILED;
#else
        int res = ::rename(from.c_str(), to.c_str());
        if (res != 0 && errno == EXDEV) return moveAcrossDevices(from, to);
        return res == 0 ? OK : FAILED;
#endif
    }

    Error remove(const std::string& pPath) {
        const std::string p = stripTrailingSlash(fixPath(pPath));
#if defined(_WIN32)
        std::wstring w = FileAccessDisk::wide(path::windowsLongPath(p));
        DWORD attr = GetFileAttributesW(w.c_str());
        if (attr == INVALID_FILE_ATTRIBUTES) return FAILED;
        auto attempt = [&]() {
            return (attr & FILE_ATTRIBUTE_DIRECTORY) ? RemoveDirectoryW(w.c_str()) != 0 : DeleteFileW(w.c_str()) != 0;
        };
        bool ok = attempt();
        if (!ok && GetLastError() == ERROR_ACCESS_DENIED && (attr & FILE_ATTRIBUTE_READONLY)) {
            SetFileAttributesW(w.c_str(), attr & ~static_cast<DWORD>(FILE_ATTRIBUTE_READONLY));
            ok = attempt();
            if (!ok) SetFileAttributesW(w.c_str(), attr);
        }
        if (!ok) return FAILED;
#else
        struct stat st = {};
        if (::lstat(p.c_str(), &st) != 0) return FAILED;
        int err = (S_ISDIR(st.st_mode) && !S_ISLNK(st.st_mode)) ? ::rmdir(p.c_str()) : ::unlink(p.c_str());
        if (err != 0) return FAILED;
#endif
        if (removeNotification()) removeNotification()(p);
        return OK;
    }

    static void setRemoveNotificationFunc(RemoveNotificationFunc f) { removeNotification() = std::move(f); }

    // ---- Links ---------------------------------------------------------------
    bool isLink(const std::string& pFile) const {
        const std::string f = stripTrailingSlash(fixPath(pFile));
#if defined(_WIN32)
        DWORD a = GetFileAttributesW(FileAccessDisk::wide(path::windowsLongPath(f)).c_str());
        return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_REPARSE_POINT);
#else
        struct stat st = {};
        return ::lstat(f.c_str(), &st) == 0 && S_ISLNK(st.st_mode);
#endif
    }

    std::string readLink(const std::string& pFile) const {
        const std::string f = stripTrailingSlash(fixPath(pFile));
#if defined(_WIN32)
        HANDLE h = CreateFileW(FileAccessDisk::wide(path::windowsLongPath(f)).c_str(), GENERIC_READ, FILE_SHARE_READ,
                               nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
        if (h == INVALID_HANDLE_VALUE) return f;
        DWORD n = GetFinalPathNameByHandleW(h, nullptr, 0, VOLUME_NAME_DOS | FILE_NAME_NORMALIZED);
        if (n == 0) {
            CloseHandle(h);  // FM fix: Godot leaks the handle here
            return f;
        }
        std::wstring buf(n + 1, L'\0');
        DWORD got = GetFinalPathNameByHandleW(h, &buf[0], n + 1, VOLUME_NAME_DOS | FILE_NAME_NORMALIZED);
        CloseHandle(h);
        buf.resize(got);
        return path::stripWindowsLongPrefix(FileAccessDisk::fromWide(buf.c_str()));
#else
        std::vector<char> buf(256);
        for (;;) {
            ssize_t len = ::readlink(f.c_str(), buf.data(), buf.size());
            if (len < 0) return "";
            if (static_cast<std::size_t>(len) < buf.size()) return std::string(buf.data(), static_cast<std::size_t>(len));
            if (buf.size() > (1u << 20)) return "";
            buf.resize(buf.size() * 2);
        }
#endif
    }

    // Godot keeps p_source verbatim when relative (relative symlinks).
    Error createLink(const std::string& pSource, const std::string& pTarget) {
        const std::string target = fixPath(pTarget);
#if defined(_WIN32)
#ifndef SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE
#define SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE 0x2
#endif
        const std::string source = path::isRelativePath(pSource) ? pSource : path::simplifyPath(pSource);
        std::string resolved = path::isRelativePath(source) ? path::pathJoin(path::getBaseDir(target), source) : source;
        DWORD attr = GetFileAttributesW(FileAccessDisk::wide(path::windowsLongPath(resolved)).c_str());
        bool isDir = attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY);
        std::string src = source;
        for (char& c : src)
            if (c == '/') c = '\\';
        std::wstring wsrc = path::isRelativePath(source) ? FileAccessDisk::wide(src)
                                                          : FileAccessDisk::wide(path::windowsLongPath(source));
        DWORD flags = (isDir ? SYMBOLIC_LINK_FLAG_DIRECTORY : 0) | SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE;
        return CreateSymbolicLinkW(FileAccessDisk::wide(path::windowsLongPath(target)).c_str(), wsrc.c_str(), flags)
                   ? OK
                   : FAILED;
#else
        const std::string source = path::isRelativePath(pSource) ? pSource : path::simplifyPath(pSource);
        return ::symlink(source.c_str(), target.c_str()) == 0 ? OK : FAILED;
#endif
    }

    // ---- Filesystem information ----------------------------------------------
    std::uint64_t getSpaceLeft() const {
#if defined(_WIN32)
        ULARGE_INTEGER avail = {};
        std::string p = path::windowsLongPath(currentDir_);
        if (p.back() != '\\') p += "\\";
        if (!GetDiskFreeSpaceExW(FileAccessDisk::wide(p).c_str(), &avail, nullptr, nullptr)) return 0;
        return avail.QuadPart;
#else
        struct statvfs vfs;
        if (::statvfs(currentDir_.c_str(), &vfs) != 0) return 0;
        return static_cast<std::uint64_t>(vfs.f_bavail) * static_cast<std::uint64_t>(vfs.f_frsize);
#endif
    }

    std::string getFilesystemType() const {
#if defined(_WIN32)
        if (path::isNetworkSharePath(currentDir_)) return "Network Share";
        std::size_t colon = currentDir_.find(':');
        if (colon == std::string::npos) return "";
        std::wstring unit = FileAccessDisk::wide(currentDir_.substr(0, colon + 1) + "\\");
        WCHAR volName[MAX_PATH + 1];
        WCHAR fsName[MAX_PATH + 1];
        DWORD serial = 0, maxLen = 0, flags = 0;
        if (GetVolumeInformationW(unit.c_str(), volName, MAX_PATH + 1, &serial, &maxLen, &flags, fsName, MAX_PATH + 1)) {
            std::string r = FileAccessDisk::fromWide(fsName);
            for (char& c : r) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
            return r;
        }
        return "";
#elif defined(__linux__)
        struct statfs fs;
        if (::statfs(currentDir_.c_str(), &fs) != 0) return "";
        return filesystemNameForMagic(static_cast<std::uint32_t>(fs.f_type));
#elif defined(__APPLE__) || defined(__FreeBSD__) || defined(__OpenBSD__) || defined(__NetBSD__)
        struct statfs fs;
        if (::statfs(currentDir_.c_str(), &fs) != 0) return "";
        std::string r = fs.f_fstypename;  // FM: Godot returns "" on BSD/macOS
        for (char& c : r) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        return r;
#else
        return "";
#endif
    }

    // Godot's Linux statfs f_type table (dir_access_unix.cpp).
    static std::string filesystemNameForMagic(std::uint32_t pMagic) {
        static const std::pair<std::uint32_t, const char*> kTable[] = {
            {0x0000adf5u, "ADFS"},     {0x0000adffu, "AFFS"},       {0x5346414fu, "AFS"},
            {0x00000187u, "AUTOFS"},   {0x00c36400u, "CEPH"},       {0x73757245u, "CODA"},
            {0x28cd3d45u, "CRAMFS"},   {0x453dcd28u, "CRAMFS"},     {0x64626720u, "DEBUGFS"},
            {0x73636673u, "SECURITYFS"}, {0xf97cff8cu, "SELINUX"},  {0x43415d53u, "SMACK"},
            {0x858458f6u, "RAMFS"},    {0x01021994u, "TMPFS"},      {0x958458f6u, "HUGETLBFS"},
            {0x73717368u, "SQUASHFS"}, {0x0000f15fu, "ECRYPTFS"},   {0x00414a53u, "EFS"},
            {0xe0f5e1e2u, "EROFS"},    {0x0000ef53u, "EXTFS"},      {0xabba1974u, "XENFS"},
            {0x9123683eu, "BTRFS"},    {0x00003434u, "NILFS"},      {0xf2f52010u, "F2FS"},
            {0xf995e849u, "HPFS"},     {0x00009660u, "ISOFS"},      {0x000072b6u, "JFFS2"},
            {0x58465342u, "XFS"},      {0x6165676cu, "PSTOREFS"},   {0xde5e81e4u, "EFIVARFS"},
            {0x00c0ffeeu, "HOSTFS"},   {0x794c7630u, "OVERLAYFS"},  {0x65735546u, "FUSE"},
            {0xca451a4eu, "BCACHEFS"}, {0x00004d44u, "FAT32"},      {0x2011bab0u, "EXFAT"},
            {0x0000564cu, "NCP"},      {0x00006969u, "NFS"},        {0x7461636fu, "OCFS2"},
            {0x00009fa1u, "OPENPROM"}, {0x0000002fu, "QNX4"},       {0x68191122u, "QNX6"},
            {0x6b414653u, "AFS"},      {0x52654973u, "REISERFS"},   {0x0000517bu, "SMB"},
            {0xff534d42u, "CIFS"},     {0xfe534d42u, "SMB2"},       {0x0027e0ebu, "CGROUP"},
            {0x63677270u, "CGROUP2"},  {0x07655821u, "RDTGROUP"},   {0x74726163u, "TRACEFS"},
            {0x01021997u, "V9FS"},     {0x62646576u, "BDEVFS"},     {0x64646178u, "DAXFS"},
            {0x42494e4du, "BINFMTFS"}, {0x00001cd1u, "DEVPTS"},     {0x6c6f6f70u, "BINDERFS"},
            {0x0bad1deau, "FUTEXFS"},  {0x50495045u, "PIPEFS"},     {0x00009fa0u, "PROC"},
            {0x534f434bu, "SOCKFS"},   {0x62656572u, "SYSFS"},      {0x00009fa2u, "USBDEVICE"},
            {0x11307854u, "MTD_INODE"}, {0x09041934u, "ANON_INODE"}, {0x73727279u, "BTRFS"},
            {0x6e736673u, "NSFS"},     {0xcafe4a11u, "BPF_FS"},     {0x5a3c69f0u, "AAFS"},
            {0x5a4f4653u, "ZONEFS"},   {0x15013346u, "UDF"},        {0x444d4142u, "DMA_BUF"},
            {0x454d444du, "DEVMEM"},   {0x5345434du, "SECRETMEM"},  {0x50494446u, "PID_FS"},
            {0x2fc12fc1u, "ZFS"},      {0x5346544eu, "NTFS"},       {0x7366746eu, "NTFS3"},
        };
        for (const auto& e : kTable)
            if (e.first == pMagic) return e.second;
        return "";
    }

    bool isCaseSensitive(const std::string& pPath) const {
        const std::string f = fixPath(pPath);
#if defined(_WIN32)
        HANDLE h = CreateFileW(FileAccessDisk::wide(path::windowsLongPath(f)).c_str(), 0,
                               FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                               FILE_FLAG_BACKUP_SEMANTICS, nullptr);
        if (h == INVALID_HANDLE_VALUE) return false;
        struct IoStatus {
            union {
                LONG Status;
                PVOID Pointer;
            };
            ULONG_PTR Information;
        } iosb = {};
        struct CaseInfo {
            ULONG Flags;
        } info = {};
        using NtQIF = LONG(WINAPI*)(HANDLE, IoStatus*, PVOID, ULONG, int);
        static NtQIF fn = reinterpret_cast<NtQIF>(reinterpret_cast<void*>(
            GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryInformationFile")));
        LONG out = fn ? fn(h, &iosb, &info, sizeof(info), 71 /*FileCaseSensitiveInformation*/) : -1;
        CloseHandle(h);
        return out >= 0 && (info.Flags & 0x1 /*FILE_CS_FLAG_CASE_SENSITIVE_DIR*/);
#elif defined(__linux__)
        int fd = ::open(f.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd >= 0) {  // FM fix: Godot tests `if (fd)`
            long flags = 0;
            int r = ::ioctl(fd, _IOR('f', 1, long), &flags);
            ::close(fd);
            if (r >= 0) return !(flags & 0x40000000L /* FS_CASEFOLD_FL */);
        }
        return true;
#elif defined(__APPLE__) && defined(_PC_CASE_SENSITIVE)
        long r = ::pathconf(f.c_str(), _PC_CASE_SENSITIVE);
        return r != 0;  // -1 (unknown) → assume sensitive, like Godot's default
#else
        return true;
#endif
    }

    bool isEquivalent(const std::string& pA, const std::string& pB) const {
        const std::string a = fixPath(pA), b = fixPath(pB);
#if defined(_WIN32)
        struct Id128 {
            ULONGLONG Low, High;
        };
        struct IdInfo {
            ULONGLONG Volume;
            Id128 Id;
        };
        auto query = [](const std::string& p, IdInfo& ex, BY_HANDLE_FILE_INFORMATION& fb, bool& usedFb) -> HANDLE {
            HANDLE h = CreateFileW(FileAccessDisk::wide(path::windowsLongPath(p)).c_str(), FILE_READ_ATTRIBUTES,
                                   FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                                   FILE_FLAG_BACKUP_SEMANTICS, nullptr);
            if (h == INVALID_HANDLE_VALUE) return h;
            usedFb = false;
            if (!GetFileInformationByHandleEx(h, static_cast<FILE_INFO_BY_HANDLE_CLASS>(0x12), &ex, sizeof(ex))) {
                usedFb = true;  // USB / network drives without FileIdInfo
                if (!GetFileInformationByHandle(h, &fb)) {
                    CloseHandle(h);
                    return INVALID_HANDLE_VALUE;
                }
            }
            return h;
        };
        IdInfo e1 = {}, e2 = {};
        BY_HANDLE_FILE_INFORMATION f1 = {}, f2 = {};
        bool fb1 = false, fb2 = false;
        HANDLE h1 = query(a, e1, f1, fb1);
        if (h1 == INVALID_HANDLE_VALUE) return a == b;
        HANDLE h2 = query(b, e2, f2, fb2);  // both open: ids are unique only while open
        if (h2 == INVALID_HANDLE_VALUE) {
            CloseHandle(h1);
            return a == b;
        }
        CloseHandle(h1);
        CloseHandle(h2);
        if (fb1 != fb2) return false;
        if (fb1)
            return f1.dwVolumeSerialNumber == f2.dwVolumeSerialNumber && f1.nFileIndexLow == f2.nFileIndexLow &&
                   f1.nFileIndexHigh == f2.nFileIndexHigh;
        return e1.Volume == e2.Volume && e1.Id.Low == e2.Id.Low && e1.Id.High == e2.Id.High;
#else
        struct stat s1 = {}, s2 = {};
        if (::stat(a.c_str(), &s1) != 0 || ::stat(b.c_str(), &s2) != 0) return a == b;
        return s1.st_dev == s2.st_dev && s1.st_ino == s2.st_ino;
#endif
    }

    // ---- Copy / recursive operations -------------------------------------------
    Error copy(const std::string& pFrom, const std::string& pTo, int pChmodFlags = -1) {
        const std::string from = fixPath(pFrom), to = fixPath(pTo);
        if (from == to) return INVALID_PARAMETER;
        Error err = OK;
        {
            FileError fe = FileError::OK;
            Ref<FileAccess> src = FileAccess::open(from, FileAccess::READ, &fe);
            if (src.isNull()) return fromFileError(fe == FileError::OK ? FileError::FAIL_OPEN : fe);
            Ref<FileAccess> dst = FileAccess::open(to, FileAccess::WRITE, &fe);
            if (dst.isNull()) return fromFileError(fe == FileError::OK ? FileError::FAIL_OPEN : fe);
            std::int64_t size = src->getLength();
            const std::int64_t chunk = std::min<std::int64_t>(std::max<std::int64_t>(size, 1), 65536);
            std::vector<std::uint8_t> buf(static_cast<std::size_t>(chunk));
            while (size > 0) {
                std::int64_t got = src->readBuffer(buf.data(), std::min(chunk, size));
                if (got <= 0) {
                    err = FAILED;
                    break;
                }
                if (!dst->storeBuffer(buf.data(), got) || dst->getError() != FileError::OK) {
                    err = FAILED;
                    break;
                }
                size -= got;
            }
            if (err == OK) dst->flush();
        }
        if (err == OK && pChmodFlags != -1) {
            FileError fe = FileAccess::setUnixPermissions(to, static_cast<std::uint32_t>(pChmodFlags));
            if (fe != FileError::OK && fe != FileError::UNAVAILABLE && fe != FileError::ERR_UNSUPPORTED)
                err = fromFileError(fe);
        }
        return err;
    }

    Error copyDir(const std::string& pFrom, const std::string& pTo, int pChmodFlags = -1, bool pCopyLinks = false) {
        const std::string from = fixPath(pFrom);
        std::string to = fixPath(pTo);
        if (!nativeIsDir(from)) return NOT_FOUND;
        if (!nativeIsDir(to)) {
            Error err = makeDirRecursive(to);
            if (err != OK) return err;
        }
        std::set<std::pair<std::uint64_t, std::uint64_t>> visited;
        return copyDirImpl(from, to, pChmodFlags, pCopyLinks, visited, 0);
    }

    // Godot DirAccess::erase_contents_recursive (current dir).
    Error eraseContentsRecursive() { return eraseRecursiveAt(currentDir_, 0); }

    // ---- Absolute-path statics -------------------------------------------------
    static Error makeDirAbsolute(const std::string& pDir) { return DirAccess().makeDir(pDir); }
    static Error makeDirRecursiveAbsolute(const std::string& pDir) { return DirAccess().makeDirRecursive(pDir); }
    static bool dirExistsAbsolute(const std::string& pDir) { return DirAccess().dirExists(pDir); }
    static Error copyAbsolute(const std::string& pFrom, const std::string& pTo, int pChmod = -1) {
        return DirAccess().copy(pFrom, pTo, pChmod);
    }
    static Error renameAbsolute(const std::string& pFrom, const std::string& pTo) {
        return DirAccess().rename(pFrom, pTo);
    }
    static Error removeAbsolute(const std::string& pPath) { return DirAccess().remove(pPath); }

    bool isTemp() const { return isTemp_; }

private:
    static bool isBareDrive(const std::string& p) {
        return p.size() == 2 && p[1] == ':' && ((p[0] >= 'A' && p[0] <= 'Z') || (p[0] >= 'a' && p[0] <= 'z'));
    }
    static std::string stripTrailingSlash(std::string p) {
        while (p.size() > 1 && p.back() == '/' && !(p.size() == 3 && p[1] == ':')) p.pop_back();
        return p;
    }
    static bool isInside(const std::string& p, const std::string& root) {
        if (root.empty()) return true;
        if (!path::beginsWith(p, root)) return false;
        return p.size() == root.size() || root.back() == '/' || p[root.size()] == '/';
    }

    static std::string processCwd() {
#if defined(_WIN32)
        DWORD n = GetCurrentDirectoryW(0, nullptr);
        std::wstring buf(n + 1, L'\0');
        GetCurrentDirectoryW(static_cast<DWORD>(buf.size()), &buf[0]);
        return path::stripWindowsLongPrefix(FileAccessDisk::fromWide(buf.c_str()));
#else
        std::vector<char> buf(1024);
        while (::getcwd(buf.data(), buf.size()) == nullptr) {
            if (errno != ERANGE || buf.size() > (1u << 20)) return "/";
            buf.resize(buf.size() * 2);
        }
        return buf.data();
#endif
    }

    static bool nativeIsDir(const std::string& p) {
#if defined(_WIN32)
        DWORD a = GetFileAttributesW(FileAccessDisk::wide(path::windowsLongPath(p)).c_str());
        return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
#else
        struct stat st = {};
        return ::stat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
#endif
    }

    static bool accessOk(const std::string& p, bool pWrite) {
#if defined(_WIN32)
        DWORD a = GetFileAttributesW(FileAccessDisk::wide(path::windowsLongPath(p)).c_str());
        if (a == INVALID_FILE_ATTRIBUTES) return false;
        return !pWrite || !(a & FILE_ATTRIBUTE_READONLY) || (a & FILE_ATTRIBUTE_DIRECTORY);
#else
        return ::access(p.c_str(), pWrite ? W_OK : R_OK) == 0;
#endif
    }

    static std::string resolveReal(const std::string& p) {
#if defined(_WIN32)
        HANDLE h = CreateFileW(FileAccessDisk::wide(path::windowsLongPath(p)).c_str(), 0,
                               FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                               FILE_FLAG_BACKUP_SEMANTICS, nullptr);
        if (h == INVALID_HANDLE_VALUE) return p;
        wchar_t buf[32768];
        DWORD n = GetFinalPathNameByHandleW(h, buf, 32767, VOLUME_NAME_DOS);
        CloseHandle(h);
        if (n == 0 || n >= 32767) return p;
        buf[n] = 0;
        return path::stripWindowsLongPrefix(FileAccessDisk::fromWide(buf));
#else
        char* r = ::realpath(p.c_str(), nullptr);
        if (!r) return p;
        std::string out = r;
        std::free(r);
        return out;
#endif
    }

    std::vector<std::string> getContents(bool pDirectories) {
        std::vector<std::string> ret;
        if (listDirBegin() != OK) return ret;
        for (std::string s = getNext(); !s.empty(); s = getNext())
            if (currentIsDir() == pDirectories) ret.push_back(s);
        listDirEnd();
        std::sort(ret.begin(), ret.end());
        return ret;
    }

    struct Entry {
        std::string name;
        bool isDir;
    };
    // Raw listing of an absolute dir without touching this object's state.
    static bool listAt(const std::string& pDir, std::vector<Entry>& rOut) {
        DirAccess lister;
        lister.currentDir_ = pDir;
        if (lister.listDirBegin() != OK) return false;
        for (std::string n = lister.getNextRaw(); !n.empty(); n = lister.getNextRaw()) {
            if (n == "." || n == "..") continue;
            rOut.push_back({n, lister.currentIsDir()});
        }
        return true;
    }

    static bool dirIdentity(const std::string& p, std::pair<std::uint64_t, std::uint64_t>& rId) {
#if defined(_WIN32)
        HANDLE h = CreateFileW(FileAccessDisk::wide(path::windowsLongPath(p)).c_str(), FILE_READ_ATTRIBUTES,
                               FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                               FILE_FLAG_BACKUP_SEMANTICS, nullptr);
        if (h == INVALID_HANDLE_VALUE) return false;
        BY_HANDLE_FILE_INFORMATION fi = {};
        bool ok = GetFileInformationByHandle(h, &fi) != 0;
        CloseHandle(h);
        rId = {fi.dwVolumeSerialNumber, (static_cast<std::uint64_t>(fi.nFileIndexHigh) << 32) | fi.nFileIndexLow};
        return ok;
#else
        struct stat st = {};
        if (::stat(p.c_str(), &st) != 0) return false;
        rId = {static_cast<std::uint64_t>(st.st_dev), static_cast<std::uint64_t>(st.st_ino)};
        return true;
#endif
    }

    Error copyDirImpl(const std::string& from, const std::string& to, int chmod, bool copyLinks,
                      std::set<std::pair<std::uint64_t, std::uint64_t>>& visited, int depth) {
        if (depth > 256) return FAILED;
        std::pair<std::uint64_t, std::uint64_t> id;
        if (dirIdentity(from, id) && !visited.insert(id).second) return OK;  // link cycle
        std::vector<Entry> entries;
        if (!listAt(from, entries)) return CANT_OPEN;
        std::vector<std::string> dirs;
        for (const Entry& e : entries) {
            const std::string src = path::pathJoin(from, e.name);
            const std::string dst = path::pathJoin(to, e.name);
            if (copyLinks && isLink(src)) {
                createLink(readLink(src), dst);  // Godot: failure is logged, not fatal
            } else if (e.isDir) {
                dirs.push_back(e.name);
            } else {
                Error err = copy(src, dst, chmod);
                if (err != OK) return err;
            }
        }
        for (const std::string& d : dirs) {
            const std::string dst = path::pathJoin(to, d);
            if (!nativeIsDir(dst)) {
                Error err = makeDir(dst);
                if (err != OK) return err;
            }
            Error err = copyDirImpl(path::pathJoin(from, d), dst, chmod, copyLinks, visited, depth + 1);
            if (err != OK) return err;
        }
        return OK;
    }

    Error eraseRecursiveAt(const std::string& pDir, int depth) {
        if (depth > 256) return FAILED;
        std::vector<Entry> entries;
        if (!listAt(pDir, entries)) return CANT_OPEN;
        std::vector<std::string> dirs, files;
        for (const Entry& e : entries) {
            const std::string p = path::pathJoin(pDir, e.name);
            if (e.isDir && !isLink(p)) dirs.push_back(p);  // never descend through links
            else files.push_back(p);
        }
        for (const std::string& d : dirs) {
            Error err = eraseRecursiveAt(d, depth + 1);
            if (err != OK) return err;
            err = remove(d);
            if (err != OK) return err;
        }
        for (const std::string& f : files) {
            Error err = remove(f);
            if (err != OK) return err;
        }
        return OK;
    }

    Error moveAcrossDevices(const std::string& from, const std::string& to) {
        if (nativeIsDir(from)) {
            Error err = copyDir(from, to, -1, true);
            if (err != OK) return err;
            err = eraseRecursiveAt(from, 0);
            if (err != OK) return err;
            return remove(from);
        }
        Error err = copy(from, to);
        if (err != OK) return err;
#if !defined(_WIN32)
        struct stat st = {};
        if (::stat(from.c_str(), &st) == 0) ::chmod(to.c_str(), st.st_mode & 07777);  // keep mode like mv(1)
#endif
        return remove(from);
    }

    void ensureDrives() {
        if (drivesLoaded_) return;
        drivesLoaded_ = true;
        drives_.clear();
#if defined(_WIN32)
        DWORD mask = GetLogicalDrives();
        for (int i = 0; i < 26; ++i) {
            if (!(mask & (1u << i))) continue;
            std::string drive = std::string(1, static_cast<char>('A' + i)) + ":";
            std::wstring root = FileAccessDisk::wide(drive + "\\");
            if (GetDriveTypeW(root.c_str()) == DRIVE_REMOTE) {
                drives_.push_back({drive, "<network>"});
                continue;
            }
            WCHAR label[MAX_PATH + 1] = {0};
            std::string l;
            if (GetVolumeInformationW(root.c_str(), label, MAX_PATH + 1, nullptr, nullptr, nullptr, nullptr, 0))
                l = FileAccessDisk::fromWide(label);
            drives_.push_back({drive, l});
        }
#else
        std::vector<std::string> list;
        auto add = [&](const std::string& p) {
            if (!p.empty() && std::find(list.begin(), list.end(), p) == list.end()) list.push_back(p);
        };
        add("/");
#if defined(__linux__)
        if (FILE* mtab = ::setmntent("/etc/mtab", "r")) {
            struct mntent mnt;
            char strings[4096];
            while (::getmntent_r(mtab, &mnt, strings, sizeof(strings))) {
                if (mnt.mnt_dir && mnt.mnt_fsname && isUserMount(mnt.mnt_fsname, mnt.mnt_dir)) add(mnt.mnt_dir);
            }
            ::endmntent(mtab);
        }
#endif
        if (const char* home = std::getenv("HOME")) {
            const std::string h = home;
            add(h);
            if (FILE* fd = std::fopen((h + "/.config/gtk-3.0/bookmarks").c_str(), "r")) {
                char line[1024];
                while (std::fgets(line, sizeof(line), fd)) add(parseGtkBookmark(line));
                std::fclose(fd);
            }
            std::string userDirs = FileAccess::getFileAsString(h + "/.config/user-dirs.dirs");
            std::string desktop = parseXdgUserDir(userDirs, "DESKTOP", h);
            if (desktop.empty() && nativeIsDir(h + "/Desktop")) desktop = h + "/Desktop";
            add(desktop);
        }
        std::sort(list.begin(), list.end());
        for (const std::string& p : list) drives_.push_back({p, ""});
#endif
    }

    void deleteTemp() {
        if (!isTemp_ || tempKeep_ || tempPath_.empty()) return;
        isTemp_ = false;
        if (!nativeIsDir(tempPath_)) return;
        if (eraseRecursiveAt(tempPath_, 0) != OK) return;
        remove(tempPath_);
    }

    static Error& lastOpenError() {
        static thread_local Error e = OK;
        return e;
    }
    static RemoveNotificationFunc& removeNotification() {
        static RemoveNotificationFunc f;
        return f;
    }

    AccessType accessType_ = ACCESS_FILESYSTEM;
    std::string currentDir_;
    std::string rootPath_;
    std::string rootString_;
    bool currentIsDir_ = false;
    bool currentIsHidden_ = false;
    bool includeNavigational_ = false;
    bool includeHidden_ = false;
    bool isTemp_ = false;
    bool tempKeep_ = false;
    std::string tempPath_;
    std::vector<std::pair<std::string, std::string>> drives_;  // path, label
    bool drivesLoaded_ = false;
#if defined(_WIN32)
    HANDLE findHandle_ = INVALID_HANDLE_VALUE;
    WIN32_FIND_DATAW findData_ = {};
    bool findPending_ = false;
#else
    DIR* dirStream_ = nullptr;
#endif
};

}  // namespace fm
