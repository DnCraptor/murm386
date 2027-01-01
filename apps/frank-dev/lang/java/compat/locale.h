/* frank-dev: no locales here: "C" */
#ifndef FRANK_LOCALE_H
#define FRANK_LOCALE_H
#define LC_ALL 0
#define LC_CTYPE 0
#define LC_NUMERIC 0
#define setlocale(c, l) ((void)(c), (void)(l), (char *)"C")
#endif
