# frank-dev — miniperl loads no compiled modules: a module that has a Perl fallback (Data::Dumper) takes it
package XSLoader;
our $VERSION = '0.32';
sub load {
    my $module = $_[0] || caller;
    die "Can't load '$module': Perl on frank-dev has no compiled modules (only those written in Perl)\n";
}
1;
