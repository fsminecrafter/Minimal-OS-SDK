#ifndef SLIB_CONFIG_H
#define SLIB_CONFIG_H

/*
 * config.slib - keeps a program's settings.
 *
 *     #include <slib/config.h>
 *
 *     config_t* c = config_open("mygame");
 *     int volume = config_int(c, "volume", 80);
 *     config_set_int(c, "volume", 60);
 *     config_save(c, NULL);
 *     config_close(c);
 *
 * They are lines like `volume = 60` in 0:/settings/mygame.conf, so they can be
 * changed in Code too; comments (#) and the order of the lines stay.
 */

#include <stddef.h>
#include <stdint.h>
#include "../slib.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct config config_t;

/* The settings of a program, by its name, or of a file, by its path. It need
 * not exist yet. NULL only when there is no memory. */
config_t* config_open(const char* name);
void config_close(config_t* config);

/* `otherwise` is what you get when the key is not there. */
const char* config_get(const config_t* config, const char* key, const char* otherwise);
int64_t config_int(const config_t* config, const char* key, int64_t otherwise);
int config_bool(const config_t* config, const char* key, int otherwise);    /* yes, no, true, false, on, off, 1, 0 */

/* Keys are letters, digits and . _ - ; 1 when it was set. */
int config_set(config_t* config, const char* key, const char* value);
int config_set_int(config_t* config, const char* key, int64_t value);
int config_set_bool(config_t* config, const char* key, int on);
void config_remove(config_t* config, const char* key);

/* Writes the file. 1 when it worked; else *error (can be NULL) says why. */
int config_save(config_t* config, const char** error);

MOS_SLIB_IMPORT(config, config_open);
MOS_SLIB_IMPORT(config, config_close);
MOS_SLIB_IMPORT(config, config_get);
MOS_SLIB_IMPORT(config, config_int);
MOS_SLIB_IMPORT(config, config_bool);
MOS_SLIB_IMPORT(config, config_set);
MOS_SLIB_IMPORT(config, config_set_int);
MOS_SLIB_IMPORT(config, config_set_bool);
MOS_SLIB_IMPORT(config, config_remove);
MOS_SLIB_IMPORT(config, config_save);

#ifdef __cplusplus
}
#endif

#endif
