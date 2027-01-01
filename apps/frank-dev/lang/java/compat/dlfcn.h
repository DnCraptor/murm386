/* frank-dev: no dynamic libraries */
#ifndef FRANK_DLFCN_H
#define FRANK_DLFCN_H
#define RTLD_LAZY 1
#define RTLD_NOW 2
#define RTLD_GLOBAL 0
#define dlopen(p, f) ((void)(p), (void)(f), (void *)0)
#define dlsym(h, n) ((void)(h), (void)(n), (void *)0)
#define dlclose(h) ((void)(h), 0)
#define dlerror() ((char *)"no dynamic libraries on frank-dev")
#endif
