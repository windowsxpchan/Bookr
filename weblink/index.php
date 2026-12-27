<?php
/* Bookr WebLink - repair status. The customer gives the ticket number from
 * their booking slip and the last 4 digits of their phone number. */
require __DIR__ . '/weblink.php';

$no = isset($_GET['ticket']) ? trim((string)$_GET['ticket']) : '';
$tel = isset($_GET['tel']) ? trim((string)$_GET['tel']) : '';
$found = null;
$error = '';

if ($no !== '' || $tel !== '') {
    $want = strtoupper(preg_replace('/\s+/', '', $no));
    if (ctype_digit($want) && strlen($want) < 8) {
        $want = str_pad($want, 8, '0', STR_PAD_LEFT); /* 178 -> 00000178 */
    }
    if ($want === '' || strlen($want) > 8) {
        $error = 'Please enter the ticket number from your booking slip.';
    } elseif (!preg_match('/^\d{4}$/', $tel)) {
        $error = 'Please enter the last 4 digits of your phone number.';
    } elseif (wl_locked($want)) {
        http_response_code(429);
        $error = 'There have been too many wrong tries. Please try again in an hour, or phone us.';
    } else {
        $tickets = wl_tickets();
        if ($tickets === null) {
            $error = 'Repair status isn\'t available just now. Please try again later.';
        } else {
            foreach ($tickets as $t) {
                if (strtoupper($t['number']) === $want && $t['tel'] === $tel) {
                    $found = $t;
                    break;
                }
            }
            if (!$found) {
                wl_wrong($want);
                $error = 'No repair matches that ticket number and phone number. Please check '
                       . 'them against your booking slip.';
            }
        }
    }
}

wl_page_begin('Repair status');
echo '<h1>Repair status</h1>';
if ($error !== '') {
    echo '<p class="err">', h($error), '</p>';
}
if ($found) {
    $serial = wl_small('sname.dat', 'Serial number');
    echo '<div class="card"><h2>Ticket ', h($found['number']), ' <span class="status">',
         h($found['status'] !== '' ? $found['status'] : 'Booked in'), '</span></h2><dl>',
         '<dt>Name</dt><dd>', h($found['name']), '</dd>';
    if ($found['make'] !== '') {
        echo '<dt>Device</dt><dd>', h($found['make']), '</dd>';
    }
    echo '<dt>Fault</dt><dd>', h($found['description']), '</dd>';
    if ($found['serial'] !== '') {
        echo '<dt>', h($serial), '</dt><dd>', h($found['serial']), '</dd>';
    }
    echo '<dt>Booked in</dt><dd>', h($found['received']), '</dd>';
    if ($found['collect_date'] !== '') {
        echo '<dt>', h($found['collect_label'] !== '' ? $found['collect_label'] : 'Collect on'),
             '</dt><dd>', h(trim($found['collect_date'] . ' ' . $found['collect_time'])), '</dd>';
    }
    if ($found['estimate'] !== '' && (float)$found['estimate'] != 0.0) {
        echo '<dt>Estimated cost</dt><dd>', h(wl_currency() . $found['estimate']), '</dd>';
    }
    if ($found['total'] !== '' && (float)$found['total'] != 0.0) {
        $done = in_array($found['status'], ['Closed', 'Collected'], true);
        echo '<dt>', $done ? 'Total' : 'Total so far', '</dt><dd>', h(wl_currency() . $found['total']), '</dd>';
    }
    if ($found['notes'] !== '') {
        echo '<dt>Notes</dt><dd>', h($found['notes']), '</dd>';
    }
    echo '</dl></div>';
}
echo '<form class="card" method="get" action="index.php">',
     '<label for="ticket">Ticket number (on your booking slip)</label>',
     '<input id="ticket" name="ticket" maxlength="12" value="', h($no), '" autofocus>',
     '<label for="tel">Last 4 digits of your phone number</label>',
     '<input id="tel" name="tel" maxlength="4" inputmode="numeric" pattern="\d{4}" value="',
     h($tel), '">', '<br><button type="submit">Check status</button></form>';
wl_page_end();
