cmake_minimum_required(VERSION 3.16)
project(Bookr VERSION 0.17.0 LANGUAGES C)

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

if(MSVC)
    add_compile_options(/W4 /permissive- /utf-8)
    add_compile_definitions(_CRT_SECURE_NO_WARNINGS)
else()
    add_compile_options(-Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wno-sign-conversion)
endif()

add_library(wtcore STATIC
    src/core/strutil.c
    src/core/money.c
    src/core/date.c
    src/core/fsutil.c
    src/core/tsv.c
    src/core/customer.c
    src/core/ticket.c
    src/core/stock.c
    src/core/db.c
    src/core/numbering.c
    src/core/weblink.c
    src/core/invoice.c
    src/core/receipt.c
    src/core/quote.c
    src/core/order.c
    src/core/db_orders.c
    src/core/sched.c
    src/core/db_sched.c
    src/core/contract.c
    src/core/db_contracts.c
    src/core/report.c
    src/core/timeclock.c
    src/core/db_timeclock.c
    src/core/sha256.c
    src/core/security.c
    src/core/db_security.c
    src/core/backup.c
    src/core/notify.c
    src/core/db_notify.c
    src/core/layby.c
    src/core/db_layby.c
    src/core/import_old.c
    src/core/db_reset.c
    src/core/smtp.c
    src/core/publish.c
)
target_include_directories(wtcore PUBLIC src/core)
if(WIN32)
    target_link_libraries(wtcore PUBLIC winspool bcrypt ws2_32 secur32 crypt32 wininet) # raw printing to receipt printers
endif()

add_executable(bookr-cli src/cli/main.c src/cli/args.c src/cli/bookr-cli.rc)
target_link_libraries(bookr-cli PRIVATE wtcore)

enable_testing()
add_executable(wt_tests tests/test_main.c)
target_link_libraries(wt_tests PRIVATE wtcore)
add_test(NAME wt_tests COMMAND wt_tests)
if(WIN32)
    target_link_libraries(bookr-cli PRIVATE shell32) # CommandLineToArgvW
endif()

# Windows GUI (Bookr.exe): Win32 + common controls, no other dependencies.
if(WIN32)
    enable_language(RC)
    add_executable(bookr WIN32
        src/gui/main.c
        src/gui/app.c
        src/gui/ui.c
        src/gui/dlg_ticket.c
        src/gui/dlg_misc.c
        src/gui/dlg_sell.c
        src/gui/dlg_tickets.c
        src/gui/dlg_accounts.c
        src/gui/print.c
        src/gui/home.c
        src/gui/toolbar.c
        src/gui/dlg_lists.c
        src/gui/dlg_orders.c
        src/gui/dlg_sched.c
        src/gui/dlg_contracts.c
        src/gui/dlg_reports.c
        src/gui/dlg_timeclock.c
        src/gui/dlg_password.c
        src/gui/dlg_backup.c
        src/gui/dlg_notify.c
        src/gui/dlg_weblink.c
        src/gui/dlg_layby.c
        src/gui/dlg_import.c
        src/gui/compat.c
        src/gui/theme.c
        src/gui/bookr.rc
    )
    set_target_properties(bookr PROPERTIES OUTPUT_NAME Bookr)
    target_include_directories(bookr PRIVATE src/gui)
    target_compile_definitions(bookr PRIVATE UNICODE _UNICODE)
    target_link_libraries(bookr PRIVATE wtcore comctl32 shell32 ole32 advapi32 comdlg32 winspool uxtheme)
    if(MSVC)
        # bookr.rc embeds its own manifest (common controls v6, per-monitor DPI)
        target_link_options(bookr PRIVATE /MANIFEST:NO)
    else()
        target_link_options(bookr PRIVATE -municode) # wWinMain entry point
    endif()
endif()

# bookr-web: the whole program as web pages, from the same data folder
if(WIN32)
    file(GLOB WEB_SOURCES src/web/*.c)
    add_executable(bookr-web ${WEB_SOURCES} src/web/bookr-web.rc)
    target_include_directories(bookr-web PRIVATE src/web)
    target_link_libraries(bookr-web PRIVATE wtcore ws2_32 bcrypt shell32 winspool)
endif()
