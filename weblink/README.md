# Bookr WebLink pages

Two PHP pages for the shop's website, written for Bookr:

- `index.php`: **repair status**. The customer types the ticket number from
  their booking slip and the last 4 digits of their phone number, and sees
  the status, device (manufacturer and model), fault, booking date, estimated cost, total and notes.
- `stock.php`: **stock list**, with search and categories. Only items ticked
  "Listed on the WebLink stock pages" in Bookr appear.

## Setting up

1. Upload `weblink.php`, `index.php`, `stock.php` and `.htaccess` to a folder
   on your web host (any PHP 7.0 or later). If the folder already has a
   `.htaccess` of its own, add the lines from this one to it instead.
2. Open `weblink.php` and set `$WEBLINK_SHOP` to the shop's name.
3. In Bookr, choose **Setup > Export WebLink files** (or run
   `bookr-cli weblink export FOLDER`) and upload the four files it writes
   (`upload.dat.php`, `sname.dat.php`, `webstock.dat.php` and
   `currency.dat.php`, or the same names ending in `.dat`) to the same folder. Do this whenever you want the website brought up to date.

## Keeping the customers' details private

The files hold customers' names, phone digits and repairs. Tick **Protect the
customers' details from being downloaded** in **Setup > WebLink upload (FTP)**:
the files then end in `.dat.php` and send nothing when opened directly. When
updating an older website, upload these pages first, then tick it, press
**Upload now**, and check that no plain `.dat` files are left in the folder.

`.htaccess` blocks plain `.dat` files on Apache servers. Others, such as nginx,
ignore it, so use the protection there. The files can also go somewhere else,
outside the web root: set `$WEBLINK_DATA` in `weblink.php`.

After 20 wrong tries in an hour from one address, or 30 for one ticket, the
status page refuses more. If your site is behind a proxy, all visitors may
share one address; raise `WL_GUESS_VISITOR` in `weblink.php` then.

A ticket only shows when both the ticket number and the phone digits match,
and customers without a phone number can't be looked up.

## Automatic upload

Bookr can upload the four files itself after every change: **Setup > WebLink
upload (FTP)** in Bookr.exe, or
`bookr-cli settings set ftp_host ...` plus `bookr-cli weblink password`. Point the
folder at the one holding these PHP pages. Each file is sent under a temporary
name and then renamed, so the pages never read a half-sent file.
