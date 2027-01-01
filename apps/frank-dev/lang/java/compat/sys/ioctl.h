/* frank-dev: no ioctl */
#ifndef FRANK_SYS_IOCTL_H
#define FRANK_SYS_IOCTL_H
#define FIONREAD 0x541B
#define FIONBIO 0x5421
int ioctl(int fd, unsigned long req, ...);
#endif
