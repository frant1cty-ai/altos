/* contacts.h: the phone's contacts, shared by altos-term (names on the call screen, recent calls and text alerts) and
   altos-texts (the Contacts screen, names in Texts).
   File: CONTACTS_FILE (root, 0600), one contact per line: "NUMBER<TAB>NAME". NUMBER is digits with an optional leading +.
   Only altos-texts writes it (atomically: .new, fsync, rename). Anything read from it is checked again here: a bad line
   is skipped, names lose control, bidi and invisible characters, so a name can never change what the screen shows. */
#ifndef ALTOS_CONTACTS_H
#define ALTOS_CONTACTS_H
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>
#include <fcntl.h>
#include <strings.h>
#include <sys/stat.h>
#ifndef CONTACTS_FILE
#define CONTACTS_FILE "/var/lib/altos/contacts"
#endif
#define CT_MAX 500  /* contacts kept */
#define CT_NAME 64  /* bytes of a name, with the terminating 0 (names are cut at 40 characters) */
#define CT_CHARS 40
#define CT_NUM 24   /* a number: + and up to 20 digits */
#define CT_KEY 24
struct contact { char num[CT_NUM], name[CT_NAME], key[CT_KEY]; };

/* The key two numbers share when they are the same phone: the last 10 digits of a number of 10 digits or more
   (so +1 250 555 0123 and 250 555 0123 match), otherwise the digits as they are. 0 if it is not a number. */
__attribute__((unused)) static int ct_key(const char *num, char *key) {
  const char *d = num + (*num == '+'); size_t n = strlen(d); key[0] = 0;
  if (n < 1 || n > 20 || strspn(d, "0123456789") != n) return 0;
  snprintf(key, CT_KEY, "%s", n >= 10 ? d + n - 10 : d); return 1;
}
/* A number as typed: digits, an optional leading +, and the separators people write ( ) - . and spaces.
   Writes digits only (and the +); 0 if anything else is in it or it has no digits. */
__attribute__((unused)) static int ct_number(const char *in, char *out) {
  int k = 0; out[0] = 0;
  for (const char *c = in; *c; c++) {
    if (*c >= '0' && *c <= '9') { if (k >= CT_NUM - 2) return 0; out[k++] = *c; }
    else if (*c == '+' && !k) { out[k++] = '+'; }
    else if (!strchr("()-. ", *c)) return 0;
  }
  out[k] = 0; return k > (out[0] == '+');
}
static int ct_bad(uint32_t c) { /* what never goes into a name */
  return c < 32 || (c >= 0x7F && c < 0xA0) || c == 0xAD || c == 0x61C || c == 0x115F || c == 0x1160 || c == 0x180E || (c >= 0x200B && c <= 0x200F) ||
         (c >= 0x2028 && c <= 0x202E) || (c >= 0x2060 && c <= 0x206F) || c == 0x3164 || (c >= 0xD800 && c < 0xE000) || (c >= 0xFE00 && c <= 0xFE0F) ||
         c == 0xFEFF || c == 0xFFA0 || (c >= 0xFFF0 && c <= 0xFFFF) || (c >= 0xE0000 && c <= 0xE007F) || c > 0x10FFFF;
}
/* Clean a name: valid UTF-8 only, no bad characters, tabs and runs of spaces become one space, trimmed, at most
   CT_CHARS characters. Returns the number of characters kept (0: nothing usable). */
__attribute__((unused)) static int ct_clean(const char *in, char *out) {
  const uint8_t *p = (const uint8_t *)in; int k = 0, n = 0, sp = 0; out[0] = 0;
  while (*p && n < CT_CHARS) {
    uint32_t c = *p; int m = c < 0x80 ? 0 : (c & 0xE0) == 0xC0 ? 1 : (c & 0xF0) == 0xE0 ? 2 : (c & 0xF8) == 0xF0 ? 3 : -1;
    if (m < 0) { p++; continue; }
    if (m) c &= 0x3F >> m;
    int ok = 1; for (int i = 1; i <= m; i++) { if ((p[i] & 0xC0) != 0x80) { ok = 0; break; } c = c << 6 | (p[i] & 63); }
    if (!ok) { p++; continue; }
    /* overlong forms are refused, so each character has exactly one spelling */
    if ((m == 1 && c < 0x80) || (m == 2 && c < 0x800) || (m == 3 && c < 0x10000)) { p += m + 1; continue; }
    const uint8_t *s = p; p += m + 1;
    if (c == ' ' || c == '\t') { sp = 1; continue; }
    if (ct_bad(c)) continue;
    if (sp && k) { if (k + 1 >= CT_NAME) break; out[k++] = ' '; n++; if (n >= CT_CHARS) break; }
    sp = 0;
    if (k + m + 1 >= CT_NAME) break;
    memcpy(out + k, s, m + 1); k += m + 1; n++;
  }
  out[k] = 0; return n;
}
static int ct_cmp(const void *a, const void *b) { return strcasecmp(((const struct contact *)a)->name, ((const struct contact *)b)->name); }
/* Read the contacts, sorted by name. A later line for the same number replaces an earlier one. */
__attribute__((unused)) static int ct_load(struct contact *c, int max) {
  int d = open(CONTACTS_FILE, O_RDONLY | O_CLOEXEC | O_NOFOLLOW), n = 0; if (d < 0) return 0;
  struct stat st; if (fstat(d, &st) || !S_ISREG(st.st_mode) || st.st_size > 256 * 1024) { close(d); return 0; }
  FILE *f = fdopen(d, "r"); if (!f) { close(d); return 0; }
  char l[512];
  while (fgets(l, sizeof l, f)) {
    size_t z = strlen(l); if (z && l[z - 1] != '\n' && !feof(f)) { int ch; while ((ch = fgetc(f)) != EOF && ch != '\n'); continue; } /* too long: skipped whole */
    l[strcspn(l, "\r\n")] = 0; char *t = strchr(l, '\t'); if (!t) continue; *t = 0;
    struct contact x; if (!ct_number(l, x.num) || !ct_key(x.num, x.key) || !ct_clean(t + 1, x.name)) continue;
    int i; for (i = 0; i < n; i++) if (!strcmp(c[i].key, x.key)) break;
    if (i < n) c[i] = x; else if (n < max) c[n++] = x;
  }
  fclose(f); qsort(c, n, sizeof *c, ct_cmp); return n;
}
/* The name for a number, or 0. */
__attribute__((unused)) static const char *ct_find(const struct contact *c, int n, const char *num) {
  char k[CT_KEY]; if (!ct_key(num, k)) return 0;
  for (int i = 0; i < n; i++) if (!strcmp(c[i].key, k)) return c[i].name;
  return 0;
}
/* Write them all, atomically and root-only. 0 when it is on disk. */
__attribute__((unused)) static int ct_save(const struct contact *c, int n) {
  int d = open(CONTACTS_FILE ".new", O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC | O_NOFOLLOW, 0600); if (d < 0) return -1;
  FILE *f = fdopen(d, "w"); if (!f) { close(d); unlink(CONTACTS_FILE ".new"); return -1; }
  for (int i = 0; i < n; i++) fprintf(f, "%s\t%s\n", c[i].num, c[i].name);
  int bad = fflush(f) || fsync(d); if (fclose(f)) bad = 1;
  if (bad || rename(CONTACTS_FILE ".new", CONTACTS_FILE)) { unlink(CONTACTS_FILE ".new"); return -1; }
  return 0;
}
#endif
