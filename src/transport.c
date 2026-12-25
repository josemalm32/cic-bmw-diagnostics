#include "transport.h"
#include <cicfw/app.h>
#include <string.h>

static int g_failed;                /* calls without a connection to the car in a row */
static char g_status[CFW_CAR_REPLY_MAX];
static CfwCarReply g_reply;         /* one job at a time, keep off its stack */

static void keep_status(void)
{
    unsigned n = g_reply.size < sizeof g_status ? g_reply.size : (unsigned)sizeof g_status - 1u;
    memcpy(g_status, g_reply.bytes, n);
    g_status[n] = 0;
    if (!n && g_reply.nrc == CFW_CAR_NO_SERVICE) strcpy(g_status, "shared diagnosis service (cfwdiagd) not reachable");
}

static int t_open(void *ctx, int allow_clear)
{
    int rc;
    (void)ctx; (void)allow_clear;
    g_failed = 0;
    rc = cfw_car_ready(&g_reply);
    keep_status();
    if (!rc) return 0;
    return g_reply.nrc > CFW_CAR_OPEN ? -(int)(g_reply.nrc - CFW_CAR_OPEN) : -1;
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
    CfwCarStep step;
    int attempt, rc = -1;
    (void)ctx;
    *nrc = 0;
    g_status[0] = 0;
    /* A service that is really gone must not stall every remaining address. */
    if (g_failed >= 3) return -1;
    step.bytes = req;
    step.size = n;
    for (attempt = 0; attempt < 2; attempt++) {
        rc = cfw_car_query(target, &step, 1, 0, timeout_ms, &g_reply);
        if (rc >= 0) break;
        keep_status();
        if (g_reply.nrc != CFW_CAR_LOST || !is_read(req)) break;
    }
    if (rc < 0) {
        g_failed = g_reply.nrc == CFW_CAR_MOST || g_reply.nrc == CFW_CAR_LOST ? 0 : g_failed + 1;
        return -1;
    }
    g_failed = 0;
    if (rc < 2) {                   /* resp holds 512 bytes, as BdTransport asks */
        *rn = g_reply.size;
        memcpy(resp, g_reply.bytes, g_reply.size);
        *nrc = g_reply.nrc;
    }
    return rc;
}

static void t_close(void *ctx) { (void)ctx; } /* CFW keeps the connection for every app */

static int discover(void *ctx, char proto, unsigned char seen[256])
{
    static CfwCarIdent found[CFW_CAR_IDENT_MAX];
    CfwCarStep step;
    int i, count;
    unsigned diag;
    unsigned long index;
    char var[5];
    (void)ctx;
    step.bytes = proto == 'K' ? BD_REQ_KWP_IDENT : BD_REQ_UDS_IDENT;
    step.size = proto == 'K' ? 2 : 3;
    count = cfw_car_identify_all(proto == 'K' ? 0xef : 0xdf, &step, found, CFW_CAR_IDENT_MAX, 800, 400);
    if (count < 0 || count == (int)CFW_CAR_IDENT_MAX) return -1;
    for (i = 0; i < count; ++i)
        if (proto == 'K' ? !bd_ident_kwp(found[i].bytes, found[i].size, &diag, var)
                         : !bd_ident_uds(found[i].bytes, found[i].size, &index))
            seen[found[i].source] = 1;
    return 0;
}

void bd_car_transport(BdTransport *t)
{
    t->discover = discover; t->open = t_open; t->query = t_query; t->close = t_close; t->ctx = NULL;
    t->status = t_status;
}
