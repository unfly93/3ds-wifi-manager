#include "cJSON.h"
#include <ctype.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CJSON_MAX_DEPTH 32

typedef struct {
    const char *src;
    size_t      pos;
    int         depth;
} ParseState;

typedef struct {
    char  *buf;
    size_t len;
    size_t cap;
    bool   oom;
} StrBuf;

static char *cjson_strdup(const char *s) {
    if (!s) return NULL;
    size_t n = strlen(s);
    char *copy = (char *)malloc(n + 1);
    if (!copy) return NULL;
    memcpy(copy, s, n + 1);
    return copy;
}

static cJSON *cjson_new(int type) {
    cJSON *node = (cJSON *)calloc(1, sizeof(cJSON));
    if (node) node->type = type;
    return node;
}

static void sb_init(StrBuf *sb, size_t initial_cap) {
    sb->buf = (char *)malloc(initial_cap);
    sb->len = 0;
    sb->cap = sb->buf ? initial_cap : 0;
    sb->oom = (sb->buf == NULL);
    if (sb->buf) sb->buf[0] = '\0';
}

static void sb_reserve(StrBuf *sb, size_t extra) {
    if (sb->oom) return;
    if (sb->len + extra + 1 <= sb->cap) return;
    size_t new_cap = sb->cap ? sb->cap * 2 : 256;
    while (new_cap < sb->len + extra + 1) {
        new_cap *= 2;
    }
    char *nb = (char *)realloc(sb->buf, new_cap);
    if (!nb) {
        sb->oom = true;
        return;
    }
    sb->buf = nb;
    sb->cap = new_cap;
}

static void sb_putc(StrBuf *sb, char c) {
    sb_reserve(sb, 1);
    if (sb->oom) return;
    sb->buf[sb->len++] = c;
    sb->buf[sb->len]   = '\0';
}

static void sb_puts(StrBuf *sb, const char *s) {
    size_t n = strlen(s);
    sb_reserve(sb, n);
    if (sb->oom) return;
    memcpy(sb->buf + sb->len, s, n);
    sb->len += n;
    sb->buf[sb->len] = '\0';
}

static void sb_append_utf8(StrBuf *sb, uint32_t cp) {
    if (cp <= 0x7FU) {
        sb_putc(sb, (char)cp);
    } else if (cp <= 0x7FFU) {
        sb_putc(sb, (char)(0xC0U | (cp >> 6)));
        sb_putc(sb, (char)(0x80U | (cp & 0x3FU)));
    } else if (cp <= 0xFFFFU) {
        sb_putc(sb, (char)(0xE0U | (cp >> 12)));
        sb_putc(sb, (char)(0x80U | ((cp >> 6) & 0x3FU)));
        sb_putc(sb, (char)(0x80U | (cp & 0x3FU)));
    } else if (cp <= 0x10FFFFU) {
        sb_putc(sb, (char)(0xF0U | (cp >> 18)));
        sb_putc(sb, (char)(0x80U | ((cp >> 12) & 0x3FU)));
        sb_putc(sb, (char)(0x80U | ((cp >> 6) & 0x3FU)));
        sb_putc(sb, (char)(0x80U | (cp & 0x3FU)));
    }
}

static void skip_ws(ParseState *st) {
    while (st->src[st->pos] != '\0' && (unsigned char)st->src[st->pos] <= 0x20U) {
        st->pos++;
    }
}

static int parse_hex4(const char *p, uint32_t *out) {
    uint32_t v = 0;
    for (int i = 0; i < 4; i++) {
        char c = p[i];
        v <<= 4;
        if (c >= '0' && c <= '9') v |= (uint32_t)(c - '0');
        else if (c >= 'a' && c <= 'f') v |= (uint32_t)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') v |= (uint32_t)(c - 'A' + 10);
        else return 0;
    }
    *out = v;
    return 1;
}

