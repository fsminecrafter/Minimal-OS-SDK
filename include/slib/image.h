#ifndef SLIB_IMAGE_H
#define SLIB_IMAGE_H

/*
 * image.slib - pictures.
 *
 *     #include <slib/image.h>
 *
 *     const char* error;
 *     image_t* cat = image_load("0:/users/me/Pictures/cat.jpg", &error);
 *     if (!cat) { puts(error); return 1; }
 *     image_t* small = image_resize(cat, 320, 240);
 *     image_save(small, "0:/users/me/Pictures/small.png", &error);
 *     image_free(small);
 *     image_free(cat);
 *
 * Opens PNG, JPEG, GIF (its first picture), BMP and Minimal-OS's IMG, and
 * turns photos upright. Saves PNG, BMP and IMG.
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
    int width, height;
    int has_alpha;              /* 1: some pixels may be see-through */
    uint32_t* pixels;           /* width * height times 0xAARRGGBB, from the top left */
} image_t;

image_t* image_load(const char* path, const char** error);
/* The same from memory. */
image_t* image_decode(const void* data, size_t size, const char** error);
/* A new, see-through picture. */
image_t* image_new(int width, int height);
void image_free(image_t* image);

/* The picture in another size, smoothly. NULL when there is no memory. */
image_t* image_resize(const image_t* image, int width, int height);

/* The name says the format: .png, .bmp or .img. 1 when it was saved. */
int image_save(const image_t* image, const char* path, const char** error);
/* A .png in memory. Free it with image_free_data(). */
void* image_encode_png(const image_t* image, size_t* size, const char** error);
void image_free_data(void* data);

/* 1 when image_load() knows the format of a file with this name. */
int image_known_name(const char* path);

MOS_SLIB_IMPORT(image, image_load);
MOS_SLIB_IMPORT(image, image_decode);
MOS_SLIB_IMPORT(image, image_new);
MOS_SLIB_IMPORT(image, image_free);
MOS_SLIB_IMPORT(image, image_resize);
MOS_SLIB_IMPORT(image, image_save);
MOS_SLIB_IMPORT(image, image_encode_png);
MOS_SLIB_IMPORT(image, image_free_data);
MOS_SLIB_IMPORT(image, image_known_name);

#ifdef __cplusplus
}
#endif

#endif
