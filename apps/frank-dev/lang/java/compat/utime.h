/* frank-dev: utime does nothing (FAT times are the card's) */
#ifndef FRANK_UTIME_H
#define FRANK_UTIME_H
#include <time.h>
struct utimbuf { time_t actime, modtime; };
#define utime(p, t) ((void)(p), (void)(t), 0)
#endif
