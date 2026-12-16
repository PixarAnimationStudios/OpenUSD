//
// Copyright 2016 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#include "pxr/pxr.h"
#include "pxr/base/arch/fileSystem.h"
#include "pxr/base/arch/defines.h"
#include "pxr/base/arch/env.h"
#include "pxr/base/arch/errno.h"
#include "pxr/base/arch/error.h"
#include "pxr/base/arch/export.h"
#include "pxr/base/arch/hints.h"
#include "pxr/base/arch/systemInfo.h"
#include "pxr/base/arch/vsnprintf.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <cerrno>
#include <filesystem>
#include <memory>
#include <utility>
#include <vector>

#include <fcntl.h>
#include <sys/types.h>
#include <sys/stat.h>
#if defined(ARCH_OS_WINDOWS)
#include <functional>
#include <io.h>
#include <process.h>
#include <sys/utime.h>
#include <Windows.h>
#include <WinIoCtl.h>
#else
#if !defined(ARCH_OS_FREEBSD)
#include <alloca.h>
#endif
#include <sys/mman.h>
#include <sys/file.h>
#include <sys/time.h>
#include <unistd.h>
#include <utime.h>
#endif

#if defined(ARCH_OS_FREEBSD)
#include <sys/user.h>
#endif

#if defined(ARCH_OS_DARWIN)
#include "pxr/base/arch/darwin.h"
#endif

PXR_NAMESPACE_OPEN_SCOPE

using std::pair;
using std::string;
using std::set;

#if defined (ARCH_OS_WINDOWS)
namespace {
static inline HANDLE
_FileToWinHANDLE(FILE *file)
{
    return reinterpret_cast<HANDLE>(_get_osfhandle(_fileno(file)));
}

// Call GetFullPathNameW with automatic buffer resizing.  Returns inPath
// unchanged on failure.
std::wstring
_GetFullPathW(const std::wstring& inPath)
{
    std::wstring fullPath(ARCH_PATH_MAX, L'\0');
    DWORD needed = GetFullPathNameW(
        inPath.c_str(), fullPath.size(), fullPath.data(), nullptr);
    while (needed > fullPath.size()) {
        fullPath.resize(needed, L'\0');
        needed = GetFullPathNameW(
            inPath.c_str(), fullPath.size(), fullPath.data(), nullptr);
    }
    if (needed == 0) {
        return inPath;
    }
    fullPath.resize(needed);
    return fullPath;
}

/// Convert a UTF-8 path to a UTF-16 path suitable for Win32 APIs, prepending
/// the long path prefix (\\?\) when the path is long enough to require it.
/// See https://learn.microsoft.com/en-us/windows/win32/fileio/maximum-file-path-limitation
std::wstring
_MakeWinPath(const char *path)
{
    std::wstring wpath;
    if (path == nullptr) {
        return wpath;
    }

    // Win32 APIs that take paths generally fail around MAX_PATH (260)
    // characters.  CreateDirectoryW is even stricter: MAX_PATH minus 12
    // (space for an 8.3 filename within the directory).  We use the
    // stricter threshold to decide when to add the \\?\ prefix, which
    // removes the length limit entirely.
    static constexpr size_t LongPathThreshold = ARCH_PATH_MAX - 12 - 1;
    static constexpr wchar_t LongPrefix[] = LR"(\\?\)";
    static constexpr size_t LongPrefixLen = std::size(LongPrefix) - 1;
    static constexpr wchar_t UNCPrefix[] = LR"(\\?\UNC\)";

    // Convert to UTF-16.
    wpath = ArchWindowsUtf8ToUtf16(path);

    // If path is short or it already starts with a long prefix we're done.
    if (wpath.size() < LongPathThreshold ||
        wpath.compare(0, LongPrefixLen, LongPrefix) == 0) {
        return wpath;
    }
    
    // The \\?\ prefix requires an absolute, normalized path with backslash
    // separators.  _GetFullPathW (calling GetFullPathNameW) provides all of
    // this: it resolves relative paths against the CWD, normalizes . and ..,
    // and returns backslash separators.
    wpath = _GetFullPathW(wpath);
    if (wpath.size() < LongPathThreshold) {
        // Normalization shrunk below the threshold -- no prefix needed.
    } else if (wpath[0] == L'\\' && wpath[1] == L'\\') {
        // Share paths need the UNC prefix.
        wpath = UNCPrefix + wpath.substr(2);
    } else if (wpath[1] == L':' && wpath[2] == L'\\') {
        // Drive-letter abs paths get the normal long prefix.
        wpath = LongPrefix + wpath;
    }

    return wpath;
}
} // anon
#endif // ARCH_OS_WINDOWS

FILE* ArchOpenFile(char const* fileName, char const* mode)
{
#if defined(ARCH_OS_WINDOWS)
    bool hasPlus = strchr(mode, '+') != nullptr;
    bool hasB = strchr(mode, 'b') != nullptr;

    // Allow other processes to read/write/delete the file.  This emulates the
    // unix-like behavior, which our code is primarily accustomed to.
    DWORD shareMode = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;
    DWORD flagsAndAttributes = FILE_ATTRIBUTE_NORMAL;

    DWORD desiredAccess;
    DWORD creationDisposition;
    int openFlags
        = (hasB ? _O_BINARY : _O_TEXT)
        | (hasPlus ? _O_RDWR : _O_RDONLY);
    const char modeChar = mode[0];
    if (modeChar == 'r') {
        desiredAccess = GENERIC_READ | (hasPlus ? GENERIC_WRITE : 0);
        creationDisposition = OPEN_EXISTING;
    }
    else if (modeChar == 'w') {
        desiredAccess = GENERIC_WRITE | (hasPlus ? GENERIC_READ : 0);
        creationDisposition = CREATE_ALWAYS;
        openFlags |= _O_CREAT | _O_TRUNC;
    }
    else if (modeChar == 'a') {
        // The GENERIC_WRITE - FILE_WRITE_DATA produces write permissions to all
        // attributes, etc, but only APPEND permissions for file content.
        desiredAccess =
            (GENERIC_WRITE & ~FILE_WRITE_DATA) | (hasPlus ? GENERIC_READ : 0);
        creationDisposition = OPEN_ALWAYS;
        openFlags |= _O_CREAT | _O_APPEND;
    }
    else {
        // invalid mode.
        return nullptr;
    }

    // Call CreateFileW.
    HANDLE hfile = CreateFileW(
        _MakeWinPath(fileName).c_str(),
        desiredAccess,
        shareMode,
        /* securityAttributes=*/nullptr,
        creationDisposition,
        flagsAndAttributes,
        /* templateFile=*/NULL);

    if (hfile == INVALID_HANDLE_VALUE) {
        // Failed to CreateFileW.
        return nullptr;
    }

    // According to Win32 docs, a successful call to _open_osfhandle transfers
    // ownership of hfile to the C runtime file descriptor, so a later _close()
    // is sufficient to clean up.  There's no need to call CloseHandle().
    int osfHandle = _open_osfhandle((intptr_t)hfile, openFlags);
    if (osfHandle == -1) {
        CloseHandle(hfile);
        return nullptr;
    }

    // According to Win32 docs, a successful call to _fdopen transfers ownership
    // of the osfHandle to the FILE stream, so a later fclose() is sufficient to
    // clean up.  There's no need to call _close.
    FILE *filePtr = _fdopen(osfHandle, mode);
    if (!filePtr) {
        _close(osfHandle);
    }

    return filePtr;
#else
    return fopen(fileName, mode);
#endif
}

