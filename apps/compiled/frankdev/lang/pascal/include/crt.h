/* frank-dev — Turbo Pascal 5.5's Crt unit for p2c's C (lang/pascal/turbo.imp,
 * lang/pascal/rt/crt.c): the board's text screen, its keys and the beeper.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef CRT_H
#define CRT_H

#define BW40 0
#define CO40 1
#define BW80 2
#define CO80 3
#define Mono 7
#define Font8x8 256
#define C40 CO40
#define C80 CO80
#define Black 0
#define Blue 1
#define Green 2
#define Cyan 3
#define Red 4
#define Magenta 5
#define Brown 6
#define LightGray 7
#define DarkGray 8
#define LightBlue 9
#define LightGreen 10
#define LightCyan 11
#define LightRed 12
#define LightMagenta 13
#define Yellow 14
#define White 15
#define Blink 128

extern boolean CheckBreak, CheckEOF, DirectVideo, CheckSnow;
extern unsigned short LastMode, WindMin, WindMax;
extern uchar TextAttr;

extern boolean kbhit(void);       /* KeyPressed */
extern Char getch(void);          /* ReadKey: an extended key is #0, then its scan code */
extern Void AssignCrt(FILE **f);
extern Void ClrEol(void);
extern Void ClrScr(void);
extern Void Delay(int ms);
extern Void DelLine(void);
extern Void GotoXY(int x, int y);
extern Void HighVideo(void);
extern Void InsLine(void);
extern Void LowVideo(void);
extern Void NormVideo(void);
extern Void NoSound(void);
extern Void Sound(int hz);
extern Void TextBackground(int color);
extern Void TextColor(int color);
extern Void TextMode(int mode);
extern uchar WhereX(void);
extern uchar WhereY(void);
extern Void Window(int x1, int y1, int x2, int y2);

#endif
