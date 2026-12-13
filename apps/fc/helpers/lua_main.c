/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <stdio.h>
#include <string.h>
#include <unistd.h>

int lua_main(int argc, char **argv);

int main(int argc, char **argv) {
    /* FDC passes an absolute script name. The EZ runtime initially resolves
     * relative I/O beside FDLUA.COM. Give require() and io.open() the
     * script's directory while keeping arg[0] and the REPL intact. */
    if (argc > 1 && argv[1][0] && argv[1][1] == ':') {
        const char *path = argv[1];
        const char *last = NULL;
        for (const char *p = path + 2; *p; ++p)
            if (*p == '/' || *p == '\\') last = p;
        if (last) {
            char dir[FILENAME_MAX];
            size_t n = last == path + 2 ? 3u : (size_t)(last - path);
            if (n >= sizeof dir) return 1;
            memcpy(dir, path, n);
            dir[n] = 0;
            if (chdir(dir)) {
                fprintf(stderr, "lua: cannot enter %s\n", dir);
                return 1;
            }
        }
    }
    return lua_main(argc - 1, argv + 1);
}