bool ArchTouchFile(const std::string& fileName, bool create) {
#if defined(ARCH_OS_WINDOWS)
    const std::wstring winPath = _MakeWinPath(fileName.c_str());
#endif

    if (create) {
#if !defined(ARCH_OS_WINDOWS)
        // Attempt to create the file so it is readable and writable by user,
        // group and other.
        int fd = open(fileName.c_str(),
            O_WRONLY | O_CREAT | O_NONBLOCK | O_NOCTTY,
            S_IRUSR | S_IWUSR | S_IRGRP | S_IWGRP | S_IROTH | S_IWOTH);
        if (fd == -1)
            return false;
        close(fd);
#else
        HANDLE fileHandle =
                ::CreateFileW(winPath.c_str(),
                              GENERIC_WRITE,          // open for write
                              0,                      // not for sharing
                              NULL,                   // default security
                              OPEN_ALWAYS,            // opens existing
                              FILE_ATTRIBUTE_NORMAL,  // normal file
                              NULL);                  // no template

        if (fileHandle == INVALID_HANDLE_VALUE) {
            return false;
        }

        // Close the file
        ::CloseHandle(fileHandle);
#endif
    }

    // Passing NULL to the 'times' argument sets both the atime and mtime to
    // the current time, with millisecond precision.
#if defined(ARCH_OS_WINDOWS)
    return _wutime(winPath.c_str(), /* times */ NULL) == 0;
#else
    return utimes(fileName.c_str(), /* times */ NULL) == 0;
#endif

}

int ArchUnlinkFile(const char* path) {
#if defined(ARCH_OS_WINDOWS)
    return _wunlink(_MakeWinPath(path).c_str());
#else
    return unlink(path);
#endif
}

#if defined(ARCH_OS_WINDOWS)
int ArchRmDir(const char* path)
{
    return RemoveDirectoryW(_MakeWinPath(path).c_str()) ? 0 : -1;
}
#endif

bool
ArchStatIsWritable(const ArchStatType *st)
{
#if defined(ARCH_OS_LINUX) || defined (ARCH_OS_DARWIN) || \
    defined(ARCH_OS_WASM_VM) || defined(ARCH_OS_FREEBSD)
    if (st) {
        return (st->st_mode & S_IWOTH) ||
            ((getegid() == st->st_gid) && (st->st_mode & S_IWGRP)) ||
            ((geteuid() == st->st_uid) && (st->st_mode & S_IWUSR))
            ;
    }
    return false;
#elif defined(ARCH_OS_WINDOWS)
    if (st) {
        return (st->st_mode & _S_IWRITE) ? true : false;
    }
    return false;
#else
#error Unknown system architecture.
#endif
}

bool
ArchGetModificationTime(const char* pathname, double* time)
{
    ArchStatType st;
#if defined(ARCH_OS_WINDOWS)
    if (_wstat64(_MakeWinPath(pathname).c_str(), &st) == 0)
#else
    if (stat(pathname, &st) == 0)
#endif
    {
        *time = ArchGetModificationTime(st);
        return true;
    }
    return false;
}

double
ArchGetModificationTime(const ArchStatType& st)
{
#if defined(ARCH_OS_LINUX) || defined(ARCH_OS_FREEBSD) || \
    defined(ARCH_OS_WASM_VM)
    return st.st_mtim.tv_sec + 1e-9*st.st_mtim.tv_nsec;
#elif defined(ARCH_OS_DARWIN)
    return st.st_mtimespec.tv_sec + 1e-9*st.st_mtimespec.tv_nsec;
#elif defined(ARCH_OS_WINDOWS)
    // NB: this may need adjusting
    return static_cast<double>(st.st_mtime);
#else
#error Unknown system architecture
#endif
}

namespace { // Helpers for ArchNormPath.

enum TokenType { Dot, DotDot, Elem };

typedef pair<string::const_iterator, string::const_iterator> Token;
typedef pair<string::reverse_iterator, string::reverse_iterator> RToken;

template <class Iter>
inline pair<Iter, Iter>
_NextToken(Iter i, Iter end)
{
    pair<Iter, Iter> t;
    for (t.first = i;
         t.first != end && *t.first == '/'; ++t.first) {}
    for (t.second = t.first;
         t.second != end && *t.second != '/'; ++t.second) {}
    return t;
}

template <class Iter>
inline TokenType
_GetTokenType(pair<Iter, Iter> t) {
    size_t len = distance(t.first, t.second);
    if (len == 1 && t.first[0] == '.')
        return Dot;
    if (len == 2 && t.first[0] == '.' && t.first[1] == '.')
        return DotDot;
    return Elem;
}

string
_NormPath(string const &inPath)
{
    // We take one pass through the string, transforming it into a normalized
    // path in-place.  This works since the normalized path never grows, except
    // in the trivial case of '' -> '.'.  In all other cases, every
    // transformation we make either shrinks the string or maintains its size.
    //
    // We track a current 'write' iterator, indicating the end of the normalized
    // path we've built so far and a current token 't', the next slash-delimited
    // path element we will process.  For example, let's walk through the steps
    // we take to normalize the input '/foo/../bar' to produce '/bar'.  To
    // start, the state looks like the following, with the write iterator past
    // any leading slashes, and 't' at the first path token.
    //
    // /foo/../bar
    //  w            <------ 'write' iterator
    //  [  ]         <------ next token 't'
    //
    // We look at the token 't' to determine its type: one of DotDot, Dot, or
    // Elem.  In this case, it's a regular path Elem 'foo' so we simply copy it
    // to the 'write' iterator and advance 't' to the next token.  Then the
    // state looks like:
    //
    // /foo/../bar
    //      w
    //      [ ]
    //
    // Now 't' is a DotDot token '..', so we remove the last path element in the
    // normalized result by scanning backwards from 'w' resetting 'w' to that
    // location to effectively remove the element, then advance 't' to the next
    // token.  Now the state looks like:
    //
    // /foo/../bar
    //  w      [  ]
    //
    // The final token is the regular path Elem 'bar' so we copy it and trim the
    // string to produce the final result '/bar'.
    //

    // This code is fairly optimized for libstdc++'s copy-on-write string.  It
    // takes a copy of 'inPath' to start (refcount bump) but it avoids doing any
    // mutating operation on 'path' until it actually has to.  Doing a mutating
    // operation (even grabbing a non-const iterator) will pay for the malloc
    // and deep copy so we want to avoid that in the common case where the input
    // path is already normalized.

    string path(inPath);

    // Find the first path token.
    Token t = _NextToken(inPath.begin(), inPath.end());

    // Allow zero, one, or two leading slashes, per POSIX.  Three or more get
    // collapsed to one.
    const size_t numLeadingSlashes = distance(inPath.begin(), t.first);
    size_t writeIdx = numLeadingSlashes >= 3 ? 1 : numLeadingSlashes;

    // Save a reverse iterator at where we start the output, we'll use this when
    // scanning backward to handle DotDot tokens.
    size_t firstWriteIdx = writeIdx;

    // Now walk through the string, copying tokens, looking for slashes and dots
    // to handle.
    for (; t.first != inPath.end(); t = _NextToken(t.second, inPath.end())) {
        switch (_GetTokenType(t)) {
        case Elem:
            // Copy the elem.  We avoid mutating 'path' if we've made no changes
            // to the output yet, which is true if the write head is in the same
            // place in the output as it is in the input.
            if (inPath.begin() + writeIdx == t.first) {
                writeIdx += distance(t.first, t.second);
                t.first = t.second;
                if (writeIdx != path.size())
                    ++writeIdx;
            } else {
                while (t.first != t.second)
                    path[writeIdx++] = *t.first++;
                if (writeIdx != path.size())
                    path[writeIdx++] = '/';
            }
            break;
        case Dot:
            // Do nothing, Dots are simply ignored.
            break;
        case DotDot: {
            // Here we are very likely to be modifying the string, so we use
            // non-const iterators and mutate.
            string::reverse_iterator
                rstart(path.begin() + firstWriteIdx),
                rwrite(path.begin() + writeIdx);
            // Find the last token of the output by finding the next token in
            // reverse.
            RToken backToken = _NextToken(rwrite, rstart);
            // If there are no more Elems to consume with DotDots and this is a
            // relative path, or this token is already a DotDot, then copy it to
            // the output.
            if ((rstart == path.rend() && backToken.first == rstart) ||
                _GetTokenType(backToken) == DotDot) {
                path[writeIdx++] = '.';
                path[writeIdx++] = '.';
                if (writeIdx != path.size())
                    path[writeIdx++] = '/';
            } else if (backToken.first != rstart) {
                // Otherwise, consume the last elem by moving writeIdx back to
                // before the elem.
                writeIdx = distance(path.begin(), backToken.second.base());
            }
        }
            break;
        };
    }

    // Remove a trailing slash if we wrote one.  We're careful to use const
    // iterators here to avoid incurring a string copy if it's not necessary (in
    // the case of libstdc++'s copy-on-write basic_string)
    if (writeIdx > firstWriteIdx && path.cbegin()[writeIdx-1] == '/')
        --writeIdx;

    // Trim the string to length if necessary.
    if (writeIdx != path.size())
        path.erase(writeIdx);

    // If the resulting path is empty, return "."
    if (path.empty())
        path.assign(".");

    return path;
}
} // anon

