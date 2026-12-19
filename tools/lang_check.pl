#!/usr/bin/perl
# lang_check.pl: check the language files in lang/ against the program's text.
# For every lang/xx.tsv: the same printf fields in the same order (%.0s may
# stand for a %s the language doesn't need), the same line breaks and tabs,
# one & where the English has one, nothing HTML would misread, and how much
# of the program's text is translated.
# Usage: perl tools/lang_keys.pl > lang/keys.txt; perl tools/lang_check.pl
use strict; use warnings;
open my $k, '<:raw', 'lang/keys.txt' or die "lang/keys.txt: $!"; chomp(my @keys = <$k>); close $k;
my %want = map { $_ => 1 } @keys;
my $fields = qr/%[-+ 0#]*\d*(?:\.\d+)?(?:ll|l|z|h)?[a-zA-Z%]/;
sub sig { my $s = shift; my @f = $s =~ /($fields)/g; s/^%\.0s$/%s/ for @f; return join ' ', @f; }
sub cnt { my ($s, $re) = @_; my @m = $s =~ /$re/g; return scalar @m; }
my $bad = 0;
for my $f (sort glob 'lang/*.tsv') {
    open my $h, '<:raw', $f or die; my ($n, $tr, %seen) = (0, 0);
    while (my $l = <$h>) {
        $n++; $l =~ s/\r?\n$//; next if $l eq '' || $l =~ /^#/;
        my ($en, $t) = split /\t/, $l, 2;
        my $where = "$f:$n";
        if (!defined $t || $t eq '') { print "$where: no translation\n"; $bad++; next; }
        if ($seen{$en}++) { print "$where: repeated: $en\n"; $bad++; }
        if (!$want{$en}) { print "$where: not in the program: $en\n"; next; }
        $tr++;
        my @e;
        push @e, 'printf fields ' . sig($en) . ' / ' . sig($t) if sig($en) ne sig($t);
        push @e, 'line breaks' if cnt($en, qr/\\n/) != cnt($t, qr/\\n/);
        push @e, 'tabs' if cnt($en, qr/\\t/) != cnt($t, qr/\\t/);
        my $amp = $en =~ /&/ && $en !~ /&&/ && $en !~ / & / ? 1 : 0;
        push @e, 'needs one &' if $amp && cnt($t, qr/&/) != 1;
        push @e, 'has &' if !$amp && $t =~ /&/ && $en !~ /&/;
        push @e, 'has <' if $t =~ /</ && $en !~ /</;
        push @e, 'spaces at the start' if ($en =~ /^(\s*)/)[0] ne ($t =~ /^(\s*)/)[0];
        if (@e) { print "$where: ", join(', ', @e), ": $en\n"; $bad++; }
    }
    close $h;
    printf "%s: %d of %d texts translated (%d%%)\n", $f, $tr, scalar @keys, 100 * $tr / @keys;
}
exit($bad ? 1 : 0);
