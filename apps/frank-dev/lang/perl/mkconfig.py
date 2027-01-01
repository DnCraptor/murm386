#!/usr/bin/env python3
"""lang/perl/mkconfig.py: Perl's config.sh for the board, from one Configure made on a PC.

  lang/perl/mkconfig.py HOST_CONFIG.sh > lang/perl/config.sh

Configure cannot run on the board, so it runs once on the PC (sh Configure -des
-Uusethreads -Uusedl) and this sets what differs: 32-bit sizes with 64-bit
integers, the board's headers (src/cc/include, lang/common/posix/include) and none of
what it does not have (processes, signals, sockets, users, locales, IPC, mmap,
dynamic loading). Perl's own
config_h.SH then makes config.h from it (lang/perl/build.sh).

Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
SPDX-License-Identifier: GPL-3.0-or-later
"""
import re
import sys

# the headers the board has (src/cc/include); every other i_ is undef
HEADERS = {"i_dirent", "i_fenv", "i_inttypes", "i_stdbool", "i_stdint", "i_stdlib", "i_sysstat", "i_systime",
           "i_systypes", "i_time", "i_unistd", "i_fcntl",
           # lang/common/posix/include's
           "i_pwd", "i_grp", "i_locale"}

# functions it has not: d_ names (regular expressions over the name after d_)
NONE = r"""
fork vfork wait4 pipe2 dlopen dirnamlen dlerror dlsymun
setlocale.* newlocale freelocale uselocale duplocale querylocale nl_langinfo.* localeconv.* lc_.* has_.*locale.*
.*locale.* wcs.* wctomb mbtowc mbrtowc wcrtomb mbstowcs wcstombs mblen mbrlen towupper towlower
sigaction sigprocmask sigsetjmp siginfo.* alarm ualarm kill killpg pause sigsuspend sigaltstack
setpgid setpgrp.* getpgid getpgrp.* setsid getppid getpriority setpriority times umask
chown fchown lchown link linkat symlink readlink chroot fchdir fchmod fchmodat fsync fdatasync
flock lockf fcntl.* ioctl select poll mmap munmap mprotect msync madvise mkfifo mknod mkstemp.* mkdtemp
socket sockpair sock.* (get|set|end)host.* gethostprotos (get|set|end)net.* getnetprotos inet.*
(get|set|end)proto.* getprotoprotos (get|set|end)serv.* getservprotos (get|set|end)pw.* pw.*
(get|set|end)gr.* grpasswd getgrps setgrps (get|set|end)sp.* getlogin.*
getgroups setgroups setegid seteuid setgid setuid setregid setreuid setresgid setresuid getresgid
getresuid setrgid setruid crypt.* msg.* sem.* shm.* syscall.* ttyname.* tcgetpgrp tcsetpgrp
statvfs fstatvfs statfs fstatfs ustat getfsstat getmnt.* getmntent hasmntopt
getitimer setitimer gettimeofday_r utime utimes futimes
pthread.* .*_r .*_r_proto
dirfd fpathconf pathconf sysconf
getrlimit setrlimit getrusage
nice uname gethname phostname
truncate ftruncate
backtrace dladdr
sbrk
end[hnps]ent get[hnps]ent set[hnps]ent get[hnps]by.* gethbyaddr getnbyaddr getsbyport getpbynumber
getaddrinfo getnameinfo gai_strerror ip_mreq.* ipv6_mreq htonl cmsghdr_s scm_rights sin6_scope_id
fd_set fd_macros fds_bits union_semun readv writev recvmsg sendmsg open3 openat unlinkat renameat
locconv lstat dup3 ffs ffsl memmem nanosleep sched_yield getpagsz getprior setprior
rewinddir seekdir telldir telldirproto fgetpos fsetpos fseeko ftello timegm tm_tm_gmtoff tm_tm_zone tzname
malloc_size malloc_good_size modfl modflproto frexpl ldexpl sqrtl truncl llrintl lrintl llroundl scalbnl
ilogbl copysignl strtold strtold_l strtod_l strxfrm_l nan nexttoward remquo tgamma lgamma erf erfc j0
isascii isblank ndbm ndbm_h_uses_prototypes statfs_f_flags statfs_s regcomp ctermid syserrlst csh
flockproto drand48proto setvbuf setlinebuf eofnblk
""".split()


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__.split("\n\n")[0])
    lines = open(sys.argv[1]).read().split("\n")
    none = re.compile("^d_(" + "|".join(NONE) + ")$")
    sets = {
        # 32 bits, with 64-bit integers (use64bitint: exact past 2**32, as Perl on a PC)
        "ivtype": "long long", "uvtype": "unsigned long long", "ivsize": "8", "uvsize": "8",
        "ivdformat": '"lld"', "uvuformat": '"llu"', "uvoformat": '"llo"', "uvxformat": '"llx"',
        "uvXUformat": '"llX"',
        "longsize": "4", "ptrsize": "4", "sizesize": "4",
        "i64type": "long long", "u64type": "unsigned long long", "quadtype": "long long",
        "uquadtype": "unsigned long long", "quadkind": "3", "d_quad": "define",
        "nv_preserves_uv_bits": "53", "d_nv_preserves_uv": "undef",
        "lseeksize": "4", "fpossize": "4", "st_ino_size": "4", "byteorder": "1234", "alignbytes": "8",
        "sPRId64": '"lld"', "sPRIi64": '"lli"', "sPRIu64": '"llu"', "sPRIo64": '"llo"',
        "sPRIx64": '"llx"', "sPRIXU64": '"llX"',
        # what it is
        "osname": "frank", "archname": "arm-frank", "myarchname": "arm-frank", "osvers": "1",
        "cc": "fkcc", "ccflags": "", "optimize": "-O2", "ldflags": "", "libs": "", "perllibs": "",
        "usedl": "undef", "usethreads": "undef", "useithreads": "undef", "usemultiplicity": "undef",
        "uselongdouble": "undef", "use64bitint": "define", "use64bitall": "undef",
        "usemymalloc": "n", "d_mymalloc": "undef",
        "d_libm_lib_version": "undef", "xlocale_needed": "undef", "usensgetexecutablepath": "undef", "usekernprocpathname": "undef",
        "myuname": "frank", "cf_by": "frank-dev",
        "sig_name": "ZERO HUP INT QUIT ILL TRAP ABRT BUS FPE KILL USR1 SEGV USR2 PIPE ALRM TERM",
        "sig_num": "0 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15",
        "sig_name_init": '"ZERO", "HUP", "INT", "QUIT", "ILL", "TRAP", "ABRT", "BUS", "FPE", "KILL", "USR1", "SEGV", "USR2", "PIPE", "ALRM", "TERM", 0',
        "sig_num_init": "0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 0",
        "sig_count": "16", "sig_size": "16",
        "privlib": "/frankdev/lang/perl/lib", "privlibexp": "/frankdev/lang/perl/lib",
        "archlib": "/frankdev/lang/perl/lib", "archlibexp": "/frankdev/lang/perl/lib",
        "sitelib": "/frankdev/lang/perl/site", "sitelibexp": "/frankdev/lang/perl/site",
        "sitearch": "/frankdev/lang/perl/site", "sitearchexp": "/frankdev/lang/perl/site",
        "installprivlib": "/frankdev/lang/perl/lib", "installarchlib": "/frankdev/lang/perl/lib",
        "sh": "/bin/sh", "startsh": "#!/bin/sh",
    }
    out = []
    for l in lines:
        m = re.match(r"^([A-Za-z_][A-Za-z0-9_]*)='(.*)'$", l)
        if m:
            k = m.group(1)
            if k in sets:
                l = f"{k}='{sets[k]}'"
            elif k.startswith("i_"):
                l = f"{k}='{'define' if k in HEADERS else 'undef'}'"
            elif none.match(k):
                l = f"{k}='undef'"
        out.append(l)
    print("\n".join(out))


if __name__ == "__main__":
    main()
