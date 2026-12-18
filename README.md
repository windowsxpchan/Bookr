# Bookr

Bookr is a work ticket tracker for repair shops, written in modern portable
C (C17, no third-party dependencies).

**Status: version 0.19.** Work tickets, quotations, customers, stock, stock orders
to suppliers, the work scheduler, the employee time clock, counter sales,
lay-bys, accounts, invoices and statements, service contracts, reports,
booking slips on an 80 mm receipt printer, a setup password, backup and
restore, customer notifications by email, WhatsApp or text, import from the
old WorkTracer, WebLink pages for the shop website that Bookr can keep up
to date by FTP, and a network ticket view, with an Android app, so technicians on other PCs and phones can
work on tickets in a web browser.

Two programs share the same `wtcore` library and data folder:

- `Bookr.exe`: the Windows program (dark or light, Windows 7 and later)
- `bookr-cli.exe`: the command line

## Download

Ready-built copies are on the
[releases page](https://github.com/windowsxpchan/Bookr/releases): a 64-bit
and a 32-bit zip (each with both programs, the HTML manual and the PDF
manual), a zip of the WebLink PHP pages for the website, and `Bookr-android.apk`,
the Android app for technicians' phones. Unzip anywhere and run `Bookr.exe`;
nothing is installed. After that, Bookr keeps itself up to date: each time it opens it
checks GitHub for a newer release, downloads and checks it, and installs it
(see **Updates** below).

## Manual

The user manual is in `docs/manual` (open `index.html` in any browser,
Internet Explorer 8 and later included), and
**Help > Bookr manual** (F1) opens it from the program. `docs/Bookr-manual.pdf` is the
same manual as an A4 PDF for printing (a booklet printer can fold it into a
booklet); its sources and build scripts are in `docs/manual-src`. To ship it, copy the
`docs/manual` folder next to `Bookr.exe` as `manual`. The program icon is
`res/bookr.ico`.

Bookr was called WorkTracer before version 0.15. Data folders from earlier
versions open unchanged, and each PC's saved settings (data folder, dark
mode, email password) are copied across from the old WorkTracer registry
entry the first time Bookr runs.

## Build

With CMake (any C17 compiler: MSVC, clang, gcc):

```
cmake -S . -B build
cmake --build build
ctest --test-dir build
```

Without CMake, for example with `zig cc` (the `win7` target keeps the programs
running on Windows 7; use `x86-windows.win7-gnu` for a 32-bit build):

```
T="-target x86_64-windows.win7-gnu"
L="-lwinspool -lbcrypt -lws2_32 -lsecur32 -lcrypt32 -ladvapi32 -lwininet"
zig cc $T -std=c17 -O2 -Isrc/core src/core/*.c src/cli/*.c src/cli/bookr-cli.rc -lshell32 $L -o build/bookr-cli.exe
zig cc $T -std=c17 -O2 -Isrc/core src/core/*.c tests/test_main.c $L -o build/wt_tests.exe
zig cc $T -std=c17 -O2 -Isrc/core -Isrc/gui -DUNICODE -D_UNICODE -municode src/core/*.c src/gui/*.c src/gui/bookr.rc -lcomctl32 -lshell32 -lole32 -luser32 -lgdi32 -lcomdlg32 -luxtheme $L -Wl,--subsystem,windows -o build/Bookr.exe
```

