# frank-dev — use lib 'dir': dir first in @INC (Perl's lib.pm is made by its build; this is the part a script uses)
package lib;
our $VERSION = '0.65';
sub import {
    shift;
    for my $d (reverse @_) {
        @INC = grep { $_ ne $d } @INC;
        unshift @INC, $d;
    }
}
sub unimport {
    shift;
    my %no = map { $_ => 1 } @_;
    @INC = grep { !$no{$_} } @INC;
}
1;
