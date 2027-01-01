# frank-dev — List::Util in Perl (its own is compiled): the functions people reach for
package List::Util;
use strict;
use warnings;
use Exporter 'import';
our $VERSION = '1.63';
our @EXPORT_OK = qw(first any all none notall sum sum0 product min max minstr maxstr reduce reductions
                    shuffle uniq uniqnum uniqstr pairs pairkeys pairvalues pairmap head tail zip mesh);

sub first(&@) { my $c = shift; for (@_) { return $_ if $c->() } undef }
sub any(&@)   { my $c = shift; for (@_) { return 1 if $c->() } 0 }
sub all(&@)   { my $c = shift; for (@_) { return 0 unless $c->() } 1 }
sub none(&@)  { my $c = shift; for (@_) { return 0 if $c->() } 1 }
sub notall(&@) { my $c = shift; for (@_) { return 1 unless $c->() } 0 }
sub sum  { return undef unless @_; my $s = 0; $s += $_ for @_; $s }
sub sum0 { my $s = 0; $s += $_ for @_; $s }
sub product { my $p = 1; $p *= $_ for @_; $p }
sub min { return undef unless @_; my $m = shift; for (@_) { $m = $_ if $_ < $m } $m }
sub max { return undef unless @_; my $m = shift; for (@_) { $m = $_ if $_ > $m } $m }
sub minstr { return undef unless @_; my $m = shift; for (@_) { $m = $_ if $_ lt $m } $m }
sub maxstr { return undef unless @_; my $m = shift; for (@_) { $m = $_ if $_ gt $m } $m }

sub reduce(&@) {
    my $c = shift;
    return undef unless @_;
    my $pkg = caller;
    no strict 'refs';
    local (*{"${pkg}::a"}, *{"${pkg}::b"});
    my $acc = shift;
    for my $x (@_) {
        *{"${pkg}::a"} = \$acc;
        *{"${pkg}::b"} = \$x;
        $acc = $c->();
    }
    $acc;
}

sub reductions(&@) {
    my $c = shift;
    return () unless @_;
    my $pkg = caller;
    no strict 'refs';
    local (*{"${pkg}::a"}, *{"${pkg}::b"});
    my @r = (my $acc = shift);
    for my $x (@_) {
        *{"${pkg}::a"} = \$acc;
        *{"${pkg}::b"} = \$x;
        push @r, ($acc = $c->());
    }
    @r;
}

sub shuffle {
    my @a = @_;
    for (my $i = @a; --$i > 0;) {
        my $j = int rand($i + 1);
        @a[$i, $j] = @a[$j, $i];
    }
    @a;
}

sub uniq { my %s; grep { !$s{defined $_ ? $_ : "\0undef"}++ } @_ }
sub uniqstr { my %s; grep { !$s{$_}++ } @_ }
sub uniqnum { my %s; grep { !$s{0 + $_}++ } @_ }

sub pairs { my @p; while (@_) { my ($k, $v) = splice @_, 0, 2; push @p, bless [$k, $v], 'List::Util::_Pair' } @p }
sub pairkeys { my @k; for (my $i = 0; $i < @_; $i += 2) { push @k, $_[$i] } @k }
sub pairvalues { my @v; for (my $i = 1; $i < @_ + 1; $i += 2) { push @v, $_[$i] } @v }
sub pairmap(&@) {
    my $c = shift;
    my $pkg = caller;
    no strict 'refs';
    local (*{"${pkg}::a"}, *{"${pkg}::b"});
    my @r;
    while (@_) {
        my ($k, $v) = splice @_, 0, 2;
        *{"${pkg}::a"} = \$k;
        *{"${pkg}::b"} = \$v;
        push @r, $c->();
    }
    @r;
}
sub head { my $n = shift; $n < 0 ? @_[0 .. $#_ + $n] : @_[0 .. ($n > @_ ? @_ : $n) - 1] }
sub tail { my $n = shift; $n < 0 ? @_[-$n .. $#_] : @_[($n > @_ ? 0 : @_ - $n) .. $#_] }
sub zip  { my $m = 0; for (@_) { $m = @$_ if @$_ > $m } map { my $i = $_; [map { $_->[$i] } @_] } 0 .. $m - 1 }
sub mesh { my $m = 0; for (@_) { $m = @$_ if @$_ > $m } map { my $i = $_; map { $_->[$i] } @_ } 0 .. $m - 1 }

package List::Util::_Pair;
sub key   { $_[0][0] }
sub value { $_[0][1] }
1;
