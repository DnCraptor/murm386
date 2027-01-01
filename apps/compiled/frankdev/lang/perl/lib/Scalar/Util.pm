# frank-dev — Scalar::Util in Perl (its own is compiled): the builtin:: functions of Perl 5.40 and a few more
package Scalar::Util;
use strict;
use warnings;
no warnings 'experimental::builtin';
use Exporter 'import';
our $VERSION = '1.63';
our @EXPORT_OK = qw(blessed reftype refaddr weaken unweaken isweak looks_like_number dualvar readonly openhandle);

sub blessed($)  { builtin::blessed($_[0]) }
sub reftype($)  { builtin::reftype($_[0]) }
sub refaddr($)  { builtin::refaddr($_[0]) }
sub weaken($)   { builtin::weaken($_[0]) }
sub unweaken($) { builtin::unweaken($_[0]) }
sub isweak($)   { builtin::is_weak($_[0]) }

sub looks_like_number {
    my $v = shift;
    return 0 unless defined $v;
    return 1 if ref $v && overload::Method($v, '0+');
    return $v =~ /\A\s*[-+]?(?:(?:\d+(?:\.\d*)?|\.\d+)(?:[eE][-+]?\d+)?|0[xX][0-9a-fA-F]+|Inf(?:inity)?|NaN)\s*\z/i ? 1 : 0;
}

sub dualvar($$) { $_[1] }   # (the string: a true dual value needs the compiled module)

sub readonly { Internals::SvREADONLY($_[0]) ? 1 : 0 }

sub openhandle {
    my $fh = shift;
    return defined(eval { fileno($fh) }) ? $fh : undef;
}
1;