**Windows versions.** The programs run on Windows 7 SP1, 8, 8.1, 10 and 11,
32- or 64-bit. Built with `zig cc` (or any compiler using the Universal C
Runtime) they need that runtime, which Windows 8 and later have built in;
Windows 7 gets it from Windows Update (KB2999226) or any Visual C++ 2015 or
later redistributable. Built with MSVC and `/MT` they need nothing extra.
Features of newer Windows (per-monitor scaling, Windows' own dark controls)
are used when present and left out when not; nothing else changes.

## Windows program

Run `Bookr.exe`. It opens on a **home screen** of large
buttons for the everyday jobs, with a **toolbar** of icon buttons under the
menu and the shop name (Setup > Settings) written across the background:

![Home screen](docs/manual/img/home.png)

| Button | Does |
|---|---|
| NEW TICKET | Choose or add the customer, then fill in the ticket |
| EDIT TICKET | The ticket list with the search box ready: type the number, press Enter |
| SELL STOCK | Counter sale |
| NEW CUSTOMER / NEW STOCK ITEM | Open the blank form |
| OPEN TICKETS | Every ticket, coloured by state, with a filter: all, completed or pending |
| CUSTOMERS | Find, edit, add or remove customers |
| STOCK | Find, modify, receive, add or remove stock items (filter: low stock only) |
| QUOTATIONS | Open, expired, declined or converted quotations |

The toolbar has the same jobs plus new quotation, stock orders, the scheduler, the
time clock, account payment, invoice, service contracts, reports and settings. Its icons come from the Windows icon
font on Windows 10 and 11; on Windows 7 and 8, which don't have it, Bookr draws
the icons itself. Every list window has a search box: type a number, part
of a name, an email, or the last 4 digits of a phone number. Double-click a
row or press Enter to open it. Click a column heading to sort.

**Customers** have a name, a contact number and an email; nothing else is
asked for. (Account holders, who get invoices and statements, still have an
address.) Customer records from earlier stages keep any address they had,
and a customer with only a mobile number shows it as the contact number.

**Ticket colours** (the ticket list window):

![Ticket list](docs/manual/img/ticket-list.png)

| Colour | State |
|---|---|
| Blue | Pending: work still to do |
| Green | Completed: tick **Work complete** on the ticket when the job is done (the status changes to "Work complete"); waiting to be collected and paid |
| White | Closed: collected and paid (or posted to an account) |

| Key | Does |
|---|---|
| F2 | New work ticket (choose or add the customer first) |
| F3 | Edit ticket: the ticket list, ready to search |
| Ctrl+T | Ticket list |
| F4 / F5 | Add a stock item / stock list |
| F6 | Sell stock over the counter |
| F7 | Accept an account payment |
| F8 | Print an invoice |
| F9 | New quotation |
| Ctrl+Q | Quotations |
| F11 | Scheduler (in it, F10 / F12: previous / next day) |
| Ctrl+L | Employee time clock |
| Ctrl+N | Notify a customer |
| (toolbar) Log on | Log on to the setup commands, or log off |
| Ctrl+O / Ctrl+Shift+O | Stock orders / new stock order |
| Ctrl+J | Service contracts |
| F12 | Reports |
| Ctrl+K | Customers |
| Ctrl+R | Reload from disk |
| Ctrl+U | Export the WebLink files to `weblink\` in the data folder (Setup > WebLink upload (FTP) sends them to the website) |

### Dark mode

The program starts in a dark theme: windows, menus, lists, dialogs and message
boxes. **Setup > Dark mode** switches between dark and light, and the choice
is remembered on that computer. When Windows uses a high-contrast theme, the
program follows it instead. On Windows 10 (version 1809 and later) and 11 the
controls use Windows' own dark style; on Windows 7 and 8 the program draws
them dark itself. Toolbar icons come from the Windows icon font where
there is one, and on Windows 7 and 8 the program draws them itself. Printed pages (invoices, quotations, orders) stay black on
white.

![Dark mode: the stock list](docs/manual/img/stock.png)

### Stock orders

The **Orders** menu (and the **Orders** toolbar button) orders stock from
suppliers and books the delivery into stock.

- **Suppliers**: name, contact, address, phone and email, numbered
  automatically. A supplier with orders on file can't be removed.
- **New stock order** (Ctrl+Shift+O): choose the supplier (or add one), then **Add
  item** for each stock item. The quantity offered is the item's **order
  qty** (on the stock form), the cost its cost price, and the supplier's code
  the one used on the last order to that supplier. **Change** and **Remove
  item** edit a line. An order closed without any items isn't kept.
- **Print order** saves a page in `orders\` in the data folder for the
  supplier: their codes, quantities, costs and the total.
- **Receive** books in what arrived on a line (part deliveries too), at the
  price actually paid; **Receive all** books in everything still to come.
  Both add to the stock count and set the item's cost price, and can keep its
  sales price, set a new one, or set cost plus a markup %. A line or order
  that has had stock received can't be removed: it stays as the record.
- **Stock orders** (Ctrl+O) lists outstanding orders (or all), searchable by
  order number, supplier or item.

From the command line: `bookr-cli supplier ...` and `bookr-cli order
new|list|show|add|set|receive|receive-all|print ...` (see `bookr-cli help`).

### Scheduler

![The scheduler](docs/manual/img/scheduler.png)

**Scheduler > Open scheduler** (F11, or the toolbar's Scheduler button) shows
one day: a row for each employee, across the working day in 15-minute,
30-minute or 1-hour slots. **Previous day** / **Next day** (F10 / F12, or the
arrow keys), **Today**, or pick a date.

- **Click a free time** to book work: the employee, date and time come from
  where you clicked (an hour by default). Choose the ticket (open tickets,
  newest first) or **New ticket...** to book one in there and then, or leave
  it as "(no ticket)" for other work such as a stock take. Tick **Add the time
  to the ticket as labour** to put it on the ticket at the standard labour
  rate in the employee's name.
- **Click booked work** to change its time, employee, date or notes, open its
  ticket, add its time as labour, or remove it.
- **Click a name** for that employee's week; double-click a day to go to it.
- **Colours**: blue is free; red, work on a ticket still
  in progress; green, completed; grey, closed; yellow, work not on a ticket.
  Days off, holidays and breaks are shaded grey and labelled. ▶ at the end
  of a block means more work is booked on that ticket on a later day.
- Work can't be booked over another booking, a break, a holiday or an
  employee's day off: the program says which.
- **Print worksheet**: an employee's day as a page to print (saved in
  `worksheets\`), with each ticket's customer, equipment and work; tick
  **details** to add the work required and notes.

Set up under the **Scheduler** menu (or the buttons in the scheduler):

- **Employees**: name, commission %, and their regular days off. Also the
  scheduler's day: opening and closing time, and the slot size.
- **Holidays and breaks**: holidays for one employee or the whole shop (shop
  closed), and breaks every day (a lunch hour) or on one date, for one
  employee or everyone.

An employee with booked work can't be removed until the work is moved or
removed, and one with time clock entries can't be removed at all.

### Time clock

![The time clock](docs/manual/img/timeclock.png)

**Tickets > Employee time clock** (Ctrl+L, or the toolbar's Time clock
button) records how long each employee spends on each job.

- **Clock on**: choose the employee and the ticket (or **New ticket...**),
  then type the type of labour, such as Diagnosis, and the rate per hour (the
  standard labour rate unless you change it). An employee is clocked on to one
  job at a time; the window shows what they are on and for how long so far.
- **Clock off**: choose the employee and press **Clock off**. The program
  then offers to put the time on the ticket as hourly labour, in the
  employee's name, at that rate. A service contract's labour discount is
  applied as usual.
- **Time clock entries** lists who is clocked on now, today's entries, this
  week's, or all. **Change** corrects an entry (a forgotten clock-off, the
  wrong ticket); **Add to ticket** puts an entry's time on its ticket later;
  **Remove** deletes an entry. Once an entry's time is on the ticket, the
  entry can't be changed: change the labour line on the ticket instead.
- An employee with time clock entries can't be removed, so the time clock
  reports keep their names.

Three reports, in the Employees group: **Employees clocked on**, **Time
clock for an employee** (one, or everyone) and **Time clock for a ticket**.

### Setup password

One **setup password** locks the setup commands. Set it
in **Setup > Passwords**; until it is set nothing is locked.

- **When Bookr starts** it asks for the setup password. **Continue**
  skips it: tickets, customers, selling stock and the rest of the everyday
  work stay open to everyone.
- **The Setup menu** (Settings, Passwords) and **File > Open data folder**
  always need it.
- **Also tick any of these** in Setup > Passwords to lock them too: reports;
  accounts (payments, invoices, statements, account holders); stock (adding,
  changing, receiving); stock orders and suppliers; service contracts;
  employees, holidays and breaks; changing or removing time clock entries;
  removing customers and deleting tickets.
- Opening a locked part asks for the password once. After that you stay
  logged on until you log off with the toolbar's **Log on** button (or
  **File > Log on / log off setup**). The status bar says "Setup: logged on"
  while you are.
- On the command line, `password set`, `password clear`, `password protect`
  and `settings set` ask for it too.

The password is never stored, only a salted hash (PBKDF2-HMAC-SHA-256,
100,000 rounds) in `security.tsv`. It keeps staff out of parts of the
program; it doesn't protect the data files themselves, which anyone who can
open the data folder can read or delete. If you forget it, delete
`security.tsv` from the data folder: that removes the password and the
locks.

### Backup and restore

- **File > Back up data** copies every data file into a new folder named
  "Bookr backup" plus the date and time, inside the folder you choose.
  A flash drive is best. Each backup is kept until you delete it, so a newer
  one never overwrites an older one.
- Tick **Offer a backup each time Bookr closes** there to be asked on
  exit: Yes backs up first, No closes without one, Cancel keeps Bookr
  open.
- **File > Restore backup** (needs the setup password, if one is set): pick
  a "Bookr backup" folder. Bookr checks that it reads cleanly and
  shows what's in it before asking you to confirm. The current data is saved
  first to the data folder's `backups` folder as "Before restore" plus the
  date, so a restore can be undone by restoring that folder.
- Both lock the data folder while they work, so other computers sharing it
  wait a moment.
- Only the data files (`*.tsv`) are copied. Printed invoices, statements and
  reports are not: they can be printed again from the data.
- Command line: `bookr-cli backup make [FOLDER]`, `backup check FOLDER`
  and `backup restore FOLDER`.

### Customer notifications

Tell a customer their repair is ready, or send an update, from **Tickets >
Notify a customer** (Ctrl+N: the ticket list, starting with completed
tickets) or the **Notify** button on a ticket.

- The message is built from a template, and you can edit it before sending.
  There are two templates: **Ready to collect** (with the amount to pay) and
  **Repair update** (with the ticket's status).
- **Send email** sends it straight away through the shop's own email
  account. **WhatsApp** opens WhatsApp on the customer's number with the
  message filled in. **Copy for a text** puts it on the clipboard to send
  from the shop phone. **I phoned them** just records the call.
- Each notice is logged against the ticket, and the window shows when the
  customer was last told and how.

**Setup > Email and notifications** (needs the setup password, if one is
set) holds the email account and the messages:

- **The account:** server, port, security (STARTTLS on port 587, or TLS on
  port 465), user name, password and the shop's email address. Gmail and
  Microsoft 365 need an app password, not the normal one. **Send test** tries
  the account before you save it.
- **The password isn't kept in the shared data folder.** Each PC keeps its
  own copy, encrypted for its Windows user (Windows DPAPI). Enter it once on
  every PC that sends email.
- **The messages:** subject, the two templates, and the WhatsApp country
  code (44 for the UK: 07700 900123 becomes 447700900123). Templates can use
  {name} {ticket} {item} {status} {balance} {shop} {shop_phone}.
- Email is encrypted with TLS 1.2 using Windows' own TLS, so there's nothing
  extra to install. On Windows 7 this needs Service Pack 1 with updates.

Command line: `bookr-cli notify TICKET [--kind ready|update] [--by
email|whatsapp|text|phoned]`, `email password` and `email test ADDRESS`.
The account is set with `settings set smtp_host ...` (see `bookr-cli help`).

### Lay-bys

A lay-by keeps an item for a customer while they pay for it in instalments.
**Stock > Lay-bys > New lay-by** asks for the customer, then the item: pick a
stock item (it comes out of stock now, set aside for them) or type one that
isn't in stock. Set the price, adding any lay-by charge, and the first
payment. A statement page can print straight away.

**Stock > Lay-bys > Lay-bys** lists the open ones (or all). Open one to see
its payments and:

- **Take payment**: up to what is still to pay.
- **Cancel payment**: kept in the list, marked cancelled, and owed again.
- **Release item**: only once it's paid in full. After that its payments
  stand and nothing more can change.
- **Cancel lay-by**: only once every payment has been refunded and
  cancelled. A stock item goes back into stock.
- **Print statement**: the item, the payments and what is still owed.

A customer with lay-bys can't be removed. Command line: `bookr-cli layby
new / list / show / pay / cancel-payment / release / cancel / print`.

### Importing from the old WorkTracer

**File > Import old WorkTracer data** brings in customers and tickets from
the old program's data folder: choose its `customers.dat`, `ticket.dat`, or
both. **Importing replaces what is here:** every customer and ticket is
deleted first (with their quotations, contracts, lay-bys and account
payments), then the old ones are added; stock, suppliers, employees and
settings stay. Bookr asks before it starts. (Command line: `bookr-cli import
old --customers customers.dat --tickets ticket.dat --yes`.)

- Customer and ticket numbers are kept, so new tickets carry on after the
  old ones.
- Each customer's name and phone number come across; where the old program
  held two numbers joined with "/", the second goes into the mobile field.
- Each ticket keeps its booked-in date and time, collect-by and closed dates,
  the fault, make and model, the notes and any deposit. Its old total becomes
  the ticket's **Estimated cost**, with no charges added. Closed tickets come
  across closed and collected, paid by "Imported".
- A ticket whose customer isn't in `customers.dat` gets a customer made from
  the name on the ticket.
- A copy of the data as it was is kept first in the data folder's
  `backups` folder, as "Before import" and the date.
- A customer or ticket number that appears more than once keeps its first
  record; the repeats are left out, as are records that can't be read, and
  the message says how many. If a file can't be opened or isn't an old
  WorkTracer file at all, nothing changes.
- The old files' layout isn't documented; it was worked out from sample
  files. The flag in the first column of each ticket isn't used yet.

### Resetting the database

**File > Reset database** deletes all tickets, or all customers (and so all
tickets too). Both need the setup password, if one is set, and ask again
before deleting.

- **Tickets:** every ticket, with its account payments, notification log,
  time clock entries and scheduled work. Customers stay.
- **Customers:** every customer and every ticket, plus their quotations,
  service contracts and lay-bys. An item set aside on an open lay-by goes
  back into stock.
- Stock, account holders, suppliers, stock orders, employees and settings
  always stay. Ticket and customer numbers carry on from where they were.
- A copy of the data is kept first in the data folder's `backups` folder,
  as "Before reset" and the date. To undo, restore that folder with **File >
  Restore backup**. (Command line: `bookr-cli reset tickets --yes` or
  `bookr-cli reset customers --yes`.)

### Service contracts

A service contract is an agreement with a customer for a period, usually a
year: they pay a fee, at once or in payments, and their repairs during the
period are discounted, by one percentage on labour and another on parts.

- **Contracts > New service contract** asks for the customer, then the
  description, the dates (a year from today by default), the fee and the two
  discounts. **Contracts > Service contracts** (Ctrl+J, or the toolbar's
  Contracts button) lists them: current ones, those with money owing, or all.
- **Discounts are automatic.** Every labour or parts line added to the
  customer's tickets booked in while the contract runs gets its discount.
  The ticket window's title names the contract, e.g. *Work ticket 00000012 -
  service contract C0000003: 20.00% off labour, 10.00% off parts*. A
  discount typed on a line by hand is kept.
- **Payments**: **Take payment** in the contract (or in the list) takes all
  or part of what is still to pay; **Cancel payment** keeps it listed, marked
  cancelled, and the amount is owed again.
- **Print contract** makes a page with the terms, discounts, fee, payments,
  the contract text from **Setup > Settings** and a signature line (saved
  in `contracts\`).
- **Cancel contract** ends it from today: repairs booked in from today on get
  no discount, nothing more is owed, and it can't be changed again. A
  contract can be removed only while nothing has been paid on it; a customer
  with contracts can't be removed.
- A contract's **cost** (in the contract and the summary report) is the
  discount the customer has had through it.

### Reports

![Reports](docs/manual/img/reports.png)

**Reports > Reports** (F12, or the toolbar's Reports button). Choose a
report on the left, then its period (this month by default; today, this
week, last month, this year, last year, all dates, or your own dates) and
any options on the right. **View and print** opens it in the web browser,
ready to print (saved in `reports\`); **Spreadsheet (.csv)** opens it in
your spreadsheet program. Tick **Also save each report as a spreadsheet**
in **Setup > Settings** to get the `.csv` every time.

| Group | Reports |
|---|---|
| Accounts | Receipts (every receipt, or totals by payment method), revenue by date closed, tickets requiring account payment, deposits held, revenue from employees (commission) |
| Contracts | Service contract payments, service contracts summary |
| Customers | Customer list, most active customers, one customer's ticket summary |
| Employees | Employee utilization: hours booked in the scheduler against hours available; employees clocked on; time clock for an employee or a ticket |
| Orders | Stock orders, stock received, suppliers |
| Quotations | Quotations, and how many went ahead |
| Stock | Stock list with its value at cost (or only items at their reorder level) |
| Tickets | Open tickets (all, complete or incomplete), work incomplete by due date, tickets requiring collection, sales summary (all, point of sale or tickets), days to complete, labour by employee, summary of charges, manufacturers and models serviced, equipment history by serial number |

The reports are built from the data as it is when you press the button, so
work saved on other computers is included. There is no user logon report, because Bookr has no user accounts.

### Quotations

A quotation prices a job before the customer agrees to it. **New quote**
(F9) asks for the customer, then the description, equipment and work, and a
**valid until** date (`quote_days` in the settings, 30 by default). Once it's
created, add lines exactly as on a ticket: labour, stock, parts and
percentages. Quoted stock stays in stock.

- **Print quotation** saves a page in `quotes\` in the data folder and opens
  it in the browser to print or email.
- **Customer declined** marks it declined; past its date it shows as
  expired.
- **Save and convert to ticket** (or **Convert to ticket** in the list) makes
  a work ticket with the same details and lines, takes the quoted stock out of
  inventory, prints the booking slip if a receipt printer is set up, and opens
  the ticket. A converted quotation is kept, read-only, with the ticket number.

From the command line: `bookr-cli quote new|list|show|print|convert ...`
(see `bookr-cli help`).

New tickets start with the status "In progress". A ticket made by mistake can be
deleted from the ticket list (**Delete**), or with `bookr-cli ticket delete N
--yes`; its stock goes back into stock, and a ticket with an uncancelled
account payment is refused. A ticket window stays open after
**Save**, and **Print slip** saves any changes first, so the slip matches the
screen. Ticking **Work complete** sets the status to "Work complete". The
main window opens maximised, and the toolbar's **Log on** button reads
**Log off** while you are logged on. The **Password** box next to
the serial number holds the customer's password or PIN for the device; it
prints on the booking slip (`--passcode` on the command line). The slip also
shows the time the ticket was booked in. The currency symbol is £ unless
changed in Settings.

A ticket's **Estimated cost** (next to the deposit) is what the customer was
told the job will probably cost, before any charges are added. It prints on
the booking slip, and on the command line is
`--estimate AMOUNT` on `ticket new` and `ticket edit`.

In a ticket, charges (labour, stock, parts, percentages) are saved as soon as
you add or remove them. Stock drawn from inventory goes back when its line is
removed. **Close ticket** takes the payment and marks the job collected.
Closed tickets are read-only until reopened.

**Accounts.** Closing a ticket with the payment method **Post to account**
puts its balance on an account instead of taking the money: the customer's
own account, or an **account holder**'s (a third party who pays, such as a
manufacturer paying for warranty work; set them up under **Accounts >
Account holders**). The **Accounts** menu then has:

- **Accept payment** (F7): choose the account, tick the tickets being paid,
  and change a ticket's amount for a part payment.
- **Cancel payment**: a payment taken by mistake goes back on the account.
  A ticket with payments taken can't be reopened until they are cancelled.
- **Print invoice** (F8): for one ticket, or several in one combined invoice.
- **Account statement**: for a month (last month by default): balance
  brought forward, tickets posted, payments received and the balance owed.

Invoices and statements are saved as web pages in `invoices` and
`statements` in the data folder and open in your browser to print, or to
attach to an email. The shop address, phone, email and tax number at the top
come from **Setup > Settings**.

**Booking slips (receipt printer).** When a ticket is booked in, the
program can print a slip on a 58 or 80 mm thermal receipt printer: shop name
and address, the ticket number large and as a barcode, booked-in date and
time, collect-on date, the customer, equipment, serial number, device
password, fault, work required, estimated cost, deposit and charges, and
your terms. Set it up in
**Setup > Settings**, under **Receipt printer**:

- **Printer**: any printer installed in Windows. Install the printer's own
  Windows driver first (or the "Generic / Text Only" driver).
- **Paper**: 80 mm fits 48 characters a line on most printers; choose 42 if
  the test slip's line of numbers wraps. 58 mm fits 32.
- **Copies**: 2 prints a "CUSTOMER COPY" and a "SHOP COPY".
- **Print a slip when a new ticket is saved**, and **Cut the paper** if the
  printer has an auto cutter.
- **Footer**: terms and conditions printed on every slip.
- **QR code**: tick **Print a QR code customers scan to track their repair**
  and type the WebLink status page address (setting `weblink_url`, e.g.
  `https://www.myshop.co.uk/repairs/`). The code opens
  `<address>?ticket=<number>&tel=<last 4 digits>`, so the customer's repair
  shows straight away. Sales, and customers with no phone number, get no QR
  code.
- **Print test slip** checks the set-up before you save it.

On a new ticket, **Create and print** saves it and prints the slip in one
step (Save creates it without a slip unless automatic printing is on). Once
it exists the same button is **Print slip**, which prints it again at any
time.

Slips are sent as ESC/POS commands, which almost every thermal receipt printer
understands (Epson TM series, Star, Xprinter, Rongta, Munbyn and others);
text is sent in code page 437, so £ and most accented letters print, and the
euro sign prints as "EUR". A slip that can't be printed only shows a
message: the ticket is saved either way.

**Data folder.** The program uses, in order:
1. a folder given on the command line (`Bookr.exe "D:\Shop data"`), for that run only;
2. the folder last chosen with **File > Open data folder**;
3. `data\` next to the program.

**Several computers.** Put the data folder on a shared network folder and
point every computer at it. Each change is one short transaction: lock the
folder, re-read, apply, save, unlock. Nothing stays locked while a window or
message is open, so one computer never holds up another. The lock is an open
file that Windows releases by itself, so a crash or power cut never leaves the
folder locked. Changes made on other computers appear when you switch back
to the program, or with Ctrl+R.

## Quick tour

```
bookr-cli init
bookr-cli settings set tax_rate 20
bookr-cli settings set labour_rate 40

bookr-cli ticket new --name "Ada Lovelace" --phone "01234 567890" \
    --desc "Laptop won't boot" --make Lenovo --serial SN123 \
    --collect 2026-12-14 --collect-time 16:00 --deposit 20
bookr-cli ticket labour 1 1h30 --employee Sam
bookr-cli ticket percent 1 5 --desc "Shop supplies" --no-tax
bookr-cli ticket status 1 "Waiting for parts"
bookr-cli ticket show 1
bookr-cli ticket close 1 --method Card
bookr-cli weblink export
```

Stock and sales:

```
bookr-cli settings set markup 40              # price = cost + 40% when no price given
bookr-cli stock add --desc "Cooling fan" --category Parts --cost 10 --qty 4 --reorder 2
bookr-cli stock add --number 5012345678900 --desc "Thermal paste" --cost 3 --price 6.50
bookr-cli stock add --desc "USB cable" --unit metre --qty 50   # flexible price

bookr-cli ticket stock 1 fan 2 --discount 10     # from inventory, by number or search
bookr-cli ticket stock 1 cable 3 --price 1.20    # flexible-price item
bookr-cli ticket part 1 1 45 --desc "Screen (special order)"   # non-inventory
bookr-cli ticket uncharge 1 2                    # inventory lines go back to stock

bookr-cli sell paste 2 cable 5@1.20 --method Cash          # walk-in customer
bookr-cli sell fan 1 --customer 1 --method "Post to account"
bookr-cli stock receive fan 10 --cost 9.50
bookr-cli stock low
```

Accounts:

```
bookr-cli holder add --name "Samsung UK Warranty" --contact "Claims dept"
bookr-cli ticket close 2 --method "Post to account"              # the customer's account
bookr-cli ticket close 3 --method "Post to account" --holder 1   # an account holder's
bookr-cli account list                       # who owes what
bookr-cli account show --customer 1          # tickets due and payments
bookr-cli account pay 2 --method Cash --amount 50   # part payment (default: all of it)
bookr-cli account cancel 1                   # payment number 1
bookr-cli invoice 2 5                        # combined invoice, in DATA/invoices/
bookr-cli statement --holder 1 --month 2026-11
bookr-cli ticket complete 4                  # work done (green); "ticket pending 4" undoes
bookr-cli settings set receipt_printer "EPSON TM-T20III Receipt"   # as named in Windows
bookr-cli printer test                       # test slip
bookr-cli ticket print 4                     # booking slip; --text shows it on screen,
                                              # --out FILE saves the printer commands
```

Stock orders:

```
bookr-cli supplier add --name "Parts Direct Ltd" --phone "01324 555000"
bookr-cli stock edit fan --order-qty 10        # the usual quantity to order
bookr-cli order new --supplier 1               # P0000001
bookr-cli order add 1 fan                      # 10 at cost; or QTY, --cost, --code
bookr-cli order print 1                        # DATA/orders/order-P0000001.html
bookr-cli order receive 1 1 4 --markup 40      # 4 of line 1 arrived; price = cost + 40%
bookr-cli order receive-all 1                  # the rest, keeping prices
```

The scheduler:

```
bookr-cli employee add --name Sam --commission 10 --off Sun
bookr-cli break add --start 13:00 --end 14:00 --desc Lunch   # every day, everyone
bookr-cli holiday add --from 2026-12-24 --to 2026-12-26 --note Christmas   # shop closed
bookr-cli holiday add --from 2026-12-15 --employee Sam --note Dentist
bookr-cli schedule add --employee Sam --date 2026-12-14 --start 10:00 --end 12:00 \
    --ticket 4 --notes "Strip down" --labour      # --labour: also add the time to the ticket
bookr-cli schedule --date 2026-12-14            # the day; "schedule week" for the week
bookr-cli schedule move 1 --start 09:30 --end 11:30
bookr-cli schedule worksheet --employee Sam --date 2026-12-14 --details
bookr-cli settings set slot_minutes 15          # also day_start, day_end
```

The time clock:

```
bookr-cli clock on --employee Sam --ticket 4 --desc Diagnosis   # now; --rate R, --start HH:MM
bookr-cli clock                                 # who is clocked on
bookr-cli clock off --employee Sam --labour     # --labour: put the time on the ticket
bookr-cli clock list --employee Sam --from 2026-12-01
bookr-cli clock edit 2 --end 17:30              # a forgotten clock-off; --to DATE for another day
bookr-cli clock labour 2                        # add an entry's time to its ticket later
bookr-cli report clock-ticket --search 4        # also clocked-on, clock-employee [--employee E]
```

Service contracts and reports:

```
bookr-cli contract new --customer 1 --desc "Annual care plan" --fee 120 \
    --labour-discount 20 --parts-discount 10      # a year from today by default
bookr-cli contract pay 1 --amount 50 --method Card
bookr-cli contract show 1                       # payments, and the discount given so far
bookr-cli contract print 1                      # DATA/contracts/contract-C0000001.html
bookr-cli contract cancel 1                     # from today; --date DATE for another day
bookr-cli report list                           # every report, with its options
bookr-cli report receipts --from 2026-12-01 --to 2026-12-31 --option 2   # by payment method
bookr-cli report customer-tickets --customer 1 --out ada.html
bookr-cli report sales --csv sales.csv          # for a spreadsheet
bookr-cli settings set report_csv yes           # the program also saves a .csv each time
```

Run `bookr-cli help` for every command. The data folder is `./data`, or
`$BOOKR_DATA`, or `-d FOLDER`.

## Behaviour notes

- Ticket numbers are 8 characters. Typing `178` finds `00000178`. You can
  also use your own 8-character alphanumeric numbers (e.g. `M0000001`).
- Customer lookup works by number, part of the name, part of the email or an
  address line (3+ characters), or the last 4 digits of the phone or mobile.
- Ticket lookup works by number, the start of the description or
  manufacturer, or the customer's name.
- Charges can be hourly labour, standard (flat) labour, stock with a per-line
  discount, or a percentage charge on labour only or on labour + stock. Each
  charge can be taxable or not.
- You can't remove a customer while they have open tickets or quotations or
  owe money on account, or an account holder while they owe money.
- A ticket's cost goes on the account only when the ticket is closed. Part
  payments are allowed; a payment can't be more than what is due.
- Stock items have their own number (auto or your own, e.g. a UPC code, up
  to 14 characters), a unit, a category, cost and sales price, and a taxable
  flag. A blank sales price means the price is set at the time of sale. With
  a standard markup set (`settings set markup 40`), an item with a cost but
  no price is priced from its cost.
- Stock used on repairs can be charged at cost (`settings set
  repairs_at_cost yes`). Counter sales always use the sales price.
- Sales go to a walk-in customer, an existing one, or a new one. They're
  numbered like tickets, or separately as M0000001...
  (`settings set sale_numbering separate`).
- Stock can be oversold (the count goes negative, with a warning), as
  happens in a real shop. `stock low` lists everything at or below its
  reorder level.
- Labels for "Serial number", "Collect on" and "Collected on" can be renamed.
- Numbering on a network: numbers are reserved when a ticket starts
  (`counter.tsv`, locked). Saving takes a folder lock (`data.lock`), so
  workstations sharing the folder don't overwrite each other.

## Updates

At start Bookr asks the GitHub API for the latest release in the background.
If it is newer, Bookr downloads `Bookr-windows-x64.exe` or
`Bookr-windows-x86.exe` (and `bookr-cli-windows-...exe` when `bookr-cli.exe`
sits beside it), checks the size and SHA-256 that GitHub lists for the file
and that it is a Windows program for the right processor, then renames the
running `Bookr.exe` to `Bookr.exe.old` and puts the new file in its place.
Bookr offers to restart; otherwise the new version runs from the next start,
which also deletes the `.old` files. **Help > Check for updates now** checks on
demand, and **Help > Install updates automatically** turns it off for that PC
(`HKCU\Software\Bookr\AutoUpdate`). The program folder must be writable, so
not `Program Files`. Only the programs are replaced; the manual updates with a
release zip.

GitHub only accepts TLS 1.2 or newer. Bookr asks Windows for it, but Windows 7
also needs Windows Update KB3140245 and **Use TLS 1.2** ticked in Internet
Options > Advanced; otherwise the update check says it couldn't make a secure
connection.

Every release must carry those four plain `.exe` files as assets, or older
copies can't update to it.

## Network ticket view

Technicians on other PCs can use the tickets in a web browser while Bookr runs on the
main PC. Turn it on in **Setup > Network ticket view**: tick it, choose the port
(8080) and a password, and Bookr shows the address to open on the other PCs, such as
`http://192.168.1.20:8080/`. From there they can see open, pending and completed
tickets, open a ticket, add, edit and delete notes (new ones stamped with their name), change the status,
mark work complete, edit the ticket's details (device, password, fault, estimate,
collection date) and the customer's name, number and email, add or remove charges (parts, stock items, labour) and notify the customer by email, WhatsApp, a text or a call.

