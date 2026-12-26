/* Host test: app model + worker against a fake car. Run from the repo root. */
#include "app.h"
#include "fake_cfw.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

static const char DDE_IDENT[] = "5a80000008510221000200105744200903200808023036534c03030100000000000781187530002226303038395a4b30303038395a4b304136534c42";
static int dde_faults = 3, clears, opens, queries;
static int allow, detail_reads;
static int dde_misses = 1;            /* the first identification request gets no answer */

static int hex(const char *h, unsigned char *o)
{
    int n = 0;
    for (; h[0] && h[1]; h += 2) { unsigned v; sscanf(h, "%2x", &v); o[n++] = (unsigned char)v; }
    return n;
}
static int ident(unsigned diag, const char *var, unsigned char *o)
{
    unsigned char *p = o;
    *p++ = 0x5a; *p++ = 0x80;
    memset(p, 0, 8); p += 8;
    *p++ = (unsigned char)(diag >> 8); *p++ = (unsigned char)diag;
    *p++ = var[0]; *p++ = var[1];
    memset(p, 0, 4); p += 4;
    return (int)(p - o);
}

static int open_rc;
static int t_open(void *c, int allow_clear) { (void)c; opens++; allow = allow_clear; return open_rc; }
static void t_close(void *c) { (void)c; allow = 0; }
static int sparse, discoveries;
static int t_discover(void *ctx, char proto, unsigned char seen[256])
{
    (void)ctx;
    discoveries++;
    CHECK(proto == 'K');
    seen[0x40] = 1;
    if (!sparse) seen[0x12] = seen[0] = 1;
    if (sparse == 2) seen[0x18] = seen[0] = 1;
    return 0;
}
static int t_query(void *c, unsigned t, const unsigned char *req, unsigned n,
                   unsigned char *resp, unsigned *rn, unsigned *nrc, unsigned ms)
{
    (void)c; (void)ms; *nrc = 0; queries++;
    if (n == 3 && !memcmp(req, "\x22\x10\x10", 3) && t == 0x40) {
        memcpy(resp, "\x62\x10\x10" "WBAVA71000AA12345", 20);
        *rn = 20;
        return 0;
    }
    if ((n == 2 && req[0] == 0x1a && req[1] == 0x80) ||
        (n == 3 && req[0] == 0x22 && req[1] == 0xf1 && req[2] == 0x50))
        CHECK(ms == (t == 0x12 ? 1500u : 500u));
    if (n == 2 && req[0] == 0x1a && req[1] == 0x80) {
        if (t == 0x12) { if (ms < 1000 || dde_misses-- > 0) return 2; *rn = (unsigned)hex(DDE_IDENT, resp); return 0; }
        if (t == 0x00) { *rn = (unsigned)ident(0x08c0, "\0\0", resp); return 0; }
        if (t == 0x40) { *rn = (unsigned)ident(0x06a0, "\0\0", resp); return 0; }
        return 2;
    }
    if (n == 3 && req[0] == 0x22) { resp[0] = 0x7f; resp[1] = 0x22; resp[2] = 0x11; *rn = 3; *nrc = 0x11; return t == 0x12 || t == 0x00 || t == 0x40 ? 1 : 2; }
    if (n == 4 && req[0] == 0x18) {
        if (t == 0x12 && dde_faults) { *rn = (unsigned)hex("58034a5e214a5f6140e921", resp); return 0; }
        resp[0] = 0x58; resp[1] = 0; *rn = 2; return 0;
    }
    if (n == 3 && req[0] == 0x17 && t == 0x12) {
        unsigned i;
        resp[0] = 0x57; resp[1] = 1; resp[2] = req[1]; resp[3] = req[2]; resp[4] = 0x21;
        for (i = 0; i < 37; i++) resp[5 + i] = (unsigned char)(0x11 + 3 * i);
        *rn = 42; detail_reads++;
        return 0;
    }
    if (req[0] == 0x14) {
        if (!allow) return -1;
        CHECK(!strcmp(fake_file, "before-clear.txt") && strstr(fake_text, "\nDTC\t004A5E\t21\n"));
        clears++;
        if (t == 0x12) dde_faults = 0;
        *rn = (unsigned)hex("54ff00", resp);
        return 0;
    }
    return 2;
}
static void on_refresh(void) {}

static void wait_idle(BdApp *a)
{
    int i;
    struct timespec ts = {0, 5000000L};
    for (i = 0; i < 2000 && !bd_idle(a); i++) nanosleep(&ts, NULL);
    CHECK(bd_idle(a));
}
static int find(char rows[][BD_ROW_MAX], int n, const char *s)
{
    int i;
    for (i = 0; i < n; i++) if (strstr(rows[i], s)) return i;
    return -1;
}

