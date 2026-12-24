#!/usr/bin/perl
# Runs a command in its own process group and kills the whole group after SECONDS.
#   timeout.pl SECONDS COMMAND [ARG...]
use strict;
use warnings;
use Errno qw(EINTR);

my $secs = shift @ARGV;
die "usage: timeout.pl SECONDS COMMAND [ARG...]\n" unless defined $secs && @ARGV;

my $pid = fork();
die "fork: $!\n" unless defined $pid;
if ($pid == 0) {
    setpgrp(0, 0);
    exec @ARGV or exit 127;
}

my $timed_out = 0;
$SIG{ALRM} = sub {
    $timed_out = 1;
    kill 15, -$pid;
    select(undef, undef, undef, 2);
    kill 9, -$pid;
};
$SIG{TERM} = $SIG{INT} = sub { kill 15, -$pid; exit 130; };

alarm($secs);
my $r;
do { $r = waitpid($pid, 0); } while $r < 0 && $! == EINTR;
alarm(0);

exit 124 if $timed_out;
exit($? & 127 ? 128 + ($? & 127) : $? >> 8);
