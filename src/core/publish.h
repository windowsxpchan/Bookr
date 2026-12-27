/* Bookr - publishing the WebLink files to the shop website by FTP.
 *
 * The FTP account (server, port, user, folder) lives in the shared
 * settings; the password does not: each PC keeps its own copy, encrypted
 * for the Windows user with DPAPI, as for the email password.
 *
 * With ftp_auto on, the programs call wt_weblink_publish_async() after each
 * save: the WebLink files are written into the data folder's "weblink"
 * folder at once, and uploaded in the background. Uploads never run two at
 * a time; changes made during an upload are sent when it ends.
 *
 * Plain FTP (WinINet) sends the password and files unencrypted. With ftp_tls
 * on they go by FTPS instead: encrypted with TLS 1.2, to a server whose
 * certificate is valid for its name. FTPS never falls back to plain FTP. */
#ifndef WT_PUBLISH_H
#define WT_PUBLISH_H

#include "db.h"

#include <stdbool.h>
#include <stddef.h>

/* Upload the files named in files[] from local_dir into remote_dir (may be
 * "", the login folder). Each goes up under a temporary name and is then
 * renamed, so the web pages never read a half-sent file. On failure err
 * gets a readable reason, with the server's reply where there is one. Once all
 * are up, the files named in gone[] are deleted from the server. tls:
 * FTPS (AUTH TLS, or encrypted from the start on port 990). */
wt_status wt_ftp_upload(const char *host, int port, bool tls, const char *user,
                        const char *password, const char *remote_dir, const char *local_dir,
                        const char *const *files, size_t nfiles, const char *const *gone,
                        size_t ngone, char *err, size_t errsize);

/* The FTP password on this PC. Saving "" or NULL removes it. */
wt_status wt_ftp_password_save(const char *pw);
bool wt_ftp_password_load(char *out, size_t size);

/* The folder the WebLink files are written to: <data>/weblink. malloc'd. */
char *wt_weblink_dir(const char *data_dir);

/* Write the WebLink files and upload them now, waiting for the result
 * ("Upload now", the command line). password: NULL for the one saved on this
 * PC. WT_ERR_INVALID: no server is set. */
wt_status wt_weblink_publish(const wt_db *db, const char *password, char *err, size_t errsize);

/* After a save: when ftp_auto is on and a server is set, write the WebLink
 * files and start uploading them in the background. Returns at once. */
void wt_weblink_publish_async(const wt_db *db);

/* Wait up to ms for a background upload to finish (before the program
 * closes). True if none is running. */
bool wt_weblink_publish_wait(unsigned ms);

/* The last background upload, e.g. "Uploaded at 14:32" or "Upload failed
 * at 14:32: ..."; "" before the first. */
void wt_weblink_publish_status(char *out, size_t size);

#endif
