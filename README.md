<p align="center">
  <img src="res/banner.png" alt="Bookr: repair shop ticket tracking for Windows, with a phone app for technicians" width="100%">
</p>

<p align="center">
  <b>Book repairs in, print slips, track the work and get paid.</b>
  <br><i>Made with love for the repair community.</i> ❤️
</p>

<p align="center">
  <a href="https://github.com/windowsxpchan/Bookr/releases/latest"><img src="https://img.shields.io/github/v/release/windowsxpchan/Bookr?style=for-the-badge&label=release&color=e8d44d&labelColor=1f1f1f" alt="Latest release"></a>
  <a href="https://github.com/windowsxpchan/Bookr/releases"><img src="https://img.shields.io/github/downloads/windowsxpchan/Bookr/total?style=for-the-badge&color=e8d44d&labelColor=1f1f1f" alt="Downloads"></a>
  <a href="https://windowsxpchan.github.io/Bookr/manual/"><img src="https://img.shields.io/badge/manual-online-e8d44d?style=for-the-badge&labelColor=1f1f1f" alt="Manual"></a>
  <br>
  <img src="https://img.shields.io/badge/Windows-7%20%E2%86%92%2011-0078D4?style=flat-square&logo=windows&logoColor=white" alt="Windows 7 to 11">
  <img src="https://img.shields.io/badge/Android-8%2B-3DDC84?style=flat-square&logo=android&logoColor=white" alt="Android 8 and later">
  <img src="https://img.shields.io/badge/C17-no%20dependencies-A8B9CC?style=flat-square&logo=c&logoColor=white" alt="C17, no dependencies">
  <img src="https://img.shields.io/badge/languages-9-ff8c42?style=flat-square" alt="9 languages">
  <img src="https://img.shields.io/badge/32%20%26%2064--bit-yes-555?style=flat-square" alt="32- and 64-bit">
  <img src="https://img.shields.io/github/last-commit/windowsxpchan/Bookr?style=flat-square&color=555" alt="Last commit">
</p>

<p align="center">
  <a href="https://github.com/windowsxpchan/Bookr/releases/latest"><b>⬇️ Download</b></a> ·
  <a href="https://windowsxpchan.github.io/Bookr/manual/"><b>📖 Manual</b></a> ·
  <a href="docs/Bookr-manual.pdf"><b>🖨️ PDF manual</b></a>
</p>

---

Bookr is a work ticket tracker for repair shops: book repairs in, print a
booking slip, track the work, tell the customer when it's ready, and take
the payment. It is written in modern portable C (C17) with no third-party
libraries, comes as a small download, and runs on Windows 7 and later, from
the old till PC under the counter to the newest laptop.

## ✨ Highlights

<table>
  <tr>
    <td width="28%">🧾 <b>Book it in, fast</b></td>
    <td>Customer, device, fault, password and estimate on one screen. The booking slip prints straight to an 80 mm receipt printer, with a barcode for the bench and a QR code the customer scans to track their repair.</td>
  </tr>
  <tr>
    <td width="28%">📱 <b>Technicians stay in the loop</b></td>
    <td>Every PC on the shop's network can open the tickets in a browser, and the Android app pings technicians about new repairs and reminds them about ones still in progress. Scan a slip's barcode to jump straight to the ticket.</td>
  </tr>
  <tr>
    <td width="28%">🌍 <b>Speaks your language</b></td>
    <td>English, Deutsch, Español, Français, Italiano, Português, Polski, Nederlands and Türkçe, on screen, on paper and on the phone. Accents and the € sign print as a picture on any receipt printer.</td>
  </tr>
  <tr>
    <td width="28%">🌐 <b>Your website knows too</b></td>
    <td>WebLink pages show repair status and stock on the shop's own website, uploaded by FTP whenever a ticket changes.</td>
  </tr>
  <tr>
    <td width="28%">💷 <b>Gets you paid</b></td>
    <td>Counter sales, lay-bys, quotations, service contracts, accounts, invoices, statements and reports.</td>
  </tr>
  <tr>
    <td width="28%">🌙 <b>Easy on the eyes</b></td>
    <td>Dark by default, light when you want it, big home-screen buttons and keyboard shortcuts for the everyday jobs, and the day's tickets at a glance.</td>
  </tr>
  <tr>
    <td width="28%">🔄 <b>Looks after itself</b></td>
    <td>Updates itself from GitHub, backs up and restores your data, and imports your old WorkTracer data.</td>
  </tr>
</table>

## 🧰 Everything it does

- **Repairs:** work tickets, an optional booking-in checklist, the customer's
  approval of the estimate, booking slips on a receipt printer (with a QR
  code customers scan to track their repair), quotations, service contracts,
  customer notifications by email, WhatsApp or text
- **Selling:** stock, counter sales, lay-bys, stock orders to suppliers
- **Money:** accounts, invoices, statements and reports
- **Staff:** the work scheduler, the employee time clock and a setup password
- **Around the shop:** a network ticket view for technicians' PCs, an Android
  app that notifies them about new repairs, and WebLink pages that show repair
  status and stock on the shop website, kept up to date by FTP
- **Looking after the data:** backup and restore, importing from the old
  WorkTracer, and automatic updates from GitHub
- **Languages:** nine of them, for the program, the slips and the phone app

