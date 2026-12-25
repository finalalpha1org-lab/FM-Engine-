// ============================================================================
// FM Engine — Core: FileAccessPipe (ported from Godot
// drivers/unix/file_access_unix_pipe.{h,cpp} and
// drivers/windows/file_access_windows_pipe.{h,cpp}, MIT)
// ----------------------------------------------------------------------------
// A FileAccess over a pipe:
//   - openExisting(readFd, writeFd, blocking): wraps descriptors/handles that
//     were created by OS::executeWithPipe (child stdio) or by the caller.
//   - openInternal("pipe://name"): named pipe for IPC with other processes.
//       unix:    FIFO at /tmp/<name> (mkfifo 0600, opened O_RDWR|O_NONBLOCK|
//                O_CLOEXEC, unlinked on close when we created it)
//       Windows: \\.\pipe\LOCAL\<name> — connect to an existing server or
//                create one (PIPE_ACCESS_DUPLEX, byte mode, PIPE_NOWAIT).
//   - getLength() = bytes currently buffered (FIONREAD / PeekNamedPipe).
//
// Improvements over Godot:
//   - SIGPIPE is suppressed *per thread* (pthread_sigmask + sigtimedwait to
//     consume a generated signal) instead of Godot's process-wide
//     signal(SIGPIPE, SIG_IGN)/restore pair, which races with other threads
//     and can drop a signal another thread legitimately expected.
//   - The descriptor flags are only touched for valid descriptors (Godot
//     calls fcntl(-1)/CloseHandle(nullptr) for the stderr-only pipe).
//   - Non-blocking reads that find no data return 0 bytes with error OK
//     (Godot reports ERR_FILE_CANT_READ, indistinguishable from a broken pipe);
//     a closed write end is reported as FAIL_EOF.
//   - EINTR is retried.
//
// License: MIT (ported from Godot Engine) / FM Engine.
// ============================================================================
#pragma once

#include <core/FileAccess.h>

#include <string>

#if defined(_WIN32)
// <windows.h> already included by FileAccess.h
#else
#include <csignal>
#include <ctime>
#include <fcntl.h>
#include <pthread.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace fm {

class FileAccessPipe : public FileAccess {
public:
#if defined(_WIN32)
    using NativeHandle = HANDLE;
    static NativeHandle invalidHandle() { return nullptr; }
#else
    using NativeHandle = int;
    static NativeHandle invalidHandle() { return -1; }
#endif

    FileAccessPipe() = default;
    ~FileAccessPipe() override { closeInternal(); }

    // Maps "pipe://a/b" to the platform pipe path (pure; unit-tested).
    static std::string pipePathFor(const std::string& pName, bool pWindows =
#if defined(_WIN32)
                                                                  true
#else
                                                                  false
#endif
    ) {
        std::string n = pName;
        if (path::beginsWith(n, "pipe://")) n = n.substr(7);
        for (char& c : n)
            if (c == '/') c = '_';
        return pWindows ? std::string("\\\\.\\pipe\\LOCAL\\") + n : std::string("/tmp/") + n;
    }

    FileError openExisting(NativeHandle pRead, NativeHandle pWrite, bool pBlocking) {
        closeInternal();
        pathSrc_.clear();
        unlinkOnClose_ = false;
        fd_[0] = pRead;
        fd_[1] = pWrite;
        if (!pBlocking) setBlocking(false);
        error_ = status_ = FileError::OK;
        return FileError::OK;
    }

