# frank-dev — Errno for the board: its <errno.h>'s numbers (Perl's own is made from the system's
# by its build). $!{ENOENT} is true when $! is that error.
package Errno;
use strict;
use Exporter 'import';
our $VERSION = '1.38';
my %num = (
    EACCES => 13,
    EADDRINUSE => 98,
    EAGAIN => 11,
    EBADF => 9,
    EBUSY => 16,
    ECHILD => 10,
    ECONNREFUSED => 111,
    ECONNRESET => 104,
    EDOM => 33,
    EEXIST => 17,
    EINPROGRESS => 115,
    EINTR => 4,
    EINVAL => 22,
    EIO => 5,
    EISDIR => 21,
    EMFILE => 24,
    ENAMETOOLONG => 36,
    ENOENT => 2,
    ENOEXEC => 8,
    ENOMEM => 12,
    ENOSPC => 28,
    ENOSYS => 38,
    ENOTCONN => 107,
    ENOTDIR => 20,
    ENOTEMPTY => 39,
    ENOTSUP => 95,
    EOPNOTSUPP => 95,
    EPERM => 1,
    EPIPE => 32,
    ERANGE => 34,
    ESPIPE => 29,
    ETIMEDOUT => 110,
    EWOULDBLOCK => 11,
    EXDEV => 18,
);
our @EXPORT_OK = keys %num;
our %EXPORT_TAGS = (POSIX => [keys %num]);
{
    no strict 'refs';
    for my $n (keys %num) { my $v = $num{$n}; *{$n} = sub () { $v } }
}
sub TIEHASH { bless [], $_[0] }
sub FETCH { my (undef, $k) = @_; exists $num{$k} && $! + 0 == $num{$k} ? $num{$k} : 0 }
sub STORE { die "ERRNO hash is read only!\n" }
sub EXISTS { exists $num{$_[1]} }
sub FIRSTKEY { my @k = keys %num; $k[0] }
sub NEXTKEY { my @k = sort keys %num; for my $i (0 .. $#k - 1) { return $k[$i + 1] if $k[$i] eq $_[1] } undef }
sub _tie_it { tie %{$_[0]}, __PACKAGE__ }   # (Perl ties %! itself, by this)
1;
