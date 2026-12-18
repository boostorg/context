#!/usr/bin/env perl

#          Copyright Oliver Kowalke 2026.
# Distributed under the Boost Software License, Version 1.0.
#    (See accompanying file LICENSE_1_0.txt or copy at
#          http://www.boost.org/LICENSE_1_0.txt)

# Checks the assembly GCC emits for alpha (g++ -S): every exception landing pad has to
# start with the computation of the global pointer from the landing pad address
# (`ldah $29,0($26)` of a !gpdisp pair, or the ldgp macro). The unwinder enters a landing
# pad with $26 holding its address, so an instruction ahead of that computation leaves the
# catch handler or cleanup with a wrong global pointer. GCC places spill code there when
# an asm statement declares callee-saved registers clobbered; the inline switch saves
# them itself for that reason. Whether such code crashes depends on the data layout, this
# check does not.
#
# usage: perl check_alpha_landing_pads.pl file.s...

use strict;
use warnings;

my ( $pads, $bad) = ( 0, 0);
for my $file ( @ARGV) {
    open( my $in, '<', $file) or die "$file: $!\n";
    my @lines = <$in>;
    close( $in);
    # the landing pads are the labels the call-site tables of the LSDA refer to
    my %pad;
    for ( @lines) {
        $pad{ $1} = 1 if /^\s*\.uleb128\s+(\$L\d+)-\$L(?:FB|COLDB)\d+\s*$/;
    }
    for my $i ( 0 .. $#lines) {
        next unless $lines[ $i] =~ /^(\$L\d+):/ && $pad{ $1};
        my $label = $1;
        my $j = $i + 1;
        # skip directives, labels, comments and empty lines
        ++$j while $j <= $#lines && $lines[ $j] =~ /^\s*(?:\.|\$[\w.]+:|#|$)/;
        ++$pads;
        next if $j <= $#lines && $lines[ $j] =~ /^\s*(?:ldah|ldgp)\s+\$29,0\(\$26\)/;
        ++$bad;
        print "$file: landing pad $label starts with: ",
            $j <= $#lines ? $lines[ $j] : "end of file\n";
    }
}
print "$pads landing pads, $bad without the global pointer computation first\n";
exit( 0 == $bad && 0 < $pads ? 0 : 1);
