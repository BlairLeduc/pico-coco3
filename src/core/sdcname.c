/* sdcname.c — the names on the CoCo SDC's card (sdcname.h). */

#include "sdcname.h"

#include <string.h>

static uint8_t upper(char c) {
    return (uint8_t)(c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c);
}

/* What FAT, or a path, keeps for itself. A byte past ASCII is refused:
 * the card's code page is not the guest's. */
static bool plain(char c) {
    return (uint8_t)c > 0x20u && (uint8_t)c < 0x7Fu && !strchr("\"*+,/:;<=>?[\\]|", c);
}

/* A path's component as software sends one from a listing's record, made
 * the usual one in out: eleven characters, the name and the extension
 * padded and no dot, or a dot and an extension padded (design.md §7).
 * Its length, or 0 if it is neither. */
static size_t unpad(const char *p, size_t len, char out[13]) {
    size_t end = len, stem;
    const char *dot = memchr(p, '.', len);
    while (end && p[end - 1u] == ' ') end--;
    if (dot) {
        if (end == len || end > 12u) return 0;
        /* No extension, so no dot; but `.` and `..` are all dots. */
        if (dot != p && dot == p + end - 1u) end--;
        memcpy(out, p, end);
        return end;
    }
    if (len != 11u) return 0;
    for (stem = end < 8u ? end : 8u; stem && p[stem - 1u] == ' ';) stem--;
    size_t ext = end > 8u ? end - 8u : 0u;
    /* A space inside a part is no padding. */
    if (!stem || memchr(p, ' ', stem) || memchr(p + 8, ' ', ext) || memchr(p, '*', len)) return 0;
    memcpy(out, p, stem);
    if (!ext) return stem;
    out[stem] = '.';
    memcpy(out + stem + 1u, p + 8, ext);
    return stem + 1u + ext;
}

bool sdc_path(const char *cwd, const char *p, char *out, size_t cap) {
    size_t n = 0;
    if (!cap) return false;
    out[0] = 0;
    if (*p != '/') {
        n = strlen(cwd);
        if (n >= cap) return false;
        memcpy(out, cwd, n + 1u);
    }
    while (*p) {
        while (*p == '/') p++;
        size_t len = 0;
        while (p[len] && p[len] != '/') len++;
        if (len == 0) break;
        const char *next = p + len;
        char usual[13];
        size_t n83 = unpad(p, len, usual);
        if (n83) p = usual, len = n83;
        if (len == 2 && p[0] == '.' && p[1] == '.') {
            if (n == 0) return false;
            while (n && out[n - 1u] != '/') n--;
            if (n) n--;
            out[n] = 0;
        } else if (!(len == 1 && p[0] == '.')) {
            for (size_t i = 0; i < len; i++)
                if (!plain(p[i]) && p[i] != '*' && p[i] != '?' && p[i] != ' ') return false;
            if (n + (n ? 1u : 0u) + len >= cap) return false;
            if (n) out[n++] = '/';
            memcpy(out + n, p, len);
            n += len;
            out[n] = 0;
        }
        p = next;
    }
    return true;
}

static bool part(const char *s, size_t len, uint8_t *out, size_t room, bool wild) {
    memset(out, ' ', room);
    for (size_t i = 0; i < len; i++) {
        if (wild && s[i] == '*') {
            if (i > room) return false;
            memset(out + i, '?', room - i);
            return true;
        }
        if (i >= room) return false;
        if (!plain(s[i]) && !(wild && s[i] == '?')) return false;
        out[i] = upper(s[i]);
    }
    return true;
}

bool sdc_name83(const char *name, uint8_t out[11]) {
    const char *dot = strrchr(name, '.');
    size_t stem = dot ? (size_t)(dot - name) : strlen(name);
    if (!stem || memchr(name, '.', stem)) return false;
    return part(name, stem, out, 8, false) && part(dot ? dot + 1 : "", dot ? strlen(dot + 1) : 0, out + 8, 3, false);
}

bool sdc_pattern(const char *leaf, uint8_t out[11]) {
    const char *dot = strrchr(leaf, '.');
    if (!leaf[0]) leaf = "*";
    size_t stem = dot ? (size_t)(dot - leaf) : strlen(leaf);
    if (memchr(leaf, '.', stem)) return false;
    if (!part(leaf, stem, out, 8, true)) return false;
    if (dot) return part(dot + 1, strlen(dot + 1), out + 8, 3, true);
    memset(out + 8, '?', 3);
    return true;
}

bool sdc_match(const uint8_t pat[11], const uint8_t name[11]) {
    for (unsigned i = 0; i < 11u; i++)
        if (pat[i] != '?' && pat[i] != name[i]) return false;
    return true;
}

bool sdc_wild(const char *leaf) {
    return strpbrk(leaf, "*?") != NULL;
}

char sdc_startup(char **at, char **value) {
    char *p = *at;
    while (*p) {
        char *line = p;
        p += strcspn(p, "\r\n");
        if (*p) *p++ = 0;
        while (*line == ' ' || *line == '\t') line++;
        char key = (char)upper(*line);
        if (key != '0' && key != '1' && key != 'D') continue;
        line++;
        while (*line == ' ' || *line == '\t') line++;
        if (*line != '=') continue;
        line++;
        while (*line == ' ' || *line == '\t') line++;
        for (size_t n = strlen(line); n && (line[n - 1u] == ' ' || line[n - 1u] == '\t');) line[--n] = 0;
        *at = p;
        *value = line;
        return key;
    }
    *at = p;
    return 0;
}