    bool openInternal(const std::string& pPath, int /*pMode*/) {
        closeInternal();
        pathSrc_ = pPath;
        path_ = pipePathFor(pPath);
#if defined(_WIN32)
        std::wstring w = FileAccessDisk::wide(path_);
        HANDLE h = CreateFileW(w.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                               FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h == INVALID_HANDLE_VALUE) {
            h = CreateNamedPipeW(w.c_str(), PIPE_ACCESS_DUPLEX, PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_NOWAIT,
                                 1, 4096, 4096, 0, nullptr);
            if (h == INVALID_HANDLE_VALUE) {
                error_ = status_ = FileError::FAIL_OPEN;
                return false;
            }
            ConnectNamedPipe(h, nullptr);
        }
        fd_[0] = h;
        fd_[1] = h;
#else
        struct stat st = {};
        if (::stat(path_.c_str(), &st) != 0) {
            if (::mkfifo(path_.c_str(), 0600) != 0) {
                error_ = status_ = FileError::FAIL_OPEN;
                return false;
            }
            unlinkOnClose_ = true;
        } else if (!S_ISFIFO(st.st_mode)) {
            error_ = status_ = FileError::ALREADY_IN_USE;  // name used by a regular file
            return false;
        }
        int f = ::open(path_.c_str(), O_RDWR | O_CLOEXEC | O_NONBLOCK);
        if (f < 0) {
            error_ = status_ = (errno == ENOENT ? FileError::FILE_NOT_FOUND : FileError::FAIL_OPEN);
            if (unlinkOnClose_) {
                ::unlink(path_.c_str());
                unlinkOnClose_ = false;
            }
            return false;
        }
        fd_[0] = f;
        fd_[1] = f;
#endif
        error_ = status_ = FileError::OK;
        return true;
    }

    bool isOpen() const override { return fd_[0] != invalidHandle() || fd_[1] != invalidHandle(); }
    void close() override { closeInternal(); }
    std::string getPath() const override { return pathSrc_; }
    std::string getPathAbsolute() const override { return pathSrc_; }
    std::string getNativePath() const { return path_; }

    // Pipes have no position: length = bytes available right now.
    std::int64_t getLength() const override {
        if (fd_[0] == invalidHandle()) return 0;
#if defined(_WIN32)
        DWORD rem = 0;
        if (!PeekNamedPipe(fd_[0], nullptr, 0, nullptr, &rem, nullptr)) return 0;
        return rem;
#else
        int rem = 0;
        if (::ioctl(fd_[0], FIONREAD, &rem) != 0) return 0;
        return rem;
#endif
    }
    std::int64_t getPosition() const override { return 0; }
    bool seek(std::int64_t) override { return false; }
    bool seekEnd(std::int64_t) override { return false; }
    bool eofReached() const override { return false; }

    std::int64_t readBuffer(std::uint8_t* pDest, std::int64_t pLength) override {
        if (fd_[0] == invalidHandle() || (!pDest && pLength > 0)) {
            error_ = FileError::FAIL_READ;
            return 0;
        }
        if (pLength <= 0) return 0;
#if defined(_WIN32)
        DWORD got = 0;
        BOOL ok = ReadFile(fd_[0], pDest, static_cast<DWORD>(pLength), &got, nullptr);
        if (!ok) {
            DWORD le = GetLastError();
            error_ = (le == ERROR_NO_DATA) ? FileError::OK
                     : (le == ERROR_BROKEN_PIPE) ? FileError::FAIL_EOF
                                                 : FileError::FAIL_READ;
            return 0;
        }
        error_ = FileError::OK;  // short reads are normal on pipes
        return got;
#else
        for (;;) {
            ssize_t r = ::read(fd_[0], pDest, static_cast<std::size_t>(pLength));
            if (r < 0) {
                if (errno == EINTR) continue;
                error_ = (errno == EAGAIN || errno == EWOULDBLOCK) ? FileError::OK : FileError::FAIL_READ;
                return 0;
            }
            error_ = (r == 0) ? FileError::FAIL_EOF : FileError::OK;  // 0 → writer closed
            return r;
        }
#endif
    }

    bool getBuffer(std::uint8_t* pDest, std::int64_t pLength) override {
        std::int64_t got = readBuffer(pDest, pLength);
        if (got != pLength) {
            if (error_ == FileError::OK) error_ = FileError::FAIL_READ;
            return false;
        }
        return true;
    }