#if defined(ARCH_OS_WINDOWS)
string
ArchNormPath(const string& inPath, bool stripDriveSpecifier)
{
    // Convert backslashes to forward slashes.
    string path = inPath;
    std::replace(path.begin(), path.end(), '\\', '/');

    // Extract the drive specifier.  Note that we don't correctly handle
    // UNC paths or paths that start with \\? (which allow longer paths).
    string prefix;
    if (path.size() >= 2 && path[1] == ':') {
        if (!stripDriveSpecifier) {
            prefix = path.substr(0,2);
        }
        path.erase(0, 2);
    }

    // Normalize and prepend drive specifier, if any.
    return prefix + _NormPath(path);
}
#else
string
ArchNormPath(const string& inPath, bool /*stripDriveSpecifier*/)
{
    return _NormPath(inPath);
}
#endif // defined(ARCH_OS_WINDOWS)

string
ArchAbsPath(const string& path)
{
    if (path.empty()) {
        return path;
    }

#if defined(ARCH_OS_WINDOWS)
    return ArchWindowsUtf16ToUtf8(_GetFullPathW(ArchWindowsUtf8ToUtf16(path)));
#else
    if (path[0] == '/') {
        return ArchNormPath(path);
    }

    std::unique_ptr<char[]> cwd(new char[ARCH_PATH_MAX]);

    if (getcwd(cwd.get(), ARCH_PATH_MAX) == NULL) {
        return path;
    }

    return ArchNormPath(string(cwd.get()) + "/" + path);
#endif
}

