<?php
/* Bookr WebLink - shared code for the repair status and stock pages.
 *
 * Bookr writes these files with Setup > Export WebLink files (or
 * "bookr-cli weblink export"); upload them to the folder set below:
 *   upload.dat    the tickets, for index.php
 *   sname.dat     the name of the serial number field
 *   webstock.dat  the stock items marked for the web, for stock.php
 *   currency.dat  the currency sign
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
    if (!is_file($path)) {
        return null;
    }
    $data = file_get_contents($path);
    return $data === false ? null : $data;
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
 * bytes of fields, the notes, then CRLF. */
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
        $tickets[] = $t;
        $pos += 3 + 176 + $nlen;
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
         'body{margin:0;font:16px/1.5 "Segoe UI",Arial,sans-serif;background:#f4f5f7;color:#222}',
         'header{background:#2b4c7e;color:#fff;padding:14px 20px}',
         'header a{color:#fff;text-decoration:none;margin-right:18px}',
         'header b{font-size:20px;margin-right:28px}',
         'main{max-width:860px;margin:24px auto;padding:0 16px}',
         '.card{background:#fff;border:1px solid #dde;border-radius:8px;padding:18px 22px;margin-bottom:18px}',
         'label{display:block;font-size:14px;color:#555;margin:10px 0 4px}',
         'input,select{font:inherit;padding:7px 9px;border:1px solid #bbc;border-radius:5px}',
         'button{font:inherit;padding:8px 18px;border:0;border-radius:5px;background:#2b4c7e;color:#fff;cursor:pointer;margin-top:12px}',
         'table{border-collapse:collapse;width:100%}th,td{text-align:left;padding:7px 8px;border-bottom:1px solid #e3e3ea}',
         'th{font-size:13px;color:#555}td.n,th.n{text-align:right}',
         '.err{background:#fde8e8;border:1px solid #e8b4b4;color:#8a1c1c;padding:10px 14px;border-radius:6px}',
         '.status{display:inline-block;background:#e4eefc;color:#1d3d6e;padding:3px 10px;border-radius:12px;font-weight:600}',
         'dl{display:grid;grid-template-columns:max-content 1fr;gap:6px 18px;margin:14px 0 0}dt{color:#666}dd{margin:0}',
         '.muted{color:#777;font-size:14px}',
         '</style></head><body><header><b>', h($WEBLINK_SHOP), '</b>',
         '<a href="index.php">Repair status</a><a href="stock.php">Stock</a></header><main>';
}

function wl_page_end()
{
    echo '</main></body></html>';
}
