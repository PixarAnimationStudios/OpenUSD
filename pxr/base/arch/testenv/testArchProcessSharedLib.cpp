//
// Copyright 2026 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//

// This test does not link arch, so that in static builds the test plugin has
// the only copy of arch in the process.  It does not include arch headers
// either, since it does not declare a dependency on arch.
//
// The test plugin registers an exit handler with ArchRegisterProcessExitHandler
// when it is loaded, then main() closes the plugin.  The handler must not run
// when the plugin is closed, only at exit, which holds only if
// ArchRegisterProcessExitHandler pinned the plugin.  The baseline output
// checks the order: the handler's line must come after "Returning from main".

#include <cstdio>
#include <string>

// Macros below are defined in arch/defines.h and arch/library.h, but we cannot
// include those headers because this test does not link arch. Hence duplicating
// the macros here.
#if defined(_WIN32) || defined(_WIN64)
#  define PLUGIN_PREFIX ""
#  define PLUGIN_SUFFIX ".dll"
#  include <Windows.h>
#  include <algorithm>
#else
#  define PLUGIN_PREFIX "lib"
#  if defined(__APPLE__)
#    define PLUGIN_SUFFIX ".dylib"
#  else
#    define PLUGIN_SUFFIX ".so"
#  endif
#  include <dlfcn.h>
#endif

// The functions below are simplified copies of ArchLibraryOpen and
// ArchLibraryClose (arch/library.cpp), because this test cannot link arch.

static void *
_LoadLibrary(std::string path)
{
#if defined(_WIN32) || defined(_WIN64)
    // The path is built from argv[0], which may use forward slashes.
    std::replace(path.begin(), path.end(), '/', '\\');
    void *library = LoadLibraryA(path.c_str());
    if (!library) {
        fprintf(stderr, "Failed to load %s: error %lu\n",
                path.c_str(), GetLastError());
    }
#else
    void *library = dlopen(path.c_str(), RTLD_LAZY);
    if (!library) {
        fprintf(stderr, "Failed to load %s: %s\n", path.c_str(), dlerror());
    }
#endif
    return library;
}

static bool
_CloseLibrary(void *library)
{
#if defined(_WIN32) || defined(_WIN64)
    return FreeLibrary(static_cast<HMODULE>(library));
#else
    return dlclose(library) == 0;
#endif
}

int
main(int /*argc*/, char **argv)
{
    // The test plugin is in the lib directory next to this executable. test is
    // run using its full path, so argv[0] has the executable's directory, we
    // make use of that to find the plugin path.
    std::string path = argv[0];
    path = path.substr(0, path.find_last_of("/\\") + 1) +
        "lib/" PLUGIN_PREFIX "testArchProcessPlugin" PLUGIN_SUFFIX;

    void *plugin = _LoadLibrary(path);
    if (!plugin) {
        return 1;
    }

    printf("Closing plugin\n");
    if (!_CloseLibrary(plugin)) {
        fprintf(stderr, "Failed to close the plugin\n");
        return 1;
    }

    printf("Returning from main\n");
    return 0;
}