<table>
  <tr>
    <td><img src="docs/manual/img/ticket.png" alt="A work ticket"></td>
    <td><img src="docs/manual/img/ticket-list.png" alt="The ticket list"></td>
  </tr>
  <tr>
    <td align="center"><sub>A work ticket</sub></td>
    <td align="center"><sub>Every ticket, coloured by state</sub></td>
  </tr>
  <tr>
    <td><img src="docs/manual/img/quotation.png" alt="A quotation"></td>
    <td><img src="docs/manual/img/network-view.png" alt="A ticket in the network view"></td>
  </tr>
  <tr>
    <td align="center"><sub>A quotation</sub></td>
    <td align="center"><sub>The same ticket in a technician's web browser</sub></td>
  </tr>
  <tr>
    <td><img src="docs/manual/img/stock.png" alt="Stock"></td>
    <td><img src="docs/manual/img/reports.png" alt="Reports"></td>
  </tr>
  <tr>
    <td align="center"><sub>Stock</sub></td>
    <td align="center"><sub>Reports</sub></td>
  </tr>
</table>

There are two programs, and both use the same data folder:

- `Bookr.exe`: the Windows program
- `bookr-cli.exe`: the command line

Bookr was called WorkTracer before version 0.15. Data folders from earlier
versions open unchanged, and each PC's saved settings (data folder, dark
mode, email password) are copied across from the old WorkTracer settings the
first time Bookr runs.

## Contents