bool
ArchGetStatMode(const char *pathname, int *mode)
{
    ArchStatType st;
#if defined(ARCH_OS_WINDOWS)
    if (_wstat64(_MakeWinPath(pathname).c_str(), &st) == 0) {
#else
    if (stat(pathname, &st) == 0) {
#endif
        *mode = st.st_mode;
        return true;
    }
    return false;
}

double
ArchGetAccessTime(const struct stat& st)
{
#if defined(ARCH_OS_LINUX) || defined(ARCH_OS_FREEBSD) || \
    defined(ARCH_OS_WASM_VM)
    return st.st_atim.tv_sec + 1e-9*st.st_atim.tv_nsec;
#elif defined(ARCH_OS_DARWIN)
    return st.st_atimespec.tv_sec + 1e-9*st.st_atimespec.tv_nsec;
#elif defined(ARCH_OS_WINDOWS)
    // NB: this may need adjusting
    return static_cast<double>(st.st_atime);
#else
#error Unknown system architecture
#endif
}

double
ArchGetStatusChangeTime(const struct stat& st)
{
#if defined(ARCH_OS_LINUX) || defined(ARCH_OS_FREEBSD) || \
    defined(ARCH_OS_WASM_VM)
    return st.st_ctim.tv_sec + 1e-9*st.st_ctim.tv_nsec;
#elif defined(ARCH_OS_DARWIN)
    return st.st_ctimespec.tv_sec + 1e-9*st.st_ctimespec.tv_nsec;
#elif defined(ARCH_OS_WINDOWS)
    // NB: this may need adjusting
    return static_cast<double>(st.st_mtime);
#else
#error Unknown system architecture
#endif
}

#if defined (ARCH_OS_WINDOWS)

namespace {
int64_t
_GetFileLength(HANDLE handle)
{
    LARGE_INTEGER sz;
    return GetFileSizeEx(handle, &sz) ? static_cast<int64_t>(sz.QuadPart) : -1;
}
} // anonymous namespace

#endif

int64_t
ArchGetFileLength(FILE *file)
{
    if (!file)
        return -1;
#if defined (ARCH_OS_LINUX) || defined (ARCH_OS_DARWIN) || \
    defined(ARCH_OS_WASM_VM) || defined(ARCH_OS_FREEBSD)
    struct stat buf;
    return fstat(fileno(file), &buf) < 0 ? -1 :
        static_cast<int64_t>(buf.st_size);
#elif defined (ARCH_OS_WINDOWS)
    return _GetFileLength(_FileToWinHANDLE(file));
#else
#error Unknown system architecture
#endif
}

int64_t
ArchGetFileLength(const char* fileName)
{
#if defined (ARCH_OS_LINUX) || defined (ARCH_OS_DARWIN) || \
    defined(ARCH_OS_WASM_VM) || defined(ARCH_OS_FREEBSD)
    struct stat buf;
    return stat(fileName, &buf) < 0 ? -1 : static_cast<int64_t>(buf.st_size);
#elif defined (ARCH_OS_WINDOWS)
    // Open a handle with 0 as the desired access and full sharing.
    // This opens the file even if exclusively locked.
    HANDLE handle =
        CreateFileW(_MakeWinPath(fileName).c_str(), 0,
                    FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                    nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle) {
        const auto result = _GetFileLength(handle);
        CloseHandle(handle);
        return result;
    }
    return -1;
#else
#error Unknown system architecture
#endif
}

string
ArchGetFileName(FILE *file)
{
#if defined (ARCH_OS_LINUX) || defined(ARCH_OS_WASM_VM)
    string result;
    char buf[PATH_MAX];
    ssize_t r = readlink(
        ArchStringPrintf("/proc/self/fd/%d", fileno(file)).c_str(),
        buf, sizeof(buf));
    if (r != -1) {
        result.assign(buf, buf + r);
    }
    return result;
#elif defined (ARCH_OS_DARWIN)
    string result;
    char buf[MAXPATHLEN];
    if (fcntl(fileno(file), F_GETPATH, buf) != -1) {
        result = buf;
    }
    return result;
#elif defined (ARCH_OS_FREEBSD)
    // F_KINFO does not need procfs (unlike /proc/self/fd on Linux).
    string result;
    struct kinfo_file kif;
    kif.kf_structsize = sizeof(kif);
    if (fcntl(fileno(file), F_KINFO, &kif) != -1) {
        result = kif.kf_path;
    }
    return result;
#elif defined (ARCH_OS_WINDOWS)
    string result;
    std::vector<WCHAR> filePath(MAX_PATH);
    HANDLE hfile = _FileToWinHANDLE(file);
    DWORD dwSize = GetFinalPathNameByHandleW(hfile, filePath.data(), MAX_PATH, VOLUME_NAME_DOS);
    // * dwSize == 0. Fail.
    // * dwSize < MAX_PATH. Success, and dwSize returns the size without null terminator.
    // * dwSize >= MAX_PATH. Buffer is too small, and dwSize returns the size with null terminator.
    if (dwSize >= MAX_PATH) {
        filePath.resize(dwSize);
        dwSize = GetFinalPathNameByHandleW(hfile, filePath.data(), dwSize, VOLUME_NAME_DOS);
    }

    if (dwSize != 0) {
        // Strip path prefix if necessary.
        // See https://learn.microsoft.com/en-us/dotnet/standard/io/file-path-formats
        // for format of DOS device paths.

        auto canonicalPath = std::filesystem::canonical(
            std::filesystem::path(filePath.begin(), filePath.begin() + dwSize));
        result = ArchWindowsUtf16ToUtf8(canonicalPath.wstring());
    }
    return result;
#else
#error Unknown system architecture
#endif
}

string
ArchMakeTmpFileName(const string& prefix, const string& suffix)
{
    string  tmpDir = ArchGetTmpDir();

    static std::atomic<int> nCalls(1);
    const int n = nCalls++;
#if defined(ARCH_OS_WINDOWS)
    int pid = _getpid();
#else
    int pid = getpid();
#endif

    if (n == 1)
        return ArchStringPrintf("%s/%s.%d%s", tmpDir.c_str(), prefix.c_str(),
                                pid, suffix.c_str());
    else
        return ArchStringPrintf("%s/%s.%d.%d%s", tmpDir.c_str(), prefix.c_str(),
                                pid, n, suffix.c_str());
}

int
ArchMakeTmpFile(const std::string& prefix, std::string* pathname)
{
    return ArchMakeTmpFile(ArchGetTmpDir(), prefix, pathname);
}

#if defined (ARCH_OS_WINDOWS)

namespace {
// Replace trailing `X`s in `sTemplate` with random letters and numbers and call
// `func` with the result.  If `func` returns true, return the random name,
// otherwise retry up to `maxRetry` times.  If `sTemplate` has no trailing `X`s
// or if `func` never returns true, return the empty string.
std::string
MakeUnique(
    const std::string& sTemplate,
    std::function<bool(const char* name)> func,
    int maxRetry = 1000)
{
    static const bool init = (srand(GetTickCount()), true);
    (void)init;

    std::string attempt;

    const auto xsPos = [&]() {
        auto pos = sTemplate.find_last_not_of("X");
        return pos == sTemplate.npos ? pos : pos + 1; // npos or first 'X'.
    }();
    if (xsPos == sTemplate.npos) {
        return attempt;
    }

    // Fill template with random characters from table.
    const char table[] = "bcdfghjklmnpqrstvwxz0123456789";
    attempt = sTemplate;
    for (int retry = 0; retry != maxRetry; ++retry) {
        for (char *p = attempt.data() + xsPos; *p; ++p) {
            *p = table[rand() % (sizeof(table)-1)];
        }
        // Invoke callback and if successful return the path.  Otherwise repeat
        // with a different random name for up to maxRetry times.
        if (func(attempt.c_str())) {
            return attempt;
        }
    }
    attempt.clear();
    return attempt;
}
}
#endif

#define MAKE_TMP_FORMAT "%s" ARCH_PATH_SEP "%s.XXXXXX"

int
ArchMakeTmpFile(const std::string& tmpdir,
                const std::string& prefix, std::string* pathname)
{
    // Format the template.
    std::string sTemplate =
        ArchStringPrintf(MAKE_TMP_FORMAT, tmpdir.c_str(), prefix.c_str());

#if defined(ARCH_OS_WINDOWS)
    int fd = -1;
    auto cTemplate =
        MakeUnique(sTemplate, [&fd](const char* name) {
            _wsopen_s(&fd, _MakeWinPath(name).c_str(),
                      _O_CREAT | _O_EXCL | _O_RDWR | _O_BINARY,
                      _SH_DENYNO, _S_IREAD | _S_IWRITE);
            return fd != -1;
        });
#else
    char* cTemplate = sTemplate.data();
    // Open the file.
    int fd = mkstemp(cTemplate);
    if (fd != -1) {
        // Make sure file is readable by group.  mkstemp created the
        // file with 0600 permissions.  We want 0640.
        //
        fchmod(fd, 0640);
    }
#endif

    if (fd != -1) {
        // Save the path.
        if (pathname) {
            *pathname = cTemplate;
        }
    }

    return fd;
}

std::string
ArchMakeTmpSubdir(const std::string& tmpdir,
                  const std::string& prefix)
{
    std::string retstr;

    // Format the template.
    std::string sTemplate =
        ArchStringPrintf(MAKE_TMP_FORMAT, tmpdir.c_str(), prefix.c_str());

#if defined(ARCH_OS_WINDOWS)
    retstr =
        MakeUnique(sTemplate, [](const char* name) {
            return CreateDirectoryW(_MakeWinPath(name).c_str(), NULL) != FALSE;
        });
#else
    // Copy template to a writable buffer and open the tmpdir.
    std::string cTemplate = sTemplate;
    char *tmpSubdir = mkdtemp(cTemplate.data());

    if (tmpSubdir) {
        // mkdtemp creates the directory with 0700 permissions.  We
        // want 0750.
        chmod(tmpSubdir, 0750);

        retstr = tmpSubdir;
    }
#endif
    return retstr;
}

static const char* _TmpDir = 0;

ARCH_HIDDEN
void
Arch_InitTmpDir()
{
#if defined(ARCH_OS_WINDOWS)
    std::wstring tmpPath(ARCH_PATH_MAX, L'\0');

    // On Windows, let GetTempPath use the standard env vars, not our own.
    DWORD sizeOfPath = GetTempPathW(tmpPath.size(), tmpPath.data());
    while (sizeOfPath > tmpPath.size()) {
        tmpPath.resize(sizeOfPath, L'\0');
        sizeOfPath = GetTempPathW(tmpPath.size(), tmpPath.data());
    }
    if (sizeOfPath == 0) {
        ARCH_ERROR("Call to GetTempPath failed.");
        _TmpDir = ".";
        return;
    }

    // Strip the trailing slash
    tmpPath.resize(sizeOfPath - 1);
    _TmpDir = _strdup(ArchWindowsUtf16ToUtf8(tmpPath).c_str());
#elif defined(ARCH_OS_DARWIN)
    _TmpDir = strdup(Arch_DarwinGetTemporaryDirectory());
#else
    const std::string tmpdir = ArchGetEnv("TMPDIR");
    if (!tmpdir.empty()) {
        // This function is not exposed in the header; it is only used during
        // Arch_InitConfig. If this is called more than once when TMPDIR is
        // set, the following call will leak a string.
        _TmpDir = strdup(tmpdir.c_str());
    } else {
#if defined(ARCH_OS_WASM_VM)
        // Note: WASM will always create /tmp as part of its in memory
        // filesystem. All data will be lost when the VM is shut down.
        _TmpDir = "/tmp";
#else
        _TmpDir = "/var/tmp";
#endif
    }
#endif
}

const char *
ArchGetTmpDir()
{
    return _TmpDir;
}

// Return the alignment required for file mapping offsets.
static int64_t
Arch_GetMappingGranularity()
{
#if defined(ARCH_OS_WINDOWS)
    SYSTEM_INFO info;
    GetSystemInfo(&info);
    return info.dwAllocationGranularity;
#else
    return ArchGetPageSize();
#endif
}

void
Arch_Unmapper::operator()(char const *mapStart) const
{
    if (!mapStart) {
        return;
    }

    // Compute the delta between the supplied map start and the previous
    // alignment boundary. This value is used to calculate the actual mapped
    // pointer value and length.
    const size_t delta =
        static_cast<size_t>(reinterpret_cast<uintptr_t>(mapStart)
        % Arch_GetMappingGranularity());

    void *ptr = static_cast<void *>(
        const_cast<char *>(mapStart) - delta);
#if defined(ARCH_OS_WINDOWS)
    UnmapViewOfFile(ptr);
#else // assume POSIX
    munmap(ptr, _length + delta);
#endif
}

void
Arch_Unmapper::operator()(char *mapStart) const
{
    (*this)(static_cast<char const *>(mapStart));
}

template <class Mapping>
static inline Mapping
Arch_MapFileRegionImpl(FILE *file,
                       int64_t offset,
                       size_t length,
                       std::string *errMsg)
{
    using PtrType = typename Mapping::pointer;
    constexpr bool isConst =
        std::is_const<typename Mapping::element_type>::value;

    // The offset passed to the OS must be aligned, so round it down and grow
    // the mapping to cover the difference.
    const size_t delta =
        static_cast<size_t>(offset % Arch_GetMappingGranularity());
    const int64_t alignedOffset = offset - static_cast<int64_t>(delta);
    const size_t mapLength = length + delta;

#if defined(ARCH_OS_WINDOWS)
    // The file mapping object must cover through the end of the view.
    uint64_t maxSize = static_cast<uint64_t>(offset) + length;
    DWORD maxSizeHigh = static_cast<DWORD>(maxSize >> 32);
    DWORD maxSizeLow = static_cast<DWORD>(maxSize);
    HANDLE hFileMap = CreateFileMapping(
        _FileToWinHANDLE(file), NULL,
        PAGE_READONLY /* allow read-only or copy-on-write */,
        maxSizeHigh, maxSizeLow, NULL);
    if (hFileMap == NULL)
        return Mapping();
    ULARGE_INTEGER viewOffset;
    viewOffset.QuadPart = static_cast<uint64_t>(alignedOffset);
    auto ptr = static_cast<PtrType>(
        MapViewOfFile(hFileMap, isConst ? FILE_MAP_READ : FILE_MAP_COPY,
                      viewOffset.HighPart, viewOffset.LowPart,
                      mapLength));
    // Close the mapping handle, and return the view pointer.
    CloseHandle(hFileMap);
    return Mapping(ptr ? ptr + delta : nullptr, Arch_Unmapper(length));
#else // Assume POSIX
    auto m = mmap(nullptr, mapLength,
                  isConst ? PROT_READ : PROT_READ | PROT_WRITE,
                  MAP_PRIVATE, fileno(file), alignedOffset);
    Mapping ret(m == MAP_FAILED ? nullptr : static_cast<PtrType>(m) + delta,
                Arch_Unmapper(length));
    if (!ret && errMsg) {
        int err = errno;
        if (err == EINVAL) {
            *errMsg = "bad arguments to mmap()";
        } else if (err == EMFILE || err == ENOMEM) {
            *errMsg = "system limit on mapped regions exceeded, "
                "or out of memory";
        } else {
            *errMsg = ArchStrerror();
        }
    }
    return ret;
#endif
}

template <class Mapping>
static inline Mapping
Arch_MapFileImpl(FILE *file,
                 std::string *errMsg)
{
    using PtrType = typename Mapping::pointer;

    const int64_t fileLength = ArchGetFileLength(file);
    if (fileLength < 0) {
        if (errMsg) {
            *errMsg = "unable to determine file length";
        }

        return Mapping();
    }

    return Arch_MapFileRegionImpl<Mapping>(file, 0, fileLength, errMsg);
}

ArchConstFileMapping
ArchMapFileReadOnly(FILE *file, std::string *errMsg)
{
    return Arch_MapFileImpl<ArchConstFileMapping>(file, errMsg);
}

ArchMutableFileMapping
ArchMapFileReadWrite(FILE *file, std::string *errMsg)
{
    return Arch_MapFileImpl<ArchMutableFileMapping>(file, errMsg);
}

ArchConstFileMapping
ArchMapFileReadOnlyRegion(FILE *file,
                          int64_t offset,
                          size_t length,
                          std::string *errMsg)
{
    if (offset < 0) {
        if (errMsg) {
            *errMsg = "negative offset";
        }
        return ArchConstFileMapping();
    }

    if (length == 0) {
        if (errMsg) {
            *errMsg = "length should not be zero";
        }
        return ArchConstFileMapping();
    }

    const int64_t fileLength = ArchGetFileLength(file);
    if (fileLength < 0) {
        if (errMsg) {
            *errMsg = "unable to determine file length";
        }
        return ArchConstFileMapping();
    }

    if (offset > fileLength) {
        if (errMsg) {
            *errMsg = "requested region exceeds file length";
        }
        return ArchConstFileMapping();
    }
    const uint64_t remaining = static_cast<uint64_t>(fileLength - offset);

    if (length > remaining) {
        if (errMsg) {
            *errMsg = "requested region exceeds file length";
        }
        return ArchConstFileMapping();
    }

    return Arch_MapFileRegionImpl<ArchConstFileMapping>(
        file, offset, length, errMsg);
}

namespace
{

struct _Fcloser
{
    void operator()(FILE *f) const
    {
        if (f) {
            fclose(f);
        }
    }
};

using _UniqueFILE = std::unique_ptr<FILE, _Fcloser>;

} // end anonymous namespace

template <class Mapping>
static inline Mapping
Arch_MapFileImpl(std::string const& path, std::string *errMsg)
{
    _UniqueFILE f(ArchOpenFile(path.c_str(), "rb"));
    if (!f) {
        if (errMsg) {
            *errMsg = ArchStrerror();
        }
        return Mapping();
    }
    return Arch_MapFileImpl<Mapping>(f.get(), errMsg);
}

ArchConstFileMapping
ArchMapFileReadOnly(std::string const& path, std::string *errMsg)
{
    return Arch_MapFileImpl<ArchConstFileMapping>(path, errMsg);
}

ArchConstFileMapping
ArchMapFileReadOnlyRegion(std::string const& path,
                          int64_t offset,
                          size_t length,
                          std::string *errMsg)
{
    _UniqueFILE f(ArchOpenFile(path.c_str(), "rb"));
    if (!f) {
        if (errMsg) {
            *errMsg = ArchStrerror();
        }
        return ArchConstFileMapping();
    }

    return ArchMapFileReadOnlyRegion(
        f.get(), offset, length, errMsg);
}

ArchMutableFileMapping
ArchMapFileReadWrite(std::string const& path, std::string *errMsg)
{
    return Arch_MapFileImpl<ArchMutableFileMapping>(path, errMsg);
}

ARCH_API
void ArchMemAdvise(void const *addr, size_t len, ArchMemAdvice adv)
{
#if defined(ARCH_OS_WINDOWS)
    // No windows implementation yet.  Look at
    // PrefetchVirtualMemory()/OfferVirtualMemory() in future.
#else // assume POSIX
    // Have to adjust addr to be page-size aligned.
    static size_t mask = ~(static_cast<size_t>(sysconf(_SC_PAGESIZE)) - 1);
    uintptr_t addrInt = reinterpret_cast<uintptr_t>(addr);
    uintptr_t alignedAddrInt = addrInt & mask;

    // This must follow ArchMemAdvice exactly.
    int adviceMap[] = {
        /* ArchMemAdviceNormal       = */ POSIX_MADV_NORMAL,
        /* ArchMemAdviceWillNeed     = */ POSIX_MADV_WILLNEED,
        /* ArchMemAdviceDontNeed     = */ POSIX_MADV_DONTNEED,
        /* ArchMemAdviceRandomAccess = */ POSIX_MADV_RANDOM
    };

    int rval = posix_madvise(reinterpret_cast<void *>(alignedAddrInt),
                             len + (addrInt - alignedAddrInt), adviceMap[adv]);
    if (rval != 0) {
        fprintf(stderr, "failed call to posix_madvise(%zd, %zd)"
                "ret=%d, errno=%d '%s'\n",
                alignedAddrInt, len + (addrInt-alignedAddrInt),
                rval, errno, ArchStrerror().c_str());
    }
#endif
}

bool
ArchQueryMappedMemoryResidency(
    void const *addr, size_t len, unsigned char *pageMap)
{
#if defined(ARCH_OS_LINUX)
    int ret = mincore(const_cast<void *>(addr), len, pageMap);
    return ret == 0;
#elif defined (ARCH_OS_DARWIN)
    // On darwin the addr param is 'caddr_t' and the vec param is 'char *'.
    int ret = mincore(
        reinterpret_cast<caddr_t>(const_cast<void *>(addr)), len,
        reinterpret_cast<char *>(pageMap));
    return ret == 0;
#elif defined (ARCH_OS_FREEBSD)
    // On FreeBSD the vec param is 'char *'.
    int ret = mincore(addr, len, reinterpret_cast<char *>(pageMap));
    return ret == 0;
#endif
    // XXX: Not implemented for other platforms yet.
    return false;
}

int64_t
ArchPRead(FILE *file, void *buffer, size_t count, int64_t offset)
{
    if (count == 0)
        return 0;

#if defined(ARCH_OS_WINDOWS)
    HANDLE hFile = _FileToWinHANDLE(file);

    OVERLAPPED overlapped;
    memset(&overlapped, 0, sizeof(overlapped));

    uint64_t uoffset = offset;
    overlapped.OffsetHigh = static_cast<DWORD>(uoffset >> 32);
    overlapped.Offset = static_cast<DWORD>(uoffset);

    DWORD numRead = 0;
    if (ReadFile(hFile, buffer, static_cast<DWORD>(count),
                 &numRead, &overlapped)) {
        return numRead;
    }
    return -1;
#else // assume POSIX
    // Read and check if all got read (most common case).
    int fd = fileno(file);
    // POSIX pread() has implementation-defined behavior when count exceeds
    // INT_MAX. To ensure portability across platforms (particularly macOS),
    // we cap read operations at this limit. Linux already does this
    // internally.
    constexpr int64_t maxChunkSize = INT_MAX;

    int64_t signedCount = static_cast<int64_t>(count);
    int64_t chunkSize = std::min(signedCount, maxChunkSize);
    int64_t nread = pread(fd, buffer, chunkSize, offset);
    if (ARCH_LIKELY(nread == signedCount || nread == 0))
        return nread;

    // Track a total and retry until we read everything or hit EOF or an error.
    int64_t total = 0;
    while (nread != -1 || (nread == -1 && errno == EINTR)) {
        // Update bookkeeping and retry.
        if (nread > 0) {
            total += nread;
            signedCount -= nread;
            chunkSize = std::min(signedCount, maxChunkSize);
            offset += nread;
            buffer = static_cast<char *>(buffer) + nread;
        }
        nread = pread(fd, buffer, chunkSize, offset);
        if (ARCH_LIKELY(nread == signedCount || nread == 0))
            return total + nread;
    }

    // Error case.
    return -1;
#endif
}

int64_t
ArchPWrite(FILE *file, void const *bytes, size_t count, int64_t offset)
{
    if (offset < 0)
        return -1;

#if defined(ARCH_OS_WINDOWS)
    HANDLE hFile = _FileToWinHANDLE(file);

    OVERLAPPED overlapped;
    memset(&overlapped, 0, sizeof(overlapped));

    uint64_t uoffset = offset;
    overlapped.OffsetHigh = static_cast<DWORD>(uoffset >> 32);
    overlapped.Offset = static_cast<DWORD>(uoffset);

    DWORD numWritten = 0;
    if (WriteFile(hFile, bytes, static_cast<DWORD>(count),
                  &numWritten, &overlapped)) {
        return numWritten;
    }
    return -1;
#else // assume POSIX
    // It's claimed that correct, modern POSIX will never return 0 for (p)write
    // unless count is zero.  It will either be the case that some bytes were
    // written, or we get an error return.

    // Write and check if all got written (most common case).
    int fd = fileno(file);
    // POSIX pwrite() has implementation-defined behavior when count exceeds
    // INT_MAX. To ensure portability across platforms (particularly macOS),
    // we cap write operations at this limit. Linux already does this
    // internally.
    constexpr int64_t maxChunkSize = INT_MAX;

    int64_t signedCount = static_cast<int64_t>(count);
    int64_t chunkSize = std::min(signedCount, maxChunkSize);
    int64_t nwritten = pwrite(fd, bytes, chunkSize, offset);
    if (ARCH_LIKELY(nwritten == signedCount))
        return nwritten;

    // Track a total and retry until we write everything or hit an error.
    int64_t total = 0;
    while (nwritten != -1) {
        // Update bookkeeping and retry.
        total += nwritten;
        signedCount -= nwritten;
        chunkSize = std::min(signedCount, maxChunkSize);
        offset += nwritten;
        bytes = static_cast<char const *>(bytes) + nwritten;
        nwritten = pwrite(fd, bytes, chunkSize, offset);
        if (ARCH_LIKELY(nwritten == signedCount))
            return total + nwritten;
    }

    // Error case.
    return -1;
#endif
}

#if defined(ARCH_OS_WINDOWS)

static inline DWORD ArchModeToAccess(int mode)
{
    switch (mode) {
    case X_OK: return FILE_GENERIC_EXECUTE;
    case W_OK: return FILE_GENERIC_WRITE;
    case R_OK: return FILE_GENERIC_READ;
    default:   return FILE_ALL_ACCESS;
    }
}

static int Arch_FileAccessError()
{
    switch (GetLastError()) {
    case ERROR_FILE_NOT_FOUND:
    case ERROR_PATH_NOT_FOUND:
        // No such file.
        errno = ENOENT;
        return -1;

    case ERROR_FILENAME_EXCED_RANGE:
        // path too long
        errno = ENAMETOOLONG;
        return -1;

    case ERROR_INVALID_NAME:
    case ERROR_BAD_PATHNAME:
    case ERROR_BAD_NETPATH:
        // Invalid path.
        errno = ENOTDIR;
        return -1;

    case ERROR_INVALID_DRIVE:
    case ERROR_NOT_READY:
        // Media is missing.
        errno = EIO;
        return -1;

    case ERROR_INVALID_PARAMETER:
        errno = EINVAL;
        return -1;

    default:
        // Unexpected error.  Fall through to report access denied.

    case ERROR_ACCESS_DENIED:
        errno = EACCES;
        return -1;
    }
}

int ArchWindowsFileAccess(const char* path, uint32_t dwAccessMask)
{
    // We take the arg as uint32_t to avoid including Windows.h in our .h.
    DWORD accessMask = dwAccessMask;

    const std::wstring winPath = _MakeWinPath(path);

    const SECURITY_INFORMATION securityInfo = OWNER_SECURITY_INFORMATION |
                                              GROUP_SECURITY_INFORMATION |
                                              DACL_SECURITY_INFORMATION;

    // Get the SECURITY_DESCRIPTOR size.
    DWORD length = 0;
    if (!GetFileSecurityW(winPath.c_str(), securityInfo, NULL, 0, &length)) {
        if (GetLastError() != ERROR_INSUFFICIENT_BUFFER) {
            return Arch_FileAccessError();
        }
    }

    // Get the SECURITY_DESCRIPTOR.
    std::unique_ptr<unsigned char[]> buffer(new unsigned char[length]);
    PSECURITY_DESCRIPTOR security = (PSECURITY_DESCRIPTOR)buffer.get();
    if (!GetFileSecurityW(
            winPath.c_str(), securityInfo, security, length, &length)) {
        return Arch_FileAccessError();
    }


    HANDLE token;
    DWORD desiredAccess = TOKEN_IMPERSONATE | TOKEN_QUERY |
                          TOKEN_DUPLICATE | STANDARD_RIGHTS_READ;
    if (!OpenThreadToken(GetCurrentThread(), desiredAccess, TRUE, &token))
    {
        if (!OpenProcessToken(GetCurrentProcess(), desiredAccess, &token))
        {
            CloseHandle(token);
            errno = EACCES;
            return -1;
        }
    }

    bool result = false;
    HANDLE duplicateToken;
    if (DuplicateToken(token, SecurityImpersonation, &duplicateToken))
    {
        PRIVILEGE_SET privileges = {0};
        DWORD grantedAccess = 0;
        DWORD privilegesLength = sizeof(privileges);
        BOOL accessStatus = FALSE;

        GENERIC_MAPPING mapping;
        mapping.GenericRead = FILE_GENERIC_READ;
        mapping.GenericWrite = FILE_GENERIC_WRITE;
        mapping.GenericExecute = FILE_GENERIC_EXECUTE;
        mapping.GenericAll = FILE_ALL_ACCESS;

        MapGenericMask(&accessMask, &mapping);

        if (AccessCheck(security,
                        duplicateToken,
                        accessMask,
                        &mapping,
                        &privileges,
                        &privilegesLength,
                        &grantedAccess,
                        &accessStatus))
        {
            if (accessStatus) {
                result = true;
            }
            else {
                errno = EACCES;
            }
        }
        CloseHandle(duplicateToken);
    }
    CloseHandle(token);

    return result ? 0 : -1;
}

int ArchFileAccess(const char* path, int mode)
{
    // Simple existence check is handled specially.
    if (mode == F_OK) {
        const std::wstring wpath = _MakeWinPath(path);
        return (GetFileAttributesW(wpath.c_str()) != INVALID_FILE_ATTRIBUTES)
            ? 0 : Arch_FileAccessError();
    }
    return ArchWindowsFileAccess(path, ArchModeToAccess(mode));
}

// https://msdn.microsoft.com/en-us/library/windows/hardware/ff552012.aspx

#define MAX_REPARSE_DATA_SIZE  (16 * 1024)

typedef struct _REPARSE_DATA_BUFFER {
    ULONG   ReparseTag;
    USHORT  ReparseDataLength;
    USHORT  Reserved;
    union {
        struct {
            USHORT  SubstituteNameOffset;
            USHORT  SubstituteNameLength;
            USHORT  PrintNameOffset;
            USHORT  PrintNameLength;
            ULONG   Flags;
            WCHAR   PathBuffer[1];
        } SymbolicLinkReparseBuffer;
        struct {
            USHORT  SubstituteNameOffset;
            USHORT  SubstituteNameLength;
            USHORT  PrintNameOffset;
            USHORT  PrintNameLength;
            WCHAR   PathBuffer[1];
        } MountPointReparseBuffer;
        struct {
            UCHAR  DataBuffer[1];
        } GenericReparseBuffer;
    };
} REPARSE_DATA_BUFFER, *PREPARSE_DATA_BUFFER;
#define SYMLINK_FLAG_RELATIVE 0x00000001

std::string ArchReadLink(const char* path)
{
    HANDLE handle = ::CreateFileW(
        _MakeWinPath(path).c_str(), GENERIC_READ, FILE_SHARE_READ,
        NULL, OPEN_EXISTING,
        FILE_FLAG_OPEN_REPARSE_POINT |
        FILE_FLAG_BACKUP_SEMANTICS, NULL);
    
    if (handle == INVALID_HANDLE_VALUE)
        return std::string();

    std::unique_ptr<unsigned char[]> buffer(new
                               unsigned char[MAX_REPARSE_DATA_SIZE]);
    REPARSE_DATA_BUFFER* reparse = (REPARSE_DATA_BUFFER*)buffer.get();

    // The windows API documentation for DeviceIoControl states the if the
    // lpOverlapped parameter is NULL, lpBytesReturned cannot be NULL.
    DWORD unusedBytesReturned = 0;
    if (!DeviceIoControl(handle, FSCTL_GET_REPARSE_POINT, NULL, 0, reparse,
                         MAX_REPARSE_DATA_SIZE, &unusedBytesReturned, NULL)) {
        CloseHandle(handle);
        return std::string();
    }
    CloseHandle(handle);

    if (IsReparseTagMicrosoft(reparse->ReparseTag)) {
        if (reparse->ReparseTag == IO_REPARSE_TAG_SYMLINK) {
            const size_t length =
                reparse->SymbolicLinkReparseBuffer.PrintNameLength /
                                                                sizeof(WCHAR);
            std::unique_ptr<WCHAR[]> reparsePath(new WCHAR[length + 1]);
            wcsncpy(reparsePath.get(),
              &reparse->SymbolicLinkReparseBuffer.PathBuffer[
              reparse->SymbolicLinkReparseBuffer.PrintNameOffset / sizeof(WCHAR)
              ], length);

            reparsePath.get()[length] = 0;

            string str = ArchWindowsUtf16ToUtf8(reparsePath.get());

            // Symlinks can be absolute, or relative to the parent directory.
            // Deal with the relative case here by prepending the parent path.
            if ((reparse->SymbolicLinkReparseBuffer.Flags &
                 SYMLINK_FLAG_RELATIVE) == SYMLINK_FLAG_RELATIVE)
            {
                string fullpath = ArchAbsPath(path);
                string::size_type i = fullpath.find_last_of("/\\");
                if (i != string::npos)
                {
                    // Grab the parent directory path, including the trailing
                    // slash, and insert it ahead of the relative symlink path.
                    string dirpath = fullpath.substr(0, i+1);
                    str.insert(0, dirpath);
                }
            }

            return str;
        }
        else if (reparse->ReparseTag == IO_REPARSE_TAG_MOUNT_POINT) {
            const size_t length =
                reparse->MountPointReparseBuffer.PrintNameLength /
                                                                sizeof(WCHAR);
            std::unique_ptr<WCHAR[]> reparsePath(new WCHAR[length + 1]);
            wcsncpy(reparsePath.get(),
              &reparse->MountPointReparseBuffer.PathBuffer[
              reparse->MountPointReparseBuffer.PrintNameOffset / sizeof(WCHAR)
              ], length);

            reparsePath.get()[length] = 0;

            string str = ArchWindowsUtf16ToUtf8(reparsePath.get());

            // Mount point paths starting with \?? are NT Object Manager paths
            // and cannot be used as file paths, so disable converting the path
            // by returning the original path.
            //
            // See: https://superuser.com/questions/1069055/what-is-the-function-of-question-marks-in-file-system-paths-in-windows-registry
            if (str.length() >= 3 && str.substr(0, 3) == "\\??")
                return path;

            // Note that junctions do not support the relative path form
            // like SYMLINKS do, so nothing more to do here.

            return str;
        }
    }

    return std::string();
}

#else

std::string
ArchReadLink(const char* path)
{
    if (!path || !path[0]) {
        return std::string();
    }

    // Make a buffer for the link on the heap.
    // Explicit deleter to work around libc++ bug.
    // See https://llvm.org/bugs/show_bug.cgi?id=18350.
    ssize_t size = ARCH_PATH_MAX;
    std::unique_ptr<char, std::default_delete<char[]> > buffer;

    // Read the link.
    while (true) {
        // Allocate the buffer.
        buffer.reset(new char[size]);
        if (!buffer) {
            // Not enough memory.
            return std::string();
        }

        // Read the link.
        const ssize_t n = readlink(path, buffer.get(), size);
        if (n == -1) {
            // We can't read the link.
            return std::string();
        }
        else if (n >= size) {
            // We don't have enough space.  Find out how much space we need.
            struct stat sb;
            if (lstat(path, &sb) == 0) {
                size = sb.st_size + 1;
            }
            else {
                size *= 2;
            }
        }
        else {
            // Success.  readlink() doesn't NUL terminate.
            buffer.get()[n] = '\0';
            return std::string(buffer.get());
        }
    }
}

#endif

ARCH_API
void ArchFileAdvise(
    FILE *file, int64_t offset, size_t count, ArchFileAdvice adv)
{
#if defined(ARCH_OS_WINDOWS)
    // No windows implementation yet.  Not clear what's equivalent.
#elif defined(ARCH_OS_DARWIN)
    // No macOS implementation; posix_fadvise does not exist on that platform.
#else // assume POSIX
    // This must follow ArchFileAdvice exactly.
    int adviceMap[] = {
        /* ArchFileAdviceNormal       = */ POSIX_FADV_NORMAL,
        /* ArchFileAdviceWillNeed     = */ POSIX_FADV_WILLNEED,
        /* ArchFileAdviceDontNeed     = */ POSIX_FADV_DONTNEED,
        /* ArchFileAdviceRandomAccess = */ POSIX_FADV_RANDOM
    };
    int rval = posix_fadvise(fileno(file), offset, static_cast<off_t>(count),
                             adviceMap[adv]);
    if (rval != 0) {
        fprintf(stderr, "failed call to posix_fadvise(%d, %zd, %zd)"
                "ret=%d, errno=%d '%s'\n",
                fileno(file), offset, static_cast<off_t>(count),
                rval, errno, ArchStrerror().c_str());
    }
#endif
}


#if defined(ARCH_OS_WINDOWS)

std::string ArchWindowsUtf16ToUtf8(const std::wstring &wstr)
{
    if (wstr.empty()) return std::string();
    // first call is only to get required size for string
    int size = WideCharToMultiByte(
        CP_UTF8, 0, wstr.data(), (int)wstr.size(), NULL, 0, NULL, NULL);
    if (size == 0) return std::string();
    std::string str(size, 0);
    if (WideCharToMultiByte(CP_UTF8, 0, wstr.data(), (int)wstr.size(),
                            &str[0], size, NULL, NULL) == 0) {
        return std::string();
    }
    return str;
}

std::wstring ArchWindowsUtf8ToUtf16(const std::string &str)
{
    if (str.empty()) return std::wstring();
    // first call is only to get required size for wstring
    int size = MultiByteToWideChar(
        CP_UTF8, 0, str.data(), (int)str.size(), NULL, 0);
    if (size == 0) return std::wstring();
    std::wstring wstr(size, 0);
    if(MultiByteToWideChar(
           CP_UTF8, 0, str.data(), (int)str.size(), &wstr[0], size) == 0) {
        return std::wstring();
    }
    return wstr;
}

#endif

PXR_NAMESPACE_CLOSE_SCOPE
