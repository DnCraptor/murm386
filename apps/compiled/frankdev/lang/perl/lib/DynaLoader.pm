# frank-dev — miniperl loads no compiled modules (see XSLoader.pm)
package DynaLoader;
our $VERSION = '1.56';
sub bootstrap {
    my $module = $_[0];
    die "Can't load '$module': Perl on frank-dev has no compiled modules (only those written in Perl)\n";
}
sub dl_load_flags { 0 }
1;
