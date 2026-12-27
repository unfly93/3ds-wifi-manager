/*
 * Lightweight single-file JSON parser & serializer (cJSON-compatible API)
 * Preserves raw UTF-8 strings cleanly for 3DS Wi-Fi Manager.
 */
#ifndef CJSON_H
#define CJSON_H

#include <stddef.h>
#include <stdbool.h>

#define cJSON_Invalid (0)
#define cJSON_False   (1 << 0)
#define cJSON_True    (1 << 1)
#define cJSON_NULL    (1 << 2)
#define cJSON_Number  (1 << 3)
#define cJSON_String  (1 << 4)
#define cJSON_Array   (1 << 5)
#define cJSON_Object  (1 << 6)

typedef struct cJSON {
    struct cJSON *next;
    struct cJSON *prev;
    struct cJSON *child;
    int           type;
    char         *valuestring;
    int           valueint;
    double        valuedouble;
    char         *string;
} cJSON;

cJSON *cJSON_Parse(const char *value);
char  *cJSON_Print(const cJSON *item);
void   cJSON_Delete(cJSON *item);

int    cJSON_GetArraySize(const cJSON *array);
cJSON *cJSON_GetArrayItem(const cJSON *array, int index);
cJSON *cJSON_GetObjectItem(const cJSON *object, const char *string);

bool   cJSON_IsBool(const cJSON *item);
bool   cJSON_IsTrue(const cJSON *item);
bool   cJSON_IsNumber(const cJSON *item);
bool   cJSON_IsString(const cJSON *item);
bool   cJSON_IsArray(const cJSON *item);
bool   cJSON_IsObject(const cJSON *item);

cJSON *cJSON_CreateObject(void);
cJSON *cJSON_CreateArray(void);
cJSON *cJSON_CreateString(const char *string);
cJSON *cJSON_CreateNumber(double num);
cJSON *cJSON_CreateBool(bool boolean);

bool   cJSON_AddItemToArray(cJSON *array, cJSON *item);
bool   cJSON_AddItemToObject(cJSON *object, const char *string, cJSON *item);

cJSON *cJSON_AddStringToObject(cJSON *object, const char *name, const char *string);
cJSON *cJSON_AddNumberToObject(cJSON *object, const char *name, double number);
cJSON *cJSON_AddBoolToObject(cJSON *object, const char *name, bool boolean);

#define cJSON_ArrayForEach(element, array) \
    for (cJSON *element = ((array) != NULL) ? (array)->child : NULL; \
         element != NULL; element = element->next)

#endif /* CJSON_H */
