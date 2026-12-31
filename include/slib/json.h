#ifndef SLIB_JSON_H
#define SLIB_JSON_H

/*
 * json.slib - read and write JSON.
 *
 *     #include <slib/json.h>
 *
 *     const char* error;
 *     json_t* j = json_parse("{\"name\": \"Ada\", \"scores\": [3, 5]}", &error);
 *     const char* name = json_string(json_get(j, "name"), "nobody");
 *     long first = json_int(json_at(json_get(j, "scores"), 0), 0);
 *     json_free(j);
 *
 *     json_t* o = json_object();
 *     json_set(o, "volume", json_new_int(80));
 *     json_save(o, "0:/users/me/player.json", &error);
 *     json_free(o);
 *
 * What is missing or of another kind gives the value you name ("nobody", 0), so
 * long lines like the ones above need no checks in between: every call takes NULL.
 *
 * `error` can be NULL. When a call fails it is set to a sentence to show, with
 * the line ("Line 3: a , or } is missing."); it stays until the next failure.
 */

#include <stddef.h>
#include <stdint.h>
#include "../slib.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct json json_t;

typedef enum { JSON_MISSING, JSON_NULL, JSON_BOOL, JSON_NUMBER, JSON_STRING, JSON_ARRAY, JSON_OBJECT } json_type_t;

json_t* json_parse(const char* text, const char** error);
json_t* json_parse_data(const void* data, size_t size, const char** error);
json_t* json_load(const char* path, const char** error);
/* Frees it and all that is in it. Only for the outermost value. */
void json_free(json_t* value);

json_type_t json_type(const json_t* value);         /* JSON_MISSING for NULL */
const char* json_string(const json_t* value, const char* otherwise);
double json_number(const json_t* value, double otherwise);
int64_t json_int(const json_t* value, int64_t otherwise);
int json_bool(const json_t* value, int otherwise);

int json_count(const json_t* value);                /* of an array or object, else 0 */
json_t* json_at(const json_t* value, int index);    /* also of an object */
json_t* json_get(const json_t* object, const char* key);
const char* json_key(const json_t* object, int index);

json_t* json_object(void);
json_t* json_array(void);
json_t* json_new_string(const char* text);
json_t* json_new_number(double number);
json_t* json_new_int(int64_t number);
json_t* json_new_bool(int on);
json_t* json_new_null(void);
/* These put `value` in and own it from then on (also when they fail, with
 * 0). json_set() replaces what the key had. */
int json_set(json_t* object, const char* key, json_t* value);
int json_add(json_t* array, json_t* value);
void json_remove(json_t* value, int index);

/* As text: over several lines with `pretty`. Free it with json_free_text(). */
char* json_write(const json_t* value, int pretty);
void json_free_text(char* text);
int json_save(const json_t* value, const char* path, const char** error);

MOS_SLIB_IMPORT(json, json_parse);
MOS_SLIB_IMPORT(json, json_parse_data);
MOS_SLIB_IMPORT(json, json_load);
MOS_SLIB_IMPORT(json, json_free);
MOS_SLIB_IMPORT(json, json_type);
MOS_SLIB_IMPORT(json, json_string);
MOS_SLIB_IMPORT(json, json_number);
MOS_SLIB_IMPORT(json, json_int);
MOS_SLIB_IMPORT(json, json_bool);
MOS_SLIB_IMPORT(json, json_count);
MOS_SLIB_IMPORT(json, json_at);
MOS_SLIB_IMPORT(json, json_get);
MOS_SLIB_IMPORT(json, json_key);
MOS_SLIB_IMPORT(json, json_object);
MOS_SLIB_IMPORT(json, json_array);
MOS_SLIB_IMPORT(json, json_new_string);
MOS_SLIB_IMPORT(json, json_new_number);
MOS_SLIB_IMPORT(json, json_new_int);
MOS_SLIB_IMPORT(json, json_new_bool);
MOS_SLIB_IMPORT(json, json_new_null);
MOS_SLIB_IMPORT(json, json_set);
MOS_SLIB_IMPORT(json, json_add);
MOS_SLIB_IMPORT(json, json_remove);
MOS_SLIB_IMPORT(json, json_write);
MOS_SLIB_IMPORT(json, json_free_text);
MOS_SLIB_IMPORT(json, json_save);

#ifdef __cplusplus
}
#endif

#endif
