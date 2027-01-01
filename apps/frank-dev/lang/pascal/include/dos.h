/* frank-dev — Turbo Pascal 5.5's Dos unit, what lang/pascal/turbo.imp has of it
 * (lang/pascal/rt/dos.c). SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef DOS_H
#define DOS_H
#define ReadOnly 0x01
#define Hidden 0x02
#define SysFile 0x04
#define VolumeID 0x08
#define Directory 0x10
#define Archive 0x20
#define AnyFile 0x3F
extern Void GetTime(unsigned short *hour, unsigned short *minute, unsigned short *second, unsigned short *csec);
extern Void GetDate(unsigned short *year, unsigned short *month, unsigned short *day, unsigned short *dow);
extern Void FSplit(Char *fn, Char *dir, Char *name, Char *ext);
extern Void Exec(Char *path, Char *cmdline);
#endif
