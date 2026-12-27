<?php
/* Bookr WebLink - shared code for the repair status and stock pages.
 *
 * Bookr writes these files with Setup > Export WebLink files (or
 * "bookr-cli weblink export"); upload them to the folder set below:
 *   upload.dat    the tickets, for index.php
 *   sname.dat     the name of the serial number field
 *   webstock.dat  the stock items marked for the web, for stock.php
 *   currency.dat  the currency sign
 *
 * With "Protect the customers' details" ticked in Bookr (Setup > WebLink
 * upload), the names end in .dat.php instead. Those open with a line of PHP
 * that sends nothing, so nobody can download them.
 */

/* Where the .dat files are. By default, this folder. */
$WEBLINK_DATA = __DIR__;

/* The shop's name, shown at the top of each page. */
$WEBLINK_SHOP = 'Our shop';

header('Content-Type: text/html; charset=utf-8');
header('X-Content-Type-Options: nosniff');
header('X-Frame-Options: DENY');
header('Referrer-Policy: same-origin');

function h($s)
{
    return htmlspecialchars((string)$s, ENT_QUOTES | ENT_SUBSTITUTE, 'UTF-8');
}

function wl_read($name)
{
    global $WEBLINK_DATA;
    $path = $WEBLINK_DATA . '/' . $name;
    if (is_file($path . '.php')) {
        $path .= '.php';
    } elseif (!is_file($path)) {
        return null;
    }
    $data = file_get_contents($path);
    if ($data === false) {
        return null;
    }
    if (strncmp($data, '<?php', 5) === 0) { /* a protected file: skip its first line */
        $nl = strpos($data, "\n");
        $data = $nl === false ? '' : (string)substr($data, $nl + 1);
    }
    return $data;
}

/* ---- wrong guesses ----
 * Four digits can be guessed by trying them all, so wrong answers are counted
 * for the visitor's address and for the ticket, over WL_GUESS_TIME seconds.
 * The counts are small files in the server's temporary folder. */
const WL_GUESS_TIME = 3600;
const WL_GUESS_VISITOR = 20;
const WL_GUESS_TICKET = 30;

/* The times of the wrong answers for $key that still count; adds one if $add. */
function wl_guesses($key, $add)
{
    $path = sys_get_temp_dir() . '/bookr-' . sha1(__DIR__ . '|' . $key);
    if (!$add && !is_file($path)) {
        return 0;
    }
    $fp = @fopen($path, 'c+');
    if (!$fp) {
        return 0; /* nowhere to count: the page still works */
    }
    flock($fp, LOCK_EX);
    $now = time();
    $times = [];
    foreach (explode(' ', (string)stream_get_contents($fp)) as $t) {
        if ((int)$t > $now - WL_GUESS_TIME) {
            $times[] = (int)$t;
        }
    }
    if ($add) {
        $times[] = $now;
        $times = array_slice($times, -100);
        ftruncate($fp, 0);
        rewind($fp);
        fwrite($fp, implode(' ', $times));
    }
    fclose($fp);
    return count($times);
}

function wl_visitor()
{
    return 'ip ' . (isset($_SERVER['REMOTE_ADDR']) ? $_SERVER['REMOTE_ADDR'] : '');
}

function wl_locked($ticket)
{
    return wl_guesses(wl_visitor(), false) >= WL_GUESS_VISITOR
        || wl_guesses('ticket ' . $ticket, false) >= WL_GUESS_TICKET;
}

function wl_wrong($ticket)
{
    wl_guesses(wl_visitor(), true);
    wl_guesses('ticket ' . $ticket, true);
}

function wl_small($name, $default)
{
    $v = wl_read($name);
    $v = $v === null ? '' : trim($v);
    return $v === '' ? $default : $v;
}

function wl_currency()
{
    return wl_small('currency.dat', "\u{00A3}");
}

/* Cut fixed-width fields from $rec, in bytes; trailing spaces removed. */
function wl_fields($rec, $widths)
{
    $out = [];
    $pos = 0;
    foreach ($widths as $key => $w) {
        $out[$key] = rtrim(substr($rec, $pos, $w), ' ');
        $pos += $w;
    }
    return $out;
}

/* All tickets in upload.dat: each record is a 3-digit notes length, 176
 * bytes of fields, the notes, then (from Bookr, only when there is one) "E"
 * and a 10-byte estimated cost, then (only when there is one) "M" and a
 * 30-byte manufacturer and 30-byte model, then CRLF. */