- [Download](#download)
- [Manual](#manual)
- [Using Bookr](#using-bookr)
- [Network ticket view](#network-ticket-view)
- [Android app](#android-app)
- [WebLink (the shop website)](#weblink-the-shop-website)
- [Command line](#command-line)
- [For developers](#for-developers)

## Download

Get the latest version from the
[releases page](https://github.com/windowsxpchan/Bookr/releases):

| File | What it is |
|---|---|
| `Bookr-<version>-windows-x64.zip` | Bookr for 64-bit Windows: both programs and the manual (HTML and PDF) |
| `Bookr-<version>-windows-x86.zip` | The same for 32-bit Windows |
| `Bookr-android.apk` | The Android app for technicians' phones: only in releases where the app changed, most recently [0.24.2](https://github.com/windowsxpchan/Bookr/releases/tag/v0.24.2) |
| `Bookr-<version>-weblink-pages.zip` | The WebLink PHP pages for the shop website |
| `Bookr-windows-*.exe`, `bookr-cli-windows-*.exe` | The plain programs that automatic updates download |

Unzip anywhere and run `Bookr.exe`: nothing is installed. Choose a folder
Bookr can write to (not `Program Files`), so it can update itself.

**Windows versions.** Windows 7 SP1, 8, 8.1, 10 and 11, 32- or 64-bit.
Windows 7 needs the Universal C Runtime (Windows Update KB2999226, or any
Visual C++ 2015 or later redistributable); Windows 8 and later have it
already. Features of newer Windows, such as per-monitor scaling and Windows'
own dark controls, are used where present.

### Updates

Each time Bookr opens it checks GitHub for a newer release in the background.
If there is one, it downloads the new `Bookr.exe` (and `bookr-cli.exe`, if it
is in the same folder), and checks the file's size and SHA-256 against what
GitHub lists. It also checks the file is a Windows program for the right
processor. It then swaps the new file in while Bookr runs. Bookr offers to
restart; otherwise the new version starts next time. Your data isn't touched,
and only the programs are replaced: the manual updates when you install a
release zip.

- **Help > Check for updates now** checks straight away.
- **Help > Install updates automatically** turns updates off for that PC.

While it downloads, the update window shows a progress bar; **View changelog**
shows the recent changes from GitHub inside Bookr.

GitHub only accepts TLS 1.2 or newer. On Windows 7, if Bookr says it couldn't
make a secure connection, install Windows Update KB3140245, tick **Use TLS
1.2** in Internet Options > Advanced, and check the PC's date and time.

### The data folder

Bookr uses, in order:

1. a folder given on the command line (`Bookr.exe "D:\Shop data"`), for that
   run only;
2. the folder last chosen with **File > Open data folder**;
3. `data\` next to the program.

**Several computers.** Put the data folder in a shared network folder and
point every computer at it. Each change is one short transaction: lock the
folder, re-read, apply, save, unlock. Nothing stays locked while a window is
open, and the lock is released by Windows itself, so a crash or power cut
never leaves the folder locked. Changes from other computers appear when you
switch back to Bookr, or with Ctrl+R.

## Manual

The user manual is online at https://windowsxpchan.github.io/Bookr/manual/,
and in `docs/manual`: open `index.html` in any browser,
Internet Explorer 8 included. Every page has a search box that suggests
sections as you type. **Help > Bookr manual** (F1) opens it from the
program. `docs/Bookr-manual.pdf` is the same manual as an A4 PDF for printing
(a booklet printer can fold it into a booklet).

### Languages

Bookr comes in English, Deutsch, Español, Français, Italiano, Português,
Polski, Nederlands and Türkçe. It starts in the language Windows uses, and
**Setup > Language** changes it for that PC. The screens, booking slips,
printed pages and network ticket view are translated; your own texts and the
manual stay as they are. The Android app follows the phone's language. Each
language is a small text file in [`lang/`](lang), built into `Bookr.exe`.

## Using Bookr

![Home screen](docs/manual/img/home.png)

Bookr opens on a **home screen** of large buttons for the everyday jobs:

| Button | Does |
|---|---|
| New ticket | Choose or add the customer, then fill in the ticket |
| Edit ticket | The ticket list, ready to search: type the number, press Enter |
| Sell stock | A counter sale |
| New customer / New stock item | A blank form |
| Open tickets | Every ticket, coloured by state, filtered by all, completed or pending |
| Customers | Find, edit, add or remove customers |
| Stock | Find, change, receive, add or remove stock items |
| Quotations | Open, expired, declined or converted quotations |

Above the buttons it greets you by the time of day with your shop name, and
four **counters** show tickets in progress, tickets booked in today,
tickets completed today and when the last ticket was booked in. On the
right, **Latest tickets** lists the newest tickets still in the shop: click
one to open it, or its ✓ to mark the work complete. Drag its title bar to
move it, or an edge to resize it; the arrow in its title bar puts it back.

To **customise** the buttons and counters, choose **Setup > Customise home
screen**, or right-click one. Drag them into the order you like, click one to
change its colour or remove it, and use **Add a button** to pick from the 30
there are. **Reset** puts everything back, and **Done** or Esc finishes. Each
PC keeps its own home screen, and the setup password still guards the same
commands.

The **toolbar** under the menu has the same jobs plus new quotation, stock
orders, the scheduler, the time clock, account payment, invoice, service
contracts, reports, settings and **Log on** (which reads **Log off** while
you are logged on). On Windows 7 and 8 Bookr draws the toolbar icons itself.

Every list has a search box: type a number, part of a name, an email, or the
last 4 digits of a phone number. Double-click a row or press Enter to open
it; click a column heading to sort.

**Setup > Settings** lists its sections down the left: Shop details, Prices
and tax, Tickets and numbering, Receipt printer, Repair tracking, Contracts
and reports, and More settings (buttons for passwords, email, WebLink upload
and the network ticket view). Click one to see its settings; **Save** keeps
the changes in every section.

The program starts in a **dark theme**. **Setup > Dark mode** switches between
dark and light on that PC, and a Windows high-contrast theme is followed
instead. Printed pages stay black on white.

| Key | Does |
|---|---|
| F1 | The manual |
| F2 | New work ticket |
| F3 | Edit ticket: the ticket list, ready to search |
| Ctrl+T | Ticket list |
| F4 / F5 | Add a stock item / stock list |
| F6 | Sell stock over the counter |
| F7 | Accept an account payment |
| F8 | Print an invoice |
| F9 | New quotation |
| Ctrl+Q | Quotations |
| F11 | Scheduler (in it, F10 / F12: previous / next day) |
| F12 | Reports |
| Ctrl+L | Employee time clock |
| Ctrl+N | Notify a customer |
| Ctrl+O / Ctrl+Shift+O | Stock orders / new stock order |
| Ctrl+J | Service contracts |
| Ctrl+K | Customers |
| Ctrl+R | Reload from disk |
| Ctrl+U | Export the WebLink files |

### Tickets

![Ticket list](docs/manual/img/ticket-list.png)

A new ticket starts with the status "In progress". Fill in the customer, the
device (make, model, serial number and the customer's **Password** or PIN for
it), the fault and the work required, the collect-by date, any deposit, and
the **Estimated cost**: what the customer was told the job will probably cost,
before any charges are added. The fault and the estimated cost are required;
enter 0 if there is nothing to pay.

- **Charges** can be hourly or flat labour, stock from inventory (with a
  per-line discount), parts that aren't in stock, or a percentage of labour
  or of labour and stock. Each can be taxable or not. Charges are saved as
  soon as they are added or removed, and stock goes back into inventory when
  its line is removed.
- **Save** keeps the window open. **Print slip** saves any changes first, so
  the slip matches the screen.
- Ticking **Work complete** sets the status to "Work complete".
- **Checklist** (optional; turn it on in Settings) records what works on a
  device as it is handed over, and any damage it already has. Each item is
  Works, Fault or Not tested, and the answers print on the slip.
- **Approval** records the customer's answer to the estimate: approved,
  declined, or still waiting, with the price, who answered and how. The
  status follows the answer.
- **Close ticket** takes the payment and marks the job collected. Closed
  tickets are read-only until reopened.
- **History** shows every change to the ticket, newest first: when, who (the
  PC, or the technician's name from the network view or the phone app) and
  what, such as "Status: In progress → Waiting for parts" or "Customer
  notified: Ready to collect (Email)". The device's password is never
  written there, only "Password changed".
- **Delete** in the ticket list removes a ticket made by mistake; its stock
  goes back into stock. A ticket with an account payment that hasn't been
  cancelled can't be deleted.

| Colour | State |
|---|---|
| Blue | Pending: work still to do |
| Green | Completed: work done, waiting to be collected and paid |
| Red | Not going ahead: the status is "Beyond Economical Repair" or "Estimate declined". Counts as completed |
| White | Closed: collected and paid, or posted to an account |

Ticket numbers are 8 characters, and typing `178` finds `00000178`. You can
use your own 8-character numbers instead, such as `M0000001`. The labels
"Serial number", "Collect on" and "Collected on" can be renamed in Settings,
and the currency symbol is £ unless changed there.

### Booking slips

Bookr prints booking slips on a 58 or 80 mm thermal receipt printer. A slip
shows:

- the shop's name and address
- the ticket number, large and as a barcode
- when the ticket was booked in and when it can be collected
- the customer, the device, its serial number and password
- the fault, the work required, the estimated cost, the deposit and any
  charges
- your terms
- a QR code the customer scans with their phone to follow the repair on your
  website (on unless turned off; it needs your WebLink page, see below)

Set it up in **Setup > Settings**, under **Receipt printer**:

- **Printer**: any printer installed in Windows, with its own driver or the
  "Generic / Text Only" driver.
- **Paper**: 80 mm fits 48 characters a line on most printers (choose 42 if
  the test slip's line of numbers wraps); 58 mm fits 32.
- **Copies**: 2 prints a "CUSTOMER COPY" and a "SHOP COPY".
- **Print a slip when a new ticket is saved**, and **Cut the paper** if the
  printer has an auto cutter.
- **Print the text as a picture**: draws each line with a Windows font and
  sends it as a picture (ESC/POS GS v 0), so the euro sign and every accented,
  Greek or Cyrillic letter print as typed. Barcodes and QR codes are unchanged.
- **Footer**: terms and conditions for every slip.
- **QR code** (in the **Repair tracking** section): **Print a QR code customers
  scan to track their repair** is ticked to start with; type the address of
  your WebLink status page, such as `https://www.myshop.co.uk/repairs/`. The
  code opens that page with the ticket number and the last 4 digits of the
  customer's phone number filled in, so their repair shows straight away.
  Sales, and customers with no phone number, get no QR code.
- **Print test slip** checks the set-up before you save it.

On a new ticket, **Create and print** saves it and prints the slip in one
step; after that the same button is **Print slip**. Slips are sent as ESC/POS
commands, which almost every thermal receipt printer understands (Epson TM,
Star, Xprinter, Rongta, Munbyn and others). Text uses code page 437, so £ and
the common accented letters print, and the euro sign prints as "EUR", unless
**Print the text as a picture** is ticked. If a slip
can't be printed, the ticket is still saved.

### Customers

Customers have a name, a contact number and an email; nothing else is asked
for. Customers saved by earlier versions keep any address they had, and one
with only a mobile number shows it as the contact number. Account holders,
who get invoices and statements, also have an address.

A customer can't be removed while they have open tickets, quotations,
service contracts or lay-bys, or owe money on account.

### Quotations

![A quotation](docs/manual/img/quotation.png)

A quotation prices a job before the customer agrees to it. **New quote** (F9)
asks for the customer, then the description, equipment and work, and a
**valid until** date (30 days by default; `quote_days` in the settings). Add
lines exactly as on a ticket. Quoted stock stays in stock.

- **Print quotation** saves a page in `quotes\` in the data folder and opens
  it in the browser to print or email.
- **Customer declined** marks it declined; past its date it shows as expired.
- **Save and convert to ticket** makes a work ticket with the same details
  and lines, takes the quoted stock out of inventory, prints the booking slip
  if a receipt printer is set up, and opens the ticket. The quotation is kept,
  read-only, with the ticket number.

### Accounts, invoices and statements

Closing a ticket with the payment method **Post to account** puts its balance
on an account instead of taking the money: the customer's own, or an
**account holder**'s. An account holder is a third party who pays, such as a
manufacturer paying for warranty work; set them up under **Accounts >
Account holders**. The **Accounts** menu then has:

- **Accept payment** (F7): choose the account, tick the tickets being paid,
  and change an amount for a part payment.
- **Cancel payment**: a payment taken by mistake goes back on the account. A
  ticket with payments taken can't be reopened until they are cancelled.
- **Print invoice** (F8): one ticket, or several on one invoice.
- **Account statement**: for a month, with the balance brought forward,
  tickets posted, payments received and the balance owed.

Invoices and statements are saved as web pages in `invoices\` and
`statements\` in the data folder, and open in the browser to print or
attach to an email. The shop's address, phone, email and tax number come from
**Setup > Settings**. A ticket's cost goes on the account only when the
ticket is closed, and a payment can't be more than what is owed.

### Stock and counter sales

![Dark mode: the stock list](docs/manual/img/stock.png)

- Stock items have their own number (automatic, or your own such as a
  barcode, up to 14 characters), a unit, a category, cost and sales price, and
  a taxable flag.
- A blank sales price means the price is set at the time of sale. With a
  standard markup set, an item with a cost but no price is priced from its
  cost.
- Stock used on repairs can be charged at cost (`repairs_at_cost`); counter
  sales always use the sales price.
- Sales go to a walk-in customer, an existing one or a new one. They are
  numbered like tickets, or separately as M0000001 and on
  (`sale_numbering separate`).
- Stock can be oversold: the count goes negative, with a warning. The stock
  list can show only the items at or below their reorder level.

### Stock orders

The **Orders** menu orders stock from suppliers and books deliveries into
stock.

- **Suppliers**: name, contact, address, phone and email. A supplier with
  orders can't be removed.
- **New stock order** (Ctrl+Shift+O): choose the supplier, then **Add item**
  for each stock item. The quantity offered is the item's **order qty**, the
  cost its cost price, and the supplier's code the one used on the last order
  to that supplier.
- **Print order** saves a page in `orders\` in the data folder for the
  supplier.
- **Receive** books in what arrived on a line, part deliveries included, at
  the price actually paid; **Receive all** books in everything still to come.
  Both add to the stock count and set the cost price, and can keep the sales
  price, set a new one, or set cost plus a markup. Lines with stock received
  can't be removed.
- **Stock orders** (Ctrl+O) lists outstanding orders, or all of them.

### Lay-bys

A lay-by keeps an item for a customer while they pay for it in instalments.
**Stock > Lay-bys > New lay-by** asks for the customer, then the item: pick a
stock item (it comes out of stock now) or type one that isn't in stock. Set
the price, adding any lay-by charge, and the first payment.

- **Take payment**: up to what is still to pay.
- **Cancel payment**: kept in the list, marked cancelled, and owed again.
- **Release item**: only once it's paid in full; after that nothing can
  change.
- **Cancel lay-by**: only once every payment has been refunded and
  cancelled. A stock item goes back into stock.
- **Print statement**: the item, the payments and what is still owed.

### Service contracts

A service contract is an agreement with a customer for a period, usually a
year: they pay a fee, at once or in payments, and their repairs in that time
get one discount on labour and another on parts.

- **Contracts > New service contract** asks for the customer, then the
  description, dates, fee and the two discounts. **Contracts > Service
  contracts** (Ctrl+J) lists current ones, those with money owing, or all.
- **Discounts are automatic** on labour and parts added to the customer's
  tickets booked in while the contract runs; the ticket window's title names
  the contract. A discount typed on a line by hand is kept.
- **Take payment** and **Cancel payment** work as for lay-bys.
- **Print contract** makes a page with the terms, discounts, fee, payments,
  the contract text from Settings and a signature line.
- **Cancel contract** ends it from today. A contract can be removed only
  while nothing has been paid on it.
- A contract's **cost** is the discount the customer has had through it.

### Scheduler

![The scheduler](docs/manual/img/scheduler.png)

**Scheduler > Open scheduler** (F11) shows one day: a row for each employee,
across the working day in 15-minute, 30-minute or 1-hour slots.

- **Click a free time** to book work there. Choose the ticket, **New
  ticket...**, or "(no ticket)" for other work such as a stock take. Tick
  **Add the time to the ticket as labour** to charge it at the standard rate.
- **Click booked work** to change its time, employee, date or notes, open its
  ticket, add its time as labour, or remove it.
- **Click a name** for that employee's week.
- **Colours**: blue is free; red is work on a ticket still in progress; green,
  completed; grey, closed; yellow, work not on a ticket. Days off, holidays and
  breaks are shaded grey. ▶ means more work on that ticket is booked on a
  later day.
- Work can't be booked over another booking, a break, a holiday or a day off.
- **Print worksheet**: an employee's day as a page to print.

**Employees** (name, commission and regular days off), the opening and
closing times, the slot size, and **Holidays and breaks** are set up under
the **Scheduler** menu. An employee with booked work can't be removed until
the work is moved, and one with time clock entries can't be removed at all.

### Time clock

![The time clock](docs/manual/img/timeclock.png)

**Tickets > Employee time clock** (Ctrl+L) records how long each employee
spends on each job.

- **Clock on**: choose the employee and the ticket, the type of labour (such
  as Diagnosis) and the rate. An employee is on one job at a time.
- **Clock off** offers to put the time on the ticket as labour, in the
  employee's name, at that rate.
- **Time clock entries** lists who is on now, today, this week or all.
  **Change** corrects an entry, **Add to ticket** puts its time on the ticket
  later, and **Remove** deletes it. Once an entry's time is on the ticket,
  change the labour line instead.

### Reports

![Reports](docs/manual/img/reports.png)

**Reports > Reports** (F12): choose a report, its period and any options.
**View and print** opens it in the browser, ready to print; **Spreadsheet
(.csv)** opens it in your spreadsheet program. Reports are built from the data
as it is when you press the button, so work saved on other PCs is included.

| Group | Reports |
|---|---|
| Accounts | Receipts (all, or totals by payment method), revenue by date closed, tickets requiring account payment, deposits held, revenue from employees (commission) |
| Contracts | Service contract payments, service contracts summary |
| Customers | Customer list, most active customers, one customer's tickets |
| Employees | Utilization (hours booked against hours available), clocked on now, time clock for an employee or a ticket |
| Orders | Stock orders, stock received, suppliers |
| Quotations | Quotations, and how many went ahead |
| Stock | Stock list with its value at cost, or items at their reorder level |
| Tickets | Open tickets, work incomplete by due date, tickets to collect, sales summary, days to complete, labour by employee, summary of charges, manufacturers and models serviced, equipment history by serial number |

### Customer notifications

Tell a customer their repair is ready, or send an update, from **Tickets >
Notify a customer** (Ctrl+N) or the **Notify** button on a ticket. The
message comes from a template (**Ready to collect** or **Repair update**) and
can be edited before sending.

- **Send email** sends it through the shop's own email account.
- **WhatsApp** opens WhatsApp on the customer's number with the message
  filled in.
- **Copy for a text** puts it on the clipboard to send from the shop phone.
- **I phoned them** just records the call.

Each notice is logged on the ticket. Set up the email account and the
templates in **Setup > Email and notifications**: server, port, security
(STARTTLS on 587 or TLS on 465), user name, password and the shop's email
address. Gmail and Microsoft 365 need an app password. The password is kept
on each PC, encrypted for its Windows user, so enter it on every PC that sends
email. Templates can use {name} {ticket} {item} {status} {balance} {shop}
{shop_phone}.

### Setup password

One **setup password**, set in **Setup > Passwords**, locks the setup
commands; until it is set nothing is locked.

- When Bookr starts it asks for it. **Continue** skips it: the everyday work
  stays open to everyone.
- **Settings**, **Passwords** and **File > Open data folder** always need it.
  You can also lock reports, accounts, stock, stock orders, service contracts,
  employees, changing time clock entries, and removing customers and tickets.
- Once entered, you stay logged on until you press **Log off**. The status bar
  says "Setup: logged on" while you are.

Only a salted hash of the password is stored (PBKDF2-HMAC-SHA-256, 100,000
rounds, in `security.tsv`). It keeps staff out of parts of the program, but
doesn't protect the data files themselves. If you forget it, delete
`security.tsv` from the data folder.

### Backup and restore

- **File > Back up data** copies every data file into a new dated folder
  inside the folder you choose; a flash drive is best. Tick **Offer a backup
  each time Bookr closes** to be asked on exit.
- **Once a day Bookr backs up by itself** to the same folder, checks the copy
  and keeps the last 14. Without a folder, or when it can't be reached (Bookr
  warns you), the backup goes in the data folder's `backups` folder.
- **File > Restore backup** checks the backup and shows what's in it before
  you confirm. The current data is saved first to the data folder's
  `backups` folder, so a restore can be undone.
- Only the data files are copied: printed pages can be printed again.

### Importing from the old WorkTracer

**File > Import old WorkTracer data** brings in the old program's
`customers.dat`, `ticket.dat`, or both. **Importing replaces what is here:**
every customer and ticket is deleted first, then the old ones are added.
Stock, suppliers, employees and settings stay. A copy of the data is kept
first in the `backups` folder.

- Customer and ticket numbers are kept, so new tickets carry on after the
  old ones.
- Each ticket keeps its dates and times, the fault, make and model, notes
  and deposit. Its old total becomes the **Estimated cost**. Closed tickets
  come across closed and collected, paid by "Imported".
- Repeated numbers keep their first record; the repeats, and records that
  can't be read, are left out, and the message says how many.

### Resetting the database

**File > Reset database** deletes all tickets, or all customers and their
tickets, quotations, contracts and lay-bys. Stock, account holders,
suppliers, orders, employees and settings always stay, and numbers carry on
from where they were. A copy of the data is kept first in the `backups`
folder, so **File > Restore backup** can undo it.

## Network ticket view

![The ticket list in the network view](docs/manual/img/network-list.png)

Technicians at their own PCs can work on tickets in a web browser while
Bookr runs on the main PC. Turn it on in **Setup > Network ticket view**:
tick it, choose the port (8080) and a password, and Bookr shows the address
to open on the other PCs, such as `http://192.168.1.20:8080/`. The
[manual's Network ticket view chapter](https://windowsxpchan.github.io/Bookr/manual/network.html)
covers it all, from logging on to keeping it safe.

From there they can:

- see the home screen's counters at the top: tickets in progress, booked in
  today, completed today and the last one booked in
- list open, pending, completed or all tickets, search them, and open one
- add, edit and delete notes (new ones are stamped with their name)
- change the status and mark work complete
- edit the ticket's details and the customer's name, number and email
- add or remove charges
- fill in the booking-in checklist and record the customer's approval of the
  estimate
- notify the customer
- see the ticket's history

Changes are saved like any change in Bookr, and the pages refresh by
themselves when tickets change. The first time, Windows may ask to let Bookr
through the firewall: allow it on private networks.

## Android app

The Android app (Android 8 or later; get `Bookr-android.apk` from the
[0.24.2 release](https://github.com/windowsxpchan/Bookr/releases/tag/v0.24.2),
the newest with the app) gives technicians
the network ticket view on their phones:

- **Notifications** about new repairs, and about repairs still "In progress"
  after an hour (then hourly; the time can be changed). Tapping one opens the
  ticket.
- **The open tickets** as a list with search and status filters; two or three
  columns on a tablet or in landscape.
- **A scan button** in the bottom right that reads the barcode on a booking
  slip and opens that ticket.
- **Updates**: the app checks GitHub each time it opens and offers to install
  a newer version. If an update is signed with a different key, the app says
  to uninstall it and install the new one from the releases page. Moving from
  0.22 or earlier to 0.23 needs this once.
- **Languages**: it follows the phone's language, with the same nine as
  Bookr.

Turn on the network ticket view first. The app finds Bookr on the shop's
Wi-Fi by itself, or you can type the address Bookr shows; then type the
password and the technician's name. Building the app is described in
[`android/README.md`](android/README.md).

## WebLink (the shop website)

WebLink lets customers check a repair on the shop website, with the ticket
number and the last 4 digits of their phone number, and see what is in
stock.

1. Upload the PHP pages from `weblink/` (or the release's weblink-pages zip)
   to a folder on the website, and put the shop name in `weblink.php`. See
   [`weblink/README.md`](weblink/README.md).
2. In Bookr, **Setup > WebLink upload (FTP)**: the FTP server, port (usually
   21), user name, password and that folder, such as `/public_html/repairs`.
   **Upload now** checks them.
3. Tick **Upload automatically after every change**. Bookr then sends the
   files in the background whenever a ticket, customer, stock item or setting
   is saved. The status bar shows when the last upload finished, or why it
   failed.

The FTP password is kept on each PC only, encrypted for its Windows user.
Tick **Encrypt the upload (FTPS)** if the web host offers it; without it the
password and files travel unencrypted. With it, the server's certificate must
be valid, and Bookr never falls back to plain FTP. Each file is sent under a
temporary name and then renamed, so the pages never read a half-sent file.

### Protecting the customers' details

The files hold customers' names, phone digits and repairs, and anyone who
guesses the address can download a plain `upload.dat`. Tick **Protect the
customers' details from being downloaded** and Bookr sends them as
`upload.dat.php` and so on, which the web server never shows, and deletes the
plain ones from the site. It is on for new data folders. For a website set up
before 0.27, **upload the new PHP pages first**: older pages can't read the
protected files.

The status page also limits wrong guesses: 20 an hour from one address, 30 an
hour for one ticket.

![The WebLink upload (FTP) window](docs/manual/img/weblink-upload.png)

Without FTP, **File > Export WebLink files** (Ctrl+U) writes the files to
`weblink\` in the data folder to upload by hand. They use the fixed-width
layouts of the original WorkTracer pages, so with the protection off those
pages work too. Protected files have one line of PHP in front and `.php` on
the name:

- `upload.dat` and `sname.dat`: repair status, including each ticket's
  estimated cost, manufacturer and model.
- `webstock.dat` and `currency.dat`: the stock list. Only items marked for
  the web are listed.

## Command line

`bookr-cli` does nearly everything the Windows program does, except the
booking-in checklist, estimate approvals and the network ticket view. Run
`bookr-cli help` for every command. The data folder is `./data`, or `$BOOKR_DATA`, or
`-d FOLDER`.

Tickets:

```
bookr-cli init
bookr-cli settings set tax_rate 20
bookr-cli settings set labour_rate 40

bookr-cli ticket new --name "Ada Lovelace" --phone "01234 567890" \
    --desc "Laptop won't boot" --make Lenovo --serial SN123 --passcode 1234 \
    --collect 2026-12-14 --collect-time 16:00 --deposit 20 --estimate 60
bookr-cli ticket labour 1 1h30 --employee Sam
bookr-cli ticket percent 1 5 --desc "Shop supplies" --no-tax
bookr-cli ticket status 1 "Waiting for parts"
bookr-cli ticket complete 1                  # work done (green); "ticket pending 1" undoes
bookr-cli ticket print 1                     # booking slip; --text shows it on screen
bookr-cli ticket show 1
bookr-cli ticket history 1                    # who changed what, and when
bookr-cli ticket close 1 --method Card
bookr-cli ticket delete 2 --yes
```

Stock and sales:

```
bookr-cli settings set markup 40              # price = cost + 40% when no price given
bookr-cli stock add --desc "Cooling fan" --category Parts --cost 10 --qty 4 --reorder 2
bookr-cli stock add --number 5012345678900 --desc "Thermal paste" --cost 3 --price 6.50
bookr-cli ticket stock 1 fan 2 --discount 10     # from inventory, by number or search
bookr-cli ticket part 1 1 45 --desc "Screen (special order)"   # not in inventory
bookr-cli ticket uncharge 1 2                    # inventory lines go back to stock
bookr-cli sell paste 2 --method Cash             # walk-in customer
bookr-cli stock receive fan 10 --cost 9.50
bookr-cli stock low
```

Accounts:

```
bookr-cli holder add --name "Samsung UK Warranty" --contact "Claims dept"
bookr-cli ticket close 3 --method "Post to account" --holder 1
bookr-cli account list                       # who owes what
bookr-cli account pay 2 --method Cash --amount 50   # part payment (default: all of it)
bookr-cli invoice 2 5                        # one invoice for two tickets
bookr-cli statement --holder 1 --month 2026-11
```

Stock orders, the scheduler and the time clock:

```
bookr-cli supplier add --name "Parts Direct Ltd" --phone "01324 555000"
bookr-cli order new --supplier 1
bookr-cli order add 1 fan
bookr-cli order receive-all 1

bookr-cli employee add --name Sam --commission 10 --off Sun
bookr-cli schedule add --employee Sam --date 2026-12-14 --start 10:00 --end 12:00 --ticket 4
bookr-cli schedule --date 2026-12-14

bookr-cli clock on --employee Sam --ticket 4 --desc Diagnosis
bookr-cli clock off --employee Sam --labour  # put the time on the ticket
```

Contracts, reports and the rest:

```
bookr-cli contract new --customer 1 --desc "Annual care plan" --fee 120 \
    --labour-discount 20 --parts-discount 10
bookr-cli report list                        # every report, with its options
bookr-cli report sales --csv sales.csv
bookr-cli notify 1 --kind ready --by email
bookr-cli backup make E:\
bookr-cli import old --customers customers.dat --tickets ticket.dat --yes
bookr-cli weblink upload
```

## For developers

### Build

With CMake and any C17 compiler (MSVC, clang, gcc):

```
cmake -S . -B build
cmake --build build
ctest --test-dir build
```

Or with `zig cc`. The `win7` target keeps the programs running on Windows 7;
use `x86-windows.win7-gnu` for a 32-bit build:

```
T="-target x86_64-windows.win7-gnu"
L="-lwinspool -lbcrypt -lws2_32 -lsecur32 -lcrypt32 -ladvapi32 -lwininet"
zig cc $T -std=c17 -O2 -Isrc/core src/core/*.c src/cli/*.c src/cli/bookr-cli.rc -lshell32 $L -o build/bookr-cli.exe
zig cc $T -std=c17 -O2 -Isrc/core src/core/*.c tests/test_main.c $L -o build/wt_tests.exe
zig cc $T -std=c17 -O2 -Isrc/core -Isrc/gui -DUNICODE -D_UNICODE -municode src/core/*.c src/gui/*.c src/gui/bookr.rc -lcomctl32 -lshell32 -lole32 -luser32 -lgdi32 -lcomdlg32 -luxtheme $L -Wl,--subsystem,windows -o build/Bookr.exe
```

Built with `zig cc` (or any compiler using the Universal C Runtime) the
programs need that runtime on Windows 7; built with MSVC and `/MT` they need
nothing extra. The manual's sources and the PDF build are in
`docs/manual-src`; the Android app's build is in `android/README.md`.

### Automatic checks

Every push to `main` and every pull request is built and tested on GitHub, for
64-bit and 32-bit Windows ([`checks.yml`](.github/workflows/checks.yml)). It
also checks that the translations match the program's text, that the version
number is the same everywhere, and that the HTML manual matches its sources.

### Releasing

The version is set in `CMakeLists.txt`, `src/cli/main.c`,
`src/gui/bookr.rc`, `src/gui/gui.h`, `src/gui/bookr.manifest` and
`android/app/build.gradle.kts`. Every release must carry the four plain
programs (`Bookr-windows-x64.exe`, `Bookr-windows-x86.exe`,
`bookr-cli-windows-x64.exe` and `bookr-cli-windows-x86.exe`) as assets, or
installed copies can't update to it. Phones are only offered an update when
the latest release has `Bookr-android.apk`; without it they stay on the
version they have.

Two scripts do the work, from Git Bash:

- `bash tools/build_pdf.sh` rebuilds `docs/Bookr-manual.pdf` with Edge
  and checks that every picture is in it.
- `bash tools/release.sh --apk PATH/TO/app-release.apk` checks that the
  sources, the built programs, the manual and the app all carry the same
  version and that the tests pass, then puts every release file in
  `dist/`. Add `--publish NOTES.md` to tag the commit, push it and create
  the GitHub release.

### Data files

Every file in the data folder is UTF-8, tab-separated text:

| File | Holds |
|---|---|
| `settings.tsv` | Settings |
| `customers.tsv`, `tickets.tsv`, `charges.tsv` | Customers, tickets and their charges |
| `stock.tsv` | Stock |
| `holders.tsv`, `payments.tsv` | Account holders and account payments |
| `quotes.tsv`, `quote_charges.tsv` | Quotations and their lines |
| `suppliers.tsv`, `orders.tsv`, `order_lines.tsv` | Stock orders |
| `employees.tsv`, `holidays.tsv`, `breaks.tsv`, `schedule.tsv` | The scheduler |
| `timeclock.tsv` | The time clock |
| `contracts.tsv`, `contract_payments.tsv` | Service contracts |
| `laybys.tsv`, `layby_payments.tsv` | Lay-bys |
| `notifications.tsv` | Notices sent to customers |
| `activity.tsv` | Ticket history: who changed what, and when (only ever added to) |
| `security.tsv` | The setup password's hash and what it locks |
| `counter.tsv` | The next ticket and customer numbers |

The `backups` folder holds the data as it was before each restore, import or
reset, and `weblink` the WebLink files last written. Newer versions add
columns at the end of a file, so files from earlier versions still load.
Each file is saved atomically (written to a temporary file, then renamed),
so a crash never leaves a half-written file. Money is stored as whole pence
or cents, and rates as basis points, with no floating point.

### Layout

```
src/core/        wtcore library: the data model, storage and every feature,
                 printing (HTML pages and ESC/POS slips), WebLink and FTP,
                 import from WorkTracer
src/cli/         bookr-cli, the command line
src/gui/         Bookr.exe (Win32: theme.c is dark mode, compat.c the
                 Windows 7 fallbacks, lan_*.c the network ticket view,
                 update.c the updater, lang.c the language menu)
lang/            the translations: one English<TAB>translation file each,
                 built into Bookr.exe
tools/           lang_keys.pl lists the texts to translate, lang_check.pl
                 checks the lang files, android_strings.pl writes the
                 app's strings.xml files, build_pdf.sh makes the PDF
                 manual, release.sh makes and publishes a release
android/         the Android app (Kotlin)
weblink/         the WebLink PHP pages
tests/           unit tests (wt_tests)
docs/manual/     the user manual (HTML)
docs/manual-src/ the manual's sources and the PDF build
res/             the program icon and the README banner
```