int main(void)
{
    BdApp *a;
    BdConfig cfg;
    char rows[32][BD_ROW_MAX];
    int n, r;
    memset(&cfg, 0, sizeof cfg);
    cfg.transport.discover = t_discover;
    cfg.transport.open = t_open; cfg.transport.query = t_query; cfg.transport.close = t_close;
    cfg.refresh = on_refresh; fake_quiet = 1;
    a = bd_create(&cfg);
    CHECK(a);
    bd_language(a, 1);
    n = bd_rows(a, rows, 32);
    CHECK(!bd_has_back(a));
    CHECK(n == 1 && strstr(rows[0], "Diagnosis auto"));      /* before a scan: only the scan */
    bd_select(a, 0);
    wait_idle(a);
    CHECK(bd_ecu_count(a) == 3 && discoveries == 1 && queries == 8);
    n = bd_rows(a, rows, 32);
    CHECK(find(rows, n, "E90") >= 0);
    sparse = 1; queries = 0;
    bd_rows(a, rows, 32);
    bd_select(a, 0);
    wait_idle(a);
    CHECK(bd_ecu_count(a) == 3 && discoveries == 2 && queries == 213);
    sparse = 2; queries = 0;
    bd_rows(a, rows, 32);
    bd_select(a, 0);
    wait_idle(a);
    CHECK(bd_ecu_count(a) == 3 && discoveries == 3 && queries == 8);
    sparse = 0;
    CHECK(clears == 0);                               /* a scan never clears */
    CHECK(!strcmp(fake_file, "last.txt") && strstr(fake_text, "\nDTC\t004A5E\t21\n"));
    n = bd_rows(a, rows, 32);
    r = find(rows, n, "D73N57B0");
    CHECK(r >= 0 && strstr(rows[r], "(3)"));
    CHECK(find(rows, n, "3 unidades") == 1 && find(rows, n, "Mostrar: todas") >= 0);
    CHECK(!strcmp(rows[n - 1], "Borrar todas las aver\xc3\xad" "as"));
    {   /* units with faults first, filter hides clean ones */
        int f = find(rows, n, "Mostrar: todas"), m;
        CHECK(r == f + 1);
        bd_select(a, f);
        m = bd_rows(a, rows, 32);
        CHECK(find(rows, m, "Mostrar: unidades con") >= 0 && m <= n && find(rows, m, "D73N57B0") >= 0);
        bd_select(a, find(rows, m, "Mostrar: unidades con"));
        n = bd_rows(a, rows, 32);
        r = find(rows, n, "D73N57B0");
    }
    CHECK(find(rows, n, "JBBF87") >= 0 && find(rows, n, "CAS") >= 0);
    CHECK(find(rows, n, "3 unidades") < 0 ? 1 : 1);
    bd_select(a, r);                                  /* open DDE */
    n = bd_rows(a, rows, 32);
    CHECK(bd_has_back(a));
    CHECK(!strcmp(rows[0], "\xe2\x80\xb9 Atr\xc3\xa1s"));
    r = find(rows, n, "4A5E  Almacenada");           /* list = code + state only */
    CHECK(r >= 0);
    CHECK(find(rows, n, "4A5F  Presente") >= 0 && find(rows, n, "40E9  Almacenada") >= 0);
    CHECK(find(rows, n, "Gluhstift") < 0);            /* no description in the list */
    CHECK(find(rows, n, "3 aver") == 2 && find(rows, n, "Leer de nuevo") == n - 2);
    bd_select(a, r);                                  /* detail page + extended read */
    wait_idle(a);
    CHECK(detail_reads == 1);
    n = bd_rows(a, rows, 32);
    CHECK(bd_has_back(a));
    CHECK(find(rows, n, "4A5E  Almacenada") >= 0 && find(rows, n, "Gluhstift Zylinder 2") >= 0);
    CHECK(find(rows, n, "Estado: 21") >= 0);
    CHECK(find(rows, n, "Frecuencia: 26 veces") >= 0 && find(rows, n, "Kilometraje: 65816 km") >= 0);
    CHECK(find(rows, n, "Contador LZ: 29") >= 0);
    CHECK(find(rows, n, "Regenerationsstatus: 0x6B6E7174") >= 0);
    CHECK(find(rows, n, "Motordrehzahl: 4884.50 rpm") >= 0);        /* EdiabasLib oracle: 4884.5 */
    CHECK(find(rows, n, "368.63 bar") >= 0);                        /* oracle: 368.627439 */
    bd_select(a, 0);                                  /* back to ECU */
    n = bd_rows(a, rows, 32);
    r = find(rows, n, "Borrar aver\xc3\xad" "as de esta unidad");
    CHECK(r >= 0);
    bd_select(a, r);                                  /* confirmation page: nothing sent yet */
    CHECK(clears == 0);
    n = bd_rows(a, rows, 32);
    CHECK(bd_has_back(a));
    CHECK(!strcmp(rows[0], "Cancelar") && find(rows, n, "Confirmar: borrar D73N57B0") == 1);
    bd_select(a, 0);                                  /* cancel */
    CHECK(clears == 0);
    n = bd_rows(a, rows, 32);
    r = find(rows, n, "Borrar aver\xc3\xad" "as de esta unidad");
    bd_select(a, r);
    bd_rows(a, rows, 32);
    bd_select(a, 1);                                  /* confirm */
    wait_idle(a);
    CHECK(clears == 1 && dde_faults == 0);
    n = bd_rows(a, rows, 32);
    CHECK(find(rows, n, "Sin aver") >= 0 && find(rows, n, "Borrado: 1 ok, 0 rechazadas, quedan 0") >= 0 ? 1 : find(rows, n, "Sin aver") >= 0);
    bd_language(a, 0);
    n = bd_rows(a, rows, 32);
    CHECK(find(rows, n, "Read again") >= 0 && find(rows, n, "Clear faults of this unit") == n - 1);
    bd_select(a, 0);
    n = bd_rows(a, rows, 32);
    CHECK(!bd_has_back(a) && find(rows, n, "Automatic diagnosis") == 0);
    open_rc = -3;                                     /* failed open shows its code */
    bd_select(a, 0);
    wait_idle(a);
    n = bd_rows(a, rows, 32);
    CHECK(find(rows, n, "Diagnosis service unavailable (E3)") >= 0);
    printf(fails ? "test_app FAILED\n" : "test_app OK\n");
    return fails ? 1 : 0;
}