Changes are saved to the data folder like any change in Bookr and upload the WebLink
files when automatic upload is on. The pages, and Bookr's own window and ticket list,
refresh by themselves when tickets change. Saving a ticket in Bookr only writes the
fields changed in its window, so a technician's note added meanwhile is kept. Windows
may ask to let Bookr through the firewall the first time: allow it on private
networks.

## Android app

The Android app (`Bookr-android.apk` in the release, source in `android/`) gives
technicians the network ticket view on their phones and notifies them about new repairs,
and about repairs still In progress after an hour (then hourly; the time can be
changed). Turn on the network ticket view first. The app finds Bookr on the shop's Wi-Fi by
itself (Bookr answers a broadcast on UDP port 48270), or you can type the address
Bookr shows; then type the password and the technician's name. It checks Bookr every 30 seconds while
the phone is on the shop's Wi-Fi; tapping a notification opens the ticket. Android 8 or
later. The app shows the open tickets as a native list with search and status filters; tapping one opens its ticket page. On a tablet or in landscape the list shows two or three columns. The round button in the bottom right scans the CODE39 barcode on a booking slip (ZXing, Apache-2.0) and opens that ticket once it has read the same ticket number twice. The app checks GitHub for a newer version each time it opens and offers to install it (menu: Check for app updates). It reads `/api/tickets`, a small JSON list of the open tickets that needs the
same log-on. Building it is described in `android/README.md`.