static char *parse_string_raw(ParseState *st) {
    if (st->src[st->pos] != '"') return NULL;
    st->pos++;

    StrBuf sb;
    sb_init(&sb, 64);

    while (st->src[st->pos] != '\0') {
        unsigned char c = (unsigned char)st->src[st->pos++];
        if (c == '"') {
            if (sb.oom) {
                free(sb.buf);
                return NULL;
            }
            return sb.buf;
        }
        if (c < 0x20U) {
            free(sb.buf);
            return NULL;
        }
        if (c == '\\') {
            char esc = st->src[st->pos++];
            switch (esc) {
                case '"':  sb_putc(&sb, '"');  break;
                case '\\': sb_putc(&sb, '\\'); break;
                case '/':  sb_putc(&sb, '/');  break;
                case 'b':  sb_putc(&sb, '\b'); break;
                case 'f':  sb_putc(&sb, '\f'); break;
                case 'n':  sb_putc(&sb, '\n'); break;
                case 'r':  sb_putc(&sb, '\r'); break;
                case 't':  sb_putc(&sb, '\t'); break;
                case 'u': {
                    uint32_t u1 = 0;
                    if (!parse_hex4(st->src + st->pos, &u1)) {
                        free(sb.buf);
                        return NULL;
                    }
                    st->pos += 4;
                    if (u1 >= 0xD800U && u1 <= 0xDBFFU) {
                        uint32_t u2 = 0;
                        if (st->src[st->pos] == '\\' && st->src[st->pos + 1] == 'u' &&
                            parse_hex4(st->src + st->pos + 2, &u2) &&
                            u2 >= 0xDC00U && u2 <= 0xDFFFU) {
                            st->pos += 6;
                            uint32_t cp = 0x10000U + (((u1 - 0xD800U) << 10) | (u2 - 0xDC00U));
                            sb_append_utf8(&sb, cp);
                        } else {
                            free(sb.buf);
                            return NULL;
                        }
                    } else {
                        sb_append_utf8(&sb, u1);
                    }
                    break;
                }
                default:
                    free(sb.buf);
                    return NULL;
            }
        } else {
            /* Raw UTF-8 bytes (>= 0x80) and printable ASCII are preserved verbatim. */
            sb_putc(&sb, (char)c);
        }
    }

    free(sb.buf);
    return NULL;
}

static cJSON *parse_value(ParseState *st);

static cJSON *parse_number(ParseState *st) {
    const char *start = st->src + st->pos;
    char *end = NULL;
    double val = strtod(start, &end);
    if (end == start) return NULL;
    st->pos = (size_t)(end - st->src);

    cJSON *item = cjson_new(cJSON_Number);
    if (!item) return NULL;
    item->valuedouble = val;
    item->valueint    = (int)val;
    return item;
}

static cJSON *parse_array(ParseState *st) {
    if (st->depth >= CJSON_MAX_DEPTH) return NULL;
    st->depth++;
    st->pos++; /* skip '[' */
    skip_ws(st);

    cJSON *arr = cjson_new(cJSON_Array);
    if (!arr) {
        st->depth--;
        return NULL;
    }

    if (st->src[st->pos] == ']') {
        st->pos++;
        st->depth--;
        return arr;
    }

    while (1) {
        skip_ws(st);
        cJSON *elem = parse_value(st);
        if (!elem) {
            cJSON_Delete(arr);
            st->depth--;
            return NULL;
        }
        cJSON_AddItemToArray(arr, elem);
        skip_ws(st);
        if (st->src[st->pos] == ',') {
            st->pos++;
            continue;
        }
        if (st->src[st->pos] == ']') {
            st->pos++;
            break;
        }
        cJSON_Delete(arr);
        st->depth--;
        return NULL;
    }

    st->depth--;
    return arr;
}

static cJSON *parse_object(ParseState *st) {
    if (st->depth >= CJSON_MAX_DEPTH) return NULL;
    st->depth++;
    st->pos++; /* skip '{' */
    skip_ws(st);

    cJSON *obj = cjson_new(cJSON_Object);
    if (!obj) {
        st->depth--;
        return NULL;
    }

    if (st->src[st->pos] == '}') {
        st->pos++;
        st->depth--;
        return obj;
    }

    while (1) {
        skip_ws(st);
        char *key = parse_string_raw(st);
        if (!key) {
            cJSON_Delete(obj);
            st->depth--;
            return NULL;
        }
        skip_ws(st);
        if (st->src[st->pos] != ':') {
            free(key);
            cJSON_Delete(obj);
            st->depth--;
            return NULL;
        }
        st->pos++;
        skip_ws(st);
        cJSON *val = parse_value(st);
        if (!val) {
            free(key);
            cJSON_Delete(obj);
            st->depth--;
            return NULL;
        }
        val->string = key;
        cJSON_AddItemToArray(obj, val);

        skip_ws(st);
        if (st->src[st->pos] == ',') {
            st->pos++;
            continue;
        }
        if (st->src[st->pos] == '}') {
            st->pos++;
            break;
        }
        cJSON_Delete(obj);
        st->depth--;
        return NULL;
    }

    st->depth--;
    return obj;
}

