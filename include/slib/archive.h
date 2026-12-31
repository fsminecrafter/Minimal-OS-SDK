#ifndef SLIB_ARCHIVE_H
#define SLIB_ARCHIVE_H

/*
 * archive.slib - zip, tar and gzip files.
 *
 *     #include <slib/archive.h>
 *
 *     const char* error;
 *     archive_t* zip = archive_open("0:/users/me/photos.zip", &error);
 *     if (!zip) { puts(error); return 1; }
 *     for (int i = 0; i < archive_count(zip); i++) puts(archive_entry(zip, i)->name);
 *     archive_extract_all(zip, "0:/users/me/photos", NULL, NULL, &error);
 *     archive_close(zip);
 *
 *     archive_writer_t* new_zip = archive_create("0:/users/me/notes.zip", &error);
 *     archive_add(new_zip, "0:/users/me/Documents", "Documents", &error);
 *     archive_finish(new_zip, &error);
 *
 * Opens .zip, .tar, .tar.gz (.tgz) and .gz, whatever the name says. Makes .zip.
 * Names in an archive never lead out of the folder it is unpacked to.
 *
 * `error` can be NULL. When a call fails it is set to a sentence to show.
 */

#include <stddef.h>
#include <stdint.h>
#include "../slib.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct archive archive_t;
typedef struct archive_writer archive_writer_t;

typedef struct {
    const char* name;           /* "photos/cat.jpg", folders without a / at the end */
    int folder;                 /* 1 for a folder */
    uint64_t size;              /* unpacked */
    uint64_t packed;            /* in the archive */
    int64_t modified;           /* seconds since 1970, 0 when it doesn't say */
} archive_entry_t;

archive_t* archive_open(const char* path, const char** error);
void archive_close(archive_t* archive);
/* "zip", "tar" or "gzip" */
const char* archive_kind(const archive_t* archive);
int archive_count(const archive_t* archive);
/* NULL when there is no such entry. Valid until archive_close(). */
const archive_entry_t* archive_entry(const archive_t* archive, int index);
/* The number of a name, or -1. */
int archive_find(const archive_t* archive, const char* name);

/* An entry unpacked into memory, with a 0 byte after it. Free it with
 * archive_free_data(). */
void* archive_read(archive_t* archive, int index, size_t* size, const char** error);
/* An entry unpacked to a file (its folders are made). 1 when it worked. */
int archive_extract(archive_t* archive, int index, const char* path, const char** error);
/* Everything, into a folder. `progress` can be NULL; it is told before each
 * entry, and stops the work by giving 0. */
typedef int (*archive_progress_t)(void* data, int done, int total, const char* name);
int archive_extract_all(archive_t* archive, const char* folder, archive_progress_t progress, void* data, const char** error);

/* A new .zip. It gets its name when archive_finish() gives 1. */
archive_writer_t* archive_create(const char* path, const char** error);
/* Adds a file, or a folder with everything in it, as `name`. */
int archive_add(archive_writer_t* writer, const char* path, const char* name, const char** error);
int archive_add_data(archive_writer_t* writer, const char* name, const void* data, size_t size, const char** error);
/* `progress` is told each file, with a total of 0, and stops it by giving 0. */
void archive_watch(archive_writer_t* writer, archive_progress_t progress, void* data);
/* Both of these end the writer. */
int archive_finish(archive_writer_t* writer, const char** error);
void archive_cancel(archive_writer_t* writer);

/* gzip in memory. Free the result with archive_free_data(). */
void* archive_gzip(const void* data, size_t size, size_t* packed_size, const char** error);
void* archive_gunzip(const void* data, size_t size, size_t* unpacked_size, const char** error);
void archive_free_data(void* data);

MOS_SLIB_IMPORT(archive, archive_open);
MOS_SLIB_IMPORT(archive, archive_close);
MOS_SLIB_IMPORT(archive, archive_kind);
MOS_SLIB_IMPORT(archive, archive_count);
MOS_SLIB_IMPORT(archive, archive_entry);
MOS_SLIB_IMPORT(archive, archive_find);
MOS_SLIB_IMPORT(archive, archive_read);
MOS_SLIB_IMPORT(archive, archive_extract);
MOS_SLIB_IMPORT(archive, archive_extract_all);
MOS_SLIB_IMPORT(archive, archive_create);
MOS_SLIB_IMPORT(archive, archive_add);
MOS_SLIB_IMPORT(archive, archive_add_data);
MOS_SLIB_IMPORT(archive, archive_watch);
MOS_SLIB_IMPORT(archive, archive_finish);
MOS_SLIB_IMPORT(archive, archive_cancel);
MOS_SLIB_IMPORT(archive, archive_gzip);
MOS_SLIB_IMPORT(archive, archive_gunzip);
MOS_SLIB_IMPORT(archive, archive_free_data);

#ifdef __cplusplus
}
#endif

#endif