## WebLink (the shop website)

WebLink lets customers check a repair on the shop website (ticket number and
the last 4 digits of their phone number) and see what is in stock.

1. Upload the PHP pages in `weblink/` (or the release's
   `weblink-pages` zip) to a folder on the website and put the shop name in
   `weblink.php`. See `weblink/README.md`.
2. In Bookr, **Setup > WebLink upload (FTP)**: the FTP server, port (usually
   21), user name, password and that folder (for example
   `/public_html/repairs`). **Upload now** checks them.
3. Tick **Upload automatically after every change**. From then on Bookr
   writes the WebLink files and sends them in the background whenever a
   ticket, customer, stock item or setting is saved. The status bar shows
   when the last upload finished, or why it failed.

The FTP password is kept on each PC only (encrypted for the Windows user),
so enter it on every PC that saves changes. Each file is sent under a
temporary name and then renamed, so the pages never read a half-sent file.
It is plain FTP: the password travels unencrypted. On the command line:

```
bookr-cli settings set ftp_host ftp.example.com
bookr-cli settings set ftp_user shop
bookr-cli settings set ftp_folder /public_html/repairs
bookr-cli settings set ftp_auto yes
bookr-cli weblink password        # asks for it, kept on this PC
bookr-cli weblink upload          # send the files now
```

