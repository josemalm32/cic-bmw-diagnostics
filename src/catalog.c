#include "catalog.h"
#include <cicfw/app.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int field(char **p, char **out)
{
    char *s = *p, *t = strchr(s, '\t');
    if (!t) return -1;
    *t = 0; *out = s; *p = t + 1;
    return 0;
}

int bd_open(BdFile *f, const char *name)
{
    f->at = f->n = 0;
    f->offset = 0;
    if (strlen(name) >= sizeof f->name) return -1;
    strcpy(f->name, name);
    return cfw_file_size(CFW_ASSET, name) < 0 ? -1 : 0;
}

/* As fgets, without the line end. A line that does not fit comes in parts. */
int bd_line(BdFile *f, char *out, unsigned cap)
{
    unsigned n = 0;
    int some = 0;
    while (n + 1u < cap) {
        char c;
        if (f->at == f->n) {
            long got = cfw_file_read(CFW_ASSET, f->name, f->offset, f->buffer, sizeof f->buffer);
            if (got <= 0) break;
            f->n = (unsigned)got; f->at = 0; f->offset += (unsigned)got;
        }
        c = f->buffer[f->at++];
        some = 1;
        if (c == '\n') break;
        out[n++] = c;
    }
    while (n && out[n - 1] == '\r') n--;
    out[n] = 0;
    return some;
}

int bd_catalog_load(BdCatalog *c)
{
    char line[256];
    BdFile f;
    unsigned cap = 0;
    memset(c, 0, sizeof *c);
    if (bd_open(&f, "ecus.tsv")) return -1;
    while (bd_line(&f, line, sizeof line)) {
        char *p = line, *series, *proto, *addr, *var, *diag, *sgbd, *group, *name;
        BdEcuDef *d;
        if (field(&p, &series) || field(&p, &proto) || field(&p, &addr) || field(&p, &var) ||
            field(&p, &diag) || field(&p, &sgbd) || field(&p, &group)) continue;
        name = p;
        if (strlen(series) >= sizeof d->series || strlen(var) >= sizeof d->var ||
            strlen(sgbd) >= sizeof d->sgbd || strlen(group) >= sizeof d->group) continue;
        if (c->count == cap) {
            BdEcuDef *grown = (BdEcuDef *)realloc(c->row, (cap = cap ? cap * 2u : 256u) * sizeof *c->row);
            if (!grown) { bd_catalog_free(c); return -1; }
            c->row = grown;
        }
        d = &c->row[c->count++];
        memset(d, 0, sizeof *d);
        strcpy(d->series, series); d->proto = proto[0]; strcpy(d->var, var);
        strcpy(d->sgbd, sgbd); strcpy(d->group, group);
        strncpy(d->name, name, sizeof d->name - 1u);
        d->addr = (unsigned)strtoul(addr, NULL, 16);
        d->diag = (unsigned)strtoul(diag, NULL, 16);
    }
    if (!c->count) { bd_catalog_free(c); return -1; }
    return 0;
}

void bd_catalog_free(BdCatalog *c)
{
    free(c->row);
    c->row = NULL; c->count = 0;
}

int bd_series_has(const char *list, const char *series)
{
    if (!list) return 1;
    for (; *list; list += strlen(list) + 1u)
        if (!strcmp(list, series)) return 1;
    return 0;
}

const BdEcuDef *bd_catalog_find(const BdCatalog *c, char proto, unsigned addr,
                                unsigned diag, const char *var, const char *allowed)
{
    unsigned i;
    const BdEcuDef *fallback = NULL;
    for (i = 0; i < c->count; i++) {
        const BdEcuDef *d = &c->row[i];
        if (d->proto != proto || d->addr != addr || d->diag != diag || !bd_series_has(allowed, d->series))
            continue;
        if (proto == 'K' && strcmp(d->var, "*")) {
            if (!var || strcmp(d->var, var)) continue;
            return d;
        }
        if (!fallback) fallback = d;
    }
    return fallback;
}

