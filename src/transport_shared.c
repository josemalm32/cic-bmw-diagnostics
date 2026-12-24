#include "transport_shared.h"
#include "cicfw/diagc.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static CicFwDiagClient g_car = {-1, 0, 0, 0, 0, 0};
static int g_failed;                /* calls without a connection to the car in a row */
static char g_status[CICFW_DIAG_MAX];

static void keep_status(const CicFwDiagReply *r)
{
    unsigned n = r->size < sizeof g_status ? r->size : (unsigned)sizeof g_status - 1u;
    memcpy(g_status, r->bytes, n);
    g_status[n] = 0;
    if (!n && r->nrc == CICFW_DIAGC_NO_SERVICE) strcpy(g_status, "shared diagnosis service (cfwdiagd) not reachable");
}

static int t_open(void *ctx, int allow_clear)
{
    static CicFwDiagReply r;        /* one worker, keep off the SH4 stack */
    int rc;
    (void)ctx; (void)allow_clear;
#ifdef BD_TEST_PORT                 /* tests/test_link.py: a service of its own */
    if (!g_car.port) { cicfw_diagc_init(&g_car); g_car.path = 0; g_car.port = (unsigned)atoi(getenv("BD_TEST_PORT")); }
#else
    if (!g_car.path) cicfw_diagc_init(&g_car);
#endif
    g_failed = 0;
    rc = cicfw_diagc_ready(&g_car, &r);
    keep_status(&r);
    if (!rc) return 0;
    return r.nrc > CICFW_DIAGC_OPEN ? -(int)(r.nrc - CICFW_DIAGC_OPEN) : -1;
}

static const char *t_status(void *ctx) { (void)ctx; return g_status; }

/* Reads can be repeated. Anything that changes the car is sent once. */
static int is_read(const unsigned char *req)
{
    return req[0] == 0x1a || req[0] == 0x21 || req[0] == 0x22 || req[0] == 0x17 || req[0] == 0x18 || req[0] == 0x19;
}

static int t_query(void *ctx, unsigned target, const unsigned char *req, unsigned n,
                   unsigned char *resp, unsigned *rn, unsigned *nrc, unsigned timeout_ms)
{
    static CicFwDiagReply r;
    CicFwDiagStep step;
    int attempt, rc = -1;
    (void)ctx;
    *nrc = 0;
    g_status[0] = 0;
    /* A service that is really gone must not stall every remaining address. */
    if (g_failed >= 3) return -1;
    step.bytes = req;
    step.size = n;
    for (attempt = 0; attempt < 2; attempt++) {
        rc = cicfw_diagc_query(&g_car, target, &step, 1, 0, timeout_ms, &r);
        if (rc >= 0) break;
        keep_status(&r);
        if (r.nrc != CICFW_DIAGC_LOST) break;
        if (!is_read(req)) break;
    }
    if (rc < 0) {
        g_failed = r.nrc == CICFW_DIAGC_MOST || r.nrc == CICFW_DIAGC_LOST ? 0 : g_failed + 1;
        return -1;
    }
    g_failed = 0;
    if (rc < 2) {                   /* resp holds 512 bytes, as BdTransport asks */
        *rn = r.size;
        memcpy(resp, r.bytes, r.size);
        *nrc = r.nrc;
    }
    return rc;
}

static void t_close(void *ctx)
{
    (void)ctx;
    cicfw_diagc_close(&g_car);
}

static int discover(void *ctx, char proto, unsigned char seen[256])
{
    static CicFwDiagIdent found[CICFW_DIAGC_ALL_MAX];
    int i, count;
    unsigned diag;
    unsigned long index;
    char var[5];
    (void)ctx;
    count = proto == 'K'
        ? cicfw_diagc_identify_all(&g_car, 0xef, BD_REQ_KWP_IDENT, 2, found, CICFW_DIAGC_ALL_MAX, 800, 400)
        : cicfw_diagc_identify_all(&g_car, 0xdf, BD_REQ_UDS_IDENT, 3, found, CICFW_DIAGC_ALL_MAX, 800, 400);
    if (count < 0 || count == (int)CICFW_DIAGC_ALL_MAX) return -1;
    for (i = 0; i < count; ++i)
        if (proto == 'K' ? !bd_ident_kwp(found[i].bytes, found[i].size, &diag, var)
                         : !bd_ident_uds(found[i].bytes, found[i].size, &index))
            seen[found[i].source] = 1;
    return 0;
}

void bd_shared_transport(BdTransport *t)
{
    t->discover = discover; t->open = t_open; t->query = t_query; t->close = t_close; t->ctx = NULL;
    t->status = t_status;
}