![The WebLink upload (FTP) window](docs/manual/img/weblink-upload.png)

Without FTP, **File > Export WebLink files** (Ctrl+U) or
`bookr-cli weblink export [FOLDER]` writes the files to `weblink\` in the
data folder to upload by hand. They use the fixed-width layouts of the
original WorkTracer pages (see `src/core/weblink.h`), so those pages work
too:

- `upload.dat` and `sname.dat`: repair status. Closed tickets show as
  "Collected" or "Closed". A ticket's estimated cost, manufacturer and model are included and
  shown on the status page.
- `webstock.dat` and `currency.dat`: the stock list. Only items marked for
  the web are listed (`stock edit ITEM --no-web` hides one).

WebLink dates are 8 characters (`settings set date_order dmy|mdy`). All
text is UTF-8.

## Data files

Every file is UTF-8, tab-separated text in the data folder: `settings.tsv`,
`customers.tsv`, `tickets.tsv`, `charges.tsv`, `stock.tsv`, `holders.tsv`
(account holders), `payments.tsv` (account payments), `quotes.tsv` and
`quote_charges.tsv` (quotations and their lines), `suppliers.tsv`,
`orders.tsv` and `order_lines.tsv` (stock orders), `employees.tsv`,
`holidays.tsv`, `breaks.tsv` and `schedule.tsv` (the scheduler), `timeclock.tsv`
(the time clock), `security.tsv` (the setup password's hash and what it locks), `notifications.tsv` (the notices sent), a `backups` folder (the data as it was before each restore), a `weblink` folder (the WebLink files last written), `contracts.tsv` and `contract_payments.tsv` (service
contracts), `laybys.tsv` and `layby_payments.tsv` (lay-bys) and `counter.tsv`.
Stages 2 and 4 added columns at the end of `tickets.tsv` (and stage 2 of
`charges.tsv`), and stage 6 the order quantity at the end of `stock.tsv`;
files from earlier stages still load. Text that early builds saved in the
old Windows code page (such as a `£` currency symbol) is converted to UTF-8
when read. Each file is
saved atomically (write to a temp file, then rename), so a crash never leaves
a half-written file. Money is stored as whole cents and rates as basis
points, with no floating point; reports use it only to show averages and
percentages.

## Layout

```
src/core/   wtcore library: data model, storage, totals, accounts, stock
            orders, the scheduler, the time clock, service contracts, reports (HTML, CSV,
            text), invoices, statements, quotations, orders, contracts and
            worksheets (HTML),
            receipt slips (ESC/POS), WebLink export and FTP upload, import from
            WorkTracer
src/cli/    bookr-cli command-line program
src/gui/    Bookr Windows program (Win32, common controls; theme.c is dark
            mode, compat.c the Windows 7 fallbacks; lan_*.c the network
            ticket view)
android/    the Android app (Kotlin; see android/README.md)
weblink/    the WebLink PHP pages for the shop website
tests/      unit tests (wt_tests)
docs/manual/ the user manual (HTML)
docs/manual-src/ the manual's sources and the PDF build
res/        the program icon
```