function wl_tickets()
{
    $data = wl_read('upload.dat');
    if ($data === null) {
        return null;
    }
    $widths = ['number' => 8, 'received' => 8, 'total' => 10, 'name' => 30,
               'description' => 40, 'serial' => 20, 'status' => 20, 'collect_date' => 8,
               'collect_time' => 8, 'tel' => 4, 'collect_label' => 20];
    $tickets = [];
    $pos = 0;
    $len = strlen($data);
    while ($pos + 3 + 176 <= $len) {
        $nlen = substr($data, $pos, 3);
        if (!ctype_digit($nlen)) {
            break;
        }
        $nlen = (int)$nlen;
        $t = wl_fields(substr($data, $pos + 3, 176), $widths);
        $t['notes'] = substr($data, $pos + 3 + 176, $nlen);
        $t['total'] = trim($t['total']);
        $pos += 3 + 176 + $nlen;
        $t['estimate'] = '';
        if ($pos + 11 <= $len && $data[$pos] === 'E') {
            $t['estimate'] = trim(substr($data, $pos + 1, 10));
            $pos += 11;
        }
        $t['make'] = '';
        if ($pos + 61 <= $len && $data[$pos] === 'M') {
            $t['make'] = trim(trim(substr($data, $pos + 1, 30)) . ' ' . trim(substr($data, $pos + 31, 30)));
            $pos += 61;
        }
        $tickets[] = $t;
        while ($pos < $len && ($data[$pos] === "\r" || $data[$pos] === "\n")) {
            $pos++;
        }
    }
    return $tickets;
}

/* All stock items in webstock.dat: 98 bytes of fields and one byte. */
function wl_stock()
{
    $data = wl_read('webstock.dat');
    if ($data === null) {
        return null;
    }
    $widths = ['number' => 14, 'description' => 30, 'unit' => 16, 'price' => 10,
               'quantity' => 8, 'category' => 20];
    $items = [];
    for ($pos = 0; $pos + 98 <= strlen($data); $pos += 99) {
        $items[] = wl_fields(substr($data, $pos, 98), $widths);
    }
    return $items;
}

function wl_page_begin($title)
{
    global $WEBLINK_SHOP;
    echo '<!DOCTYPE html><html lang="en"><head><meta charset="utf-8">',
         '<meta name="viewport" content="width=device-width, initial-scale=1">',
         '<title>', h($title), ' - ', h($WEBLINK_SHOP), '</title><style>',
         ':root{color-scheme:dark}',
        'body{margin:0;font:16px/1.5 "Segoe UI",Arial,sans-serif;background:#0d0d0d;color:#e6e6e6}',
        'header{background:#161616;border-bottom:3px solid #ff8c1a;padding:14px 20px}',
        'header a{color:#cfcfcf;text-decoration:none;margin-right:18px}header a:hover{color:#ff8c1a}',
        'header b{font-size:20px;margin-right:28px;color:#ff8c1a}',
        'main{max-width:860px;margin:24px auto;padding:0 16px}',
        'h1,h2{color:#f2f2f2}',
        '.card{background:#1b1b1b;border:1px solid #2e2e2e;border-radius:8px;padding:18px 22px;margin-bottom:18px}',
        'label{display:block;font-size:14px;color:#a8a8a8;margin:10px 0 4px}',
        'input,select{font:inherit;padding:7px 9px;border:1px solid #3a3a3a;border-radius:5px;background:#262626;color:#eee}',
        'input:focus,select:focus{outline:none;border-color:#ff8c1a;box-shadow:0 0 0 2px rgba(255,140,26,.35)}',
        'button{font:inherit;padding:8px 18px;border:0;border-radius:5px;background:#ff8c1a;color:#111;font-weight:600;cursor:pointer;margin-top:12px}',
        'button:hover{background:#ffa64d}',
        'a{color:#ff9f40}',
        'table{border-collapse:collapse;width:100%}th,td{text-align:left;padding:7px 8px;border-bottom:1px solid #2c2c2c}',
        'th{font-size:13px;color:#ff8c1a;text-transform:uppercase;letter-spacing:.04em}td.n,th.n{text-align:right}',
        'tr:hover td{background:#222}',
        '.err{background:#2a1512;border:1px solid #7a2e1f;color:#ffb199;padding:10px 14px;border-radius:6px}',
        '.status{display:inline-block;background:rgba(255,140,26,.15);border:1px solid #ff8c1a;color:#ffad5c;padding:3px 10px;border-radius:12px;font-weight:600}',
        'dl{display:grid;grid-template-columns:max-content 1fr;gap:6px 18px;margin:14px 0 0}dt{color:#9a9a9a}dd{margin:0}',
        '.muted{color:#8a8a8a;font-size:14px}',
         '</style></head><body><header><b>', h($WEBLINK_SHOP), '</b>',
         '<a href="index.php">Repair status</a><a href="stock.php">Stock</a></header><main>';
}

function wl_page_end()
{
    echo '</main></body></html>';
}