static cJSON *parse_value(ParseState *st) {
    skip_ws(st);
    const char *p = st->src + st->pos;
    if (*p == '\0') return NULL;

    if (strncmp(p, "null", 4) == 0) {
        st->pos += 4;
        return cjson_new(cJSON_NULL);
    }
    if (strncmp(p, "false", 5) == 0) {
        st->pos += 5;
        return cjson_new(cJSON_False);
    }
    if (strncmp(p, "true", 4) == 0) {
        st->pos += 4;
        return cjson_new(cJSON_True);
    }
    if (*p == '"') {
        char *s = parse_string_raw(st);
        if (!s) return NULL;
        cJSON *item = cjson_new(cJSON_String);
        if (!item) {
            free(s);
            return NULL;
        }
        item->valuestring = s;
        return item;
    }
    if (*p == '-' || (*p >= '0' && *p <= '9')) {
        return parse_number(st);
    }
    if (*p == '[') {
        return parse_array(st);
    }
    if (*p == '{') {
        return parse_object(st);
    }
    return NULL;
}

cJSON *cJSON_Parse(const char *value) {
    if (!value) return NULL;
    /* Skip UTF-8 BOM if present (e.g. files edited on Windows Notepad). */
    if ((unsigned char)value[0] == 0xEF &&
        (unsigned char)value[1] == 0xBB &&
        (unsigned char)value[2] == 0xBF) {
        value += 3;
    }
    ParseState st = { .src = value, .pos = 0, .depth = 0 };
    cJSON *root = parse_value(&st);
    if (!root) return NULL;
    skip_ws(&st);
    if (st.src[st.pos] != '\0') {
        cJSON_Delete(root);
        return NULL;
    }
    return root;
}

static void print_string(StrBuf *sb, const char *s) {
    sb_putc(sb, '"');
    if (s) {
        for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
            unsigned char c = *p;
            switch (c) {
                case '"':  sb_puts(sb, "\\\""); break;
                case '\\': sb_puts(sb, "\\\\"); break;
                case '\b': sb_puts(sb, "\\b");  break;
                case '\f': sb_puts(sb, "\\f");  break;
                case '\n': sb_puts(sb, "\\n");  break;
                case '\r': sb_puts(sb, "\\r");  break;
                case '\t': sb_puts(sb, "\\t");  break;
                default:
                    if (c < 0x20U) {
                        char esc[8];
                        snprintf(esc, sizeof(esc), "\\u%04x", (unsigned)c);
                        sb_puts(sb, esc);
                    } else {
                        /* Emit UTF-8 bytes directly so JSON stays readable. */
                        sb_putc(sb, (char)c);
                    }
                    break;
            }
        }
    }
    sb_putc(sb, '"');
}

static void print_indent(StrBuf *sb, int depth) {
    for (int i = 0; i < depth; i++) {
        sb_puts(sb, "  ");
    }
}

static void print_value(StrBuf *sb, const cJSON *item, int depth) {
    if (!item) {
        sb_puts(sb, "null");
        return;
    }

    switch (item->type) {
        case cJSON_NULL:
            sb_puts(sb, "null");
            break;
        case cJSON_False:
            sb_puts(sb, "false");
            break;
        case cJSON_True:
            sb_puts(sb, "true");
            break;
        case cJSON_Number: {
            char num[64];
            double d = item->valuedouble;
            if (fabs(d - (double)item->valueint) <= 1e-9 && d >= -2147483648.0 && d <= 2147483647.0) {
                snprintf(num, sizeof(num), "%d", item->valueint);
            } else {
                snprintf(num, sizeof(num), "%.15g", d);
            }
            sb_puts(sb, num);
            break;
        }
        case cJSON_String:
            print_string(sb, item->valuestring);
            break;
        case cJSON_Array:
            sb_putc(sb, '[');
            if (item->child) {
                sb_putc(sb, '\n');
                for (const cJSON *c = item->child; c; c = c->next) {
                    print_indent(sb, depth + 1);
                    print_value(sb, c, depth + 1);
                    if (c->next) sb_putc(sb, ',');
                    sb_putc(sb, '\n');
                }
                print_indent(sb, depth);
            }
            sb_putc(sb, ']');
            break;
        case cJSON_Object:
            sb_putc(sb, '{');
            if (item->child) {
                sb_putc(sb, '\n');
                for (const cJSON *c = item->child; c; c = c->next) {
                    print_indent(sb, depth + 1);
                    print_string(sb, c->string ? c->string : "");
                    sb_puts(sb, ": ");
                    print_value(sb, c, depth + 1);
                    if (c->next) sb_putc(sb, ',');
                    sb_putc(sb, '\n');
                }
                print_indent(sb, depth);
            }
            sb_putc(sb, '}');
            break;
        default:
            sb_puts(sb, "null");
            break;
    }
}