    bool storeBuffer(const std::uint8_t* pSource, std::int64_t pLength) override {
        if (fd_[1] == invalidHandle() || (!pSource && pLength > 0)) {
            error_ = FileError::FAIL_WRITE;
            return false;
        }
#if defined(_WIN32)
        DWORD wrote = 0;
        BOOL ok = WriteFile(fd_[1], pSource, static_cast<DWORD>(pLength), &wrote, nullptr);
        if (!ok || wrote != static_cast<DWORD>(pLength)) {
            error_ = FileError::FAIL_WRITE;
            return false;
        }
#else
        ssize_t r = writeNoSigpipe(fd_[1], pSource, static_cast<std::size_t>(pLength));
        if (r != static_cast<ssize_t>(pLength)) {
            error_ = FileError::FAIL_WRITE;
            return false;
        }
#endif
        error_ = FileError::OK;
        return true;
    }

    void setBlocking(bool pBlocking) {
#if defined(_WIN32)
        DWORD mode = PIPE_READMODE_BYTE | (pBlocking ? PIPE_WAIT : PIPE_NOWAIT);
        if (fd_[0]) SetNamedPipeHandleState(fd_[0], &mode, nullptr, nullptr);
        if (fd_[1] && fd_[1] != fd_[0]) SetNamedPipeHandleState(fd_[1], &mode, nullptr, nullptr);
#else
        for (int i = 0; i < 2; ++i) {
            if (fd_[i] < 0 || (i == 1 && fd_[1] == fd_[0])) continue;
            int fl = ::fcntl(fd_[i], F_GETFL);
            ::fcntl(fd_[i], F_SETFL, pBlocking ? (fl & ~O_NONBLOCK) : (fl | O_NONBLOCK));
        }
#endif
    }

#if !defined(_WIN32)
    // write(2) that can never raise SIGPIPE in the process (thread-safe).
    static ssize_t writeNoSigpipe(int pFd, const void* pBuf, std::size_t pLen) {
        sigset_t block, old, pending;
        sigemptyset(&block);
        sigaddset(&block, SIGPIPE);
        sigpending(&pending);
        const bool wasPending = sigismember(&pending, SIGPIPE);
        pthread_sigmask(SIG_BLOCK, &block, &old);
        ssize_t r;
        do {
            r = ::write(pFd, pBuf, pLen);
        } while (r < 0 && errno == EINTR);
        int savedErrno = errno;
        if (r < 0 && savedErrno == EPIPE && !wasPending) {
            // Consume the SIGPIPE we just generated (thread-directed).
#if defined(__APPLE__)
            int sig;
            sigpending(&pending);
            if (sigismember(&pending, SIGPIPE)) sigwait(&block, &sig);
#else
            struct timespec zero = {0, 0};
            while (sigtimedwait(&block, nullptr, &zero) == -1 && errno == EINTR) {
            }
#endif
        }
        pthread_sigmask(SIG_SETMASK, &old, nullptr);
        errno = savedErrno;
        return r;
    }
#endif

private:
    void closeInternal() {
        if (fd_[0] == invalidHandle() && fd_[1] == invalidHandle()) return;
#if defined(_WIN32)
        if (fd_[1] && fd_[1] != fd_[0]) CloseHandle(fd_[1]);
        if (fd_[0]) CloseHandle(fd_[0]);
#else
        if (fd_[1] >= 0 && fd_[1] != fd_[0]) ::close(fd_[1]);
        if (fd_[0] >= 0) ::close(fd_[0]);
        if (unlinkOnClose_) ::unlink(path_.c_str());
#endif
        unlinkOnClose_ = false;
        fd_[0] = invalidHandle();
        fd_[1] = invalidHandle();
    }

    NativeHandle fd_[2] = {invalidHandle(), invalidHandle()};
    std::string pathSrc_;
    std::string path_;
    bool unlinkOnClose_ = false;
};

}  // namespace fm
