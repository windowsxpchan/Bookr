# Bookr WebLink pages

Two PHP pages for the shop's website, written for Bookr:

- `index.php`: **repair status**. The customer types the ticket number from
  their booking slip and the last 4 digits of their phone number, and sees
  the status, device (manufacturer and model), fault, booking date, estimated cost, total and notes.
- `stock.php`: **stock list**, with search and categories. Only items ticked
  "Listed on the WebLink stock pages" in Bookr appear.

## Setting up

1. Upload `weblink.php`, `index.php` and `stock.php` to a folder on your web
   host (any PHP 7.0 or later).
2. Open `weblink.php` and set `$WEBLINK_SHOP` to the shop's name.
3. In Bookr, choose **Setup > Export WebLink files** (or run
   `bookr-cli weblink export FOLDER`) and upload the four files it writes
   (`upload.dat`, `sname.dat`, `webstock.dat`, `currency.dat`) to the same
   folder. Do this whenever you want the website brought up to date.

To keep the `.dat` files somewhere else, set `$WEBLINK_DATA` in
`weblink.php`. Keeping them outside the web root stops anyone downloading
them directly; otherwise block `*.dat` in the web server's settings.

A ticket only shows when both the ticket number and the phone digits match,
and customers without a phone number can't be looked up.

## Automatic upload

Bookr can upload the four files itself after every change: **Setup > WebLink
upload (FTP)** in Bookr.exe, or
`bookr-cli settings set ftp_host ...` plus `bookr-cli weblink password`. Point the
folder at the one holding these PHP pages. Each file is sent under a temporary
name and then renamed, so the pages never read a half-sent file.