unsigned bd_catalog_addresses(const BdCatalog *c, char proto, const char *allowed, unsigned *out, unsigned max)
{
    unsigned i, j, n = 0;
    for (i = 0; i < c->count; i++) {
        const BdEcuDef *d = &c->row[i];
        if (d->proto != proto || !bd_series_has(allowed, d->series)) continue;
        for (j = 0; j < n && out[j] != d->addr; j++) {}
        if (j < n || n == max) continue;
        for (j = n++; j && out[j - 1] > d->addr; j--) out[j] = out[j - 1];
        out[j] = d->addr;
    }
    return n;
}

int bd_catalog_text(const char *sgbd, unsigned long code, char *out, unsigned cap)
{
    char name[32], line[200], key[8];
    BdFile f;
    if (!sgbd || !*sgbd || !cap || strlen(sgbd) > 16u) return -1;
    sprintf(name, "dtc-%s.txt", sgbd);
    if (bd_open(&f, name)) return -1;
    sprintf(key, "%06lX", code & 0xffffffUL);
    while (bd_line(&f, line, sizeof line)) {
        if (strncmp(line, key, 6) || line[6] != '\t') continue;
        strncpy(out, line + 7, cap - 1u); out[cap - 1u] = 0;
        return 0;
    }
    return -1;
}

static unsigned split(char *line, char **f, unsigned max)
{
    unsigned n = 0;
    char *p = line;
    while (n < max) {
        f[n++] = p;
        p = strchr(p, '\t');
        if (!p) break;
        *p++ = 0;
    }
    return n;
}

int bd_catalog_detail(const char *sgbd, unsigned long code, BdDetail *d)
{
    char name[32], line[300], key[8], *f[10];
    unsigned long ids[BD_DETAIL_UW];
    unsigned nids = 0, i, got = 0;
    int have_p = 0, have_m = 0, pass;
    BdFile fp;
    memset(d, 0, sizeof *d);
    if (!sgbd || !*sgbd || strlen(sgbd) > 16u) return -1;
    sprintf(name, "detail-%s.txt", sgbd);
    sprintf(key, "%06lX", code & 0xffffffUL);
    for (pass = 0; pass < 2; pass++) {
        if (bd_open(&fp, name)) return -1;
        while (bd_line(&fp, line, sizeof line)) {
            unsigned nf = split(line, f, 10);
            if (pass == 0 && f[0][0] == 'P' && nf >= 5) {
                d->hfk = atoi(f[1]); d->lz = atoi(f[2]); d->km = atoi(f[3]); d->uw = atoi(f[4]);
                have_p = 1;
            } else if (pass == 0 && f[0][0] == 'M' && nf >= 3 && (!strcmp(f[1], key) || (!have_m && !strcmp(f[1], "default")))) {
                char *p = f[2];
                nids = 0;
                while (*p && nids < BD_DETAIL_UW) {
                    ids[nids++] = strtoul(p, &p, 16);
                    if (*p == ',') p++;
                }
                have_m = !strcmp(f[1], key) ? 2 : 1;
            } else if (pass == 1 && f[0][0] == 'U' && nf >= 9) {
                unsigned long id = strtoul(f[1], NULL, 16);
                for (i = 0; i < nids; i++) {
                    BdUw *u;
                    if (ids[i] != id) continue;
                    u = &d->u[i];
                    u->width = (unsigned)atoi(f[2]); u->kind = atoi(f[3]);
                    u->mul = strtod(f[4], 0); u->div = strtod(f[5], 0); u->add = strtod(f[6], 0);
                    strncpy(u->unit, f[7], sizeof u->unit - 1u);
                    strncpy(u->name, f[8], sizeof u->name - 1u);
                    got++;
                }
            }
        }
        if (pass == 0 && (!have_p || !have_m)) {          /* no list for this fault: header only */
            if (!have_p) return -1;
            d->n = 0;
            return 0;
        }
    }
    if (got < nids) return -1;                            /* an id without a U line: refuse */
    d->n = nids;
    for (i = 0; i < nids; i++) if (!d->u[i].width || !d->u[i].div) return -1;
    return 0;
}