char *cJSON_Print(const cJSON *item) {
    if (!item) return NULL;
    StrBuf sb;
    sb_init(&sb, 512);
    print_value(&sb, item, 0);
    sb_putc(&sb, '\n');
    if (sb.oom) {
        free(sb.buf);
        return NULL;
    }
    return sb.buf;
}

void cJSON_Delete(cJSON *item) {
    while (item) {
        cJSON *next = item->next;
        if (item->child) cJSON_Delete(item->child);
        free(item->valuestring);
        free(item->string);
        free(item);
        item = next;
    }
}

int cJSON_GetArraySize(const cJSON *array) {
    if (!array) return 0;
    int count = 0;
    for (const cJSON *c = array->child; c; c = c->next) count++;
    return count;
}

cJSON *cJSON_GetArrayItem(const cJSON *array, int index) {
    if (!array || index < 0) return NULL;
    cJSON *c = array->child;
    while (c && index > 0) {
        c = c->next;
        index--;
    }
    return c;
}

cJSON *cJSON_GetObjectItem(const cJSON *object, const char *string) {
    if (!object || !string) return NULL;
    for (cJSON *c = object->child; c; c = c->next) {
        if (c->string && strcmp(c->string, string) == 0) {
            return c;
        }
    }
    return NULL;
}

bool cJSON_IsBool(const cJSON *item) {
    return item && (item->type == cJSON_True || item->type == cJSON_False);
}

bool cJSON_IsTrue(const cJSON *item) {
    return item && item->type == cJSON_True;
}

bool cJSON_IsNumber(const cJSON *item) {
    return item && item->type == cJSON_Number;
}

bool cJSON_IsString(const cJSON *item) {
    return item && item->type == cJSON_String && item->valuestring != NULL;
}

bool cJSON_IsArray(const cJSON *item) {
    return item && item->type == cJSON_Array;
}

bool cJSON_IsObject(const cJSON *item) {
    return item && item->type == cJSON_Object;
}

cJSON *cJSON_CreateObject(void) { return cjson_new(cJSON_Object); }
cJSON *cJSON_CreateArray(void)  { return cjson_new(cJSON_Array); }
cJSON *cJSON_CreateBool(bool b) { return cjson_new(b ? cJSON_True : cJSON_False); }

cJSON *cJSON_CreateNumber(double num) {
    cJSON *item = cjson_new(cJSON_Number);
    if (!item) return NULL;
    item->valuedouble = num;
    item->valueint    = (int)num;
    return item;
}

cJSON *cJSON_CreateString(const char *string) {
    cJSON *item = cjson_new(cJSON_String);
    if (!item) return NULL;
    item->valuestring = cjson_strdup(string ? string : "");
    if (!item->valuestring) {
        free(item);
        return NULL;
    }
    return item;
}

bool cJSON_AddItemToArray(cJSON *array, cJSON *item) {
    if (!array || !item) return false;
    if (!array->child) {
        array->child = item;
        item->prev = NULL;
        item->next = NULL;
    } else {
        cJSON *tail = array->child;
        while (tail->next) tail = tail->next;
        tail->next = item;
        item->prev = tail;
        item->next = NULL;
    }
    return true;
}

bool cJSON_AddItemToObject(cJSON *object, const char *string, cJSON *item) {
    if (!object || !string || !item) return false;
    char *k = cjson_strdup(string);
    if (!k) return false;
    free(item->string);
    item->string = k;
    return cJSON_AddItemToArray(object, item);
}

cJSON *cJSON_AddStringToObject(cJSON *object, const char *name, const char *string) {
    cJSON *item = cJSON_CreateString(string);
    if (!item || !cJSON_AddItemToObject(object, name, item)) {
        cJSON_Delete(item);
        return NULL;
    }
    return item;
}

cJSON *cJSON_AddNumberToObject(cJSON *object, const char *name, double number) {
    cJSON *item = cJSON_CreateNumber(number);
    if (!item || !cJSON_AddItemToObject(object, name, item)) {
        cJSON_Delete(item);
        return NULL;
    }
    return item;
}

cJSON *cJSON_AddBoolToObject(cJSON *object, const char *name, bool boolean) {
    cJSON *item = cJSON_CreateBool(boolean);
    if (!item || !cJSON_AddItemToObject(object, name, item)) {
        cJSON_Delete(item);
        return NULL;
    }
    return item;
}
