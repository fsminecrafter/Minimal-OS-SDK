#ifndef SLIB_HTTP_H
#define SLIB_HTTP_H

/*
 * http.slib - web requests, http and https.
 *
 *     #include <slib/http.h>
 *
 *     const char* error;
 *     http_response_t* r = http_get("https://example.com/data.json", &error);
 *     if (!r) puts(error);          // no answer at all
 *     else if (r->status != 200) puts("not there");
 *     else puts(r->body);
 *     http_free(r);
 *
 *     http_download("https://example.com/big.zip", "0:/users/me/big.zip", NULL, NULL, &error);
 *
 * Calls wait until they are done; use a thread (thread.h) to go on meanwhile.
 * Certificates are checked, redirects followed, gzip unpacked.
 *
 * `error` can be NULL. When a call fails it is set to a sentence to show.
 */

#include <stddef.h>
#include <stdint.h>
#include "../slib.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int status;                 /* 200, 404 ... */
    char* body;                 /* with a 0 byte after it */
    size_t size;
    char type[128];             /* "text/html; charset=utf-8" */
    char url[2048];             /* where it came from after redirects */
    char* headers;              /* all of them, as they came */
} http_response_t;

/* Told as data comes in; `total` is 0 when the server didn't say. Giving 0
 * stops the request. */
typedef int (*http_progress_t)(void* data, uint64_t done, uint64_t total);

typedef struct {
    const char* method;         /* NULL: GET, or POST with a body */
    const char* url;
    const char* headers;        /* "Name: value\r\n" for each, or NULL */
    const void* body;
    size_t body_size;
    uint32_t timeout_ms;        /* without any data; 0: 15 seconds */
    size_t max_size;            /* of the answer; 0: 64 MB (a file: no limit) */
    const char* save_to;        /* a file for the answer when its status is 200 */
    http_progress_t progress;
    void* progress_data;
} http_request_t;

http_response_t* http_get(const char* url, const char** error);
/* `type` is that of the data: "application/json" ... */
http_response_t* http_post(const char* url, const char* type, const void* data, size_t size, const char** error);
/* Straight to a file. 1 when all of it is there. */
int http_download(const char* url, const char* path, http_progress_t progress, void* data, const char** error);
/* Everything there is to choose. Set the rest of the struct to 0. */
http_response_t* http_send(const http_request_t* request, const char** error);
void http_free(http_response_t* response);

/* A header of the answer copied to `out`; 0 when it has none by that name. */
int http_header(const http_response_t* response, const char* name, char* out, size_t out_size);
/* Text made fit for an address ("a b" -> "a%20b"). 0 when it is too long. */
int http_escape(const char* text, char* out, size_t out_size);

MOS_SLIB_IMPORT(http, http_get);
MOS_SLIB_IMPORT(http, http_post);
MOS_SLIB_IMPORT(http, http_download);
MOS_SLIB_IMPORT(http, http_send);
MOS_SLIB_IMPORT(http, http_free);
MOS_SLIB_IMPORT(http, http_header);
MOS_SLIB_IMPORT(http, http_escape);

#ifdef __cplusplus
}
#endif

#endif
