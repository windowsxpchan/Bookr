#!/usr/bin/perl
# lang_keys.pl: list every piece of text in Bookr's Windows program that a
# language file can translate, one per line, escaped as in the .tsv files.
# Usage: perl tools/lang_keys.pl > lang/keys.txt
use strict; use warnings;
my %k;
sub unesc_c { my $s = shift; $s =~ s/\\x([0-9A-Fa-f]{2})/chr(hex $1)/ge; $s =~ s/\\(["\\'?])/$1/g; return $s; }
sub esc { my $s = shift; $s =~ s/\\(?![nt])/\\\\/g; return $s; }
sub add {
    my $s = unesc_c(shift);
    (my $w = $s) =~ s/%[-+ 0#]*\d*(?:\.\d+)?(?:ll|l|z|h)?[a-zA-Z]//g;
    return unless $w =~ /[A-Za-z]{2,}/;
    return if $s =~ m{^(?:[/,]|Accept:|Cache-Control|Software\\|Bookr(?:Home|Main|Latest|-updater)?$|LatestPanel$|Home(?:Buttons|Counters)$|DataFolder$|AutoUpdate$|image/|HH:MM$|YYYY-MM-DD$|MMMM yyyy$)|\.h$|\\r|^\s*\xE2\x80\xA2|\xC3\xA9 \xC3\xBC|12\.34|^%s - Bookr$};
    return if $s =~ m{://} || ($s !~ /\w+ \w+ \w+/ && $s =~ m{^\.|\.(?:exe|html?|tsv|txt|dat|css|js|png|ico|json|php|pdf|lock|tmp|bak|csv)\b});
    return if $s =~ m{^[a-z_]+$|^[A-Z_]{2,}$|^[A-Za-z_]+\(|^(?:Arial|Consolas|Segoe[^"]*|Button|ComboBox|Static|Bookr-windows-|Bookr |Tahoma|Courier New|SysDateTimePick32|BookrBold|BookrLangDone|BookrPage)$|^HTTP/|\\\\};
    $k{esc($s)} = 1;
}
my $lit = qr/"((?:[^"\\\n]|\\.)*)"/;
for my $f (glob('src/gui/*.c'), 'src/core/receipt.c', 'src/core/activity.c', 'src/core/booking.c',
               'src/core/notify.c') {
    next unless -f $f;
    next if $f =~ m{/(?:lan_http|lan_pages|compat|theme)\.c$};
    open my $h, '<:raw', $f or die; local $/; my $src = <$h>; close $h;
    $src =~ s{/\*.*?\*/}{}gs; $src =~ s{//[^\n]*}{}g;
    $src =~ s/^\s*#\s*include[^\n]*//mg;
    # join adjacent literals
    1 while $src =~ s/"\s*\n\s*L?"//;
    # anything marked for translation, whatever it looks like
    while ($src =~ /\b(?:TRW?_NOOP|TR|trw)\(\s*L?$lit/g) { my $s = unesc_c($1); $k{esc($s)} = 1 if $s =~ /[A-Za-z]{2,}/ && $s !~ /^(?:Arial|AutoUpdate|Bookr(?:Home|Main)?|DataFolder|MMMM yyyy|Segoe .*)$/; }
    while ($src =~ /L?$lit/g) {
        my $s = $1;
        add($s) if $s =~ / / || $s =~ /^&?[A-Z][a-z]/ || $s =~ /^\(?[a-z]+(?: [a-z]+)*\)?$/ && length $s > 3;
    }
}
# the error messages (wt_status_str)
{
    open my $s, '<:raw', 'src/core/strutil.c' or die; local $/; my $src = <$s>; close $s;
    my ($fn) = $src =~ /wt_status_str\(wt_status s\)\n\{(.*?)\n\}/s;
    add($1) while $fn =~ /return $lit/g;
}
# the network view pages: text between tags, placeholders, titles, confirm()
{
    open my $p, '<:raw', 'src/gui/lan_pages.c' or die; local $/; my $src = <$p>; close $p;
    $src =~ s{/\*.*?\*/}{}gs;
    1 while $src =~ s/"\s*\n\s*"//;
    while ($src =~ /$lit/g) {
        my $s = unesc_c($1);
        $s =~ s{<script.*?(?:</script>|\z)}{}gs; $s =~ s{<style.*?(?:</style>|\z)}{}gs;
        for my $a ($s =~ /(?:placeholder|title|aria-label)="([^"]*)"/g, $s =~ /confirm\('((?:[^'\\]|\\.)*)'/g) { add($a) unless $a =~ /%/; }
        (my $t = $s) =~ s/<[^>]*>/\x00/g;
        $t =~ s/^[^\x00<]*<.*//s;
        for my $seg (split /\x00/, $t) { $seg =~ s/^\s+|\s+$//g; next if $seg =~ /%|[<>{};=]|^&\w+;$/; add($seg) if $seg =~ /[A-Za-z]{2,}/; }
    }
}
open my $h, '<:raw', 'src/gui/bookr.rc' or die; local $/; my $rc = <$h>; close $h;
$rc =~ s{//[^\n]*}{}g;
while ($rc =~ /^\s*(?:CAPTION|LTEXT|RTEXT|CTEXT|PUSHBUTTON|DEFPUSHBUTTON|AUTOCHECKBOX|AUTORADIOBUTTON|GROUPBOX|CONTROL|MENUITEM|POPUP)\s+"((?:[^"\n]|"")*)"/mg) {
    my $s = $1; $s =~ s/""/"/g;
    $s =~ s/\\t.*//;   # menu shortcut part
    add($s);
}
$k{OK} = 1; # the OK buttons
print "$_\n" for sort keys %k;
