/* CFW native module adapter: native BMW list (state 10), no LVGL, no renderer.
 * Rows/select run on the HMI thread; all diagnosis is on the app's worker. */
#include "cicfw/module.h"
#include "app.h"
#include "transport_shared.h"
#include <stdio.h>
#include <string.h>
#include <stddef.h>

static BdApp *g_app;
static const CicFwHostV1 *g_host;
static char g_data[400], g_dir[400];

/* RHMI model 238: two-byte type + big-endian UInt32; value 4 = Spanish. */
static unsigned cic_language(const unsigned char *b, int n)
{
    unsigned v = 0;
    int i;
    if (n < 4 || n > 16 || n % 2) return 0;
    if (n == 6 && !b[2] && !b[3] && !b[4] && b[5] < 48) return b[5];
    if (n == 4 && !b[0] && !b[1] && !b[2] && b[3] < 48) return b[3];
    for (i = 2; i < n && !b[i] && b[i + 1] < 10; i += 2) {}
    for (; i < n; i += 2) {
        if (!b[i] && !b[i + 1] && i + 2 == n) break;
        if (b[i] || b[i + 1] < '0' || b[i + 1] > '9') return 0;
        v = v * 10 + b[i + 1] - '0';
        if (v > 255) return 0;
    }
    return v;
}

static void on_refresh(void *ctx)
{
    const CicFwHostV1 *h = (const CicFwHostV1 *)ctx;
    if (h && h->refresh) h->refresh(h->ctx);
}

static void on_log(void *ctx, const char *line)
{
    const CicFwHostV1 *h = (const CicFwHostV1 *)ctx;
    if (h->log) h->log(h->ctx, line);
}

static void on_sleep(unsigned ms) { (void)ms; }

static int mod_init(const CicFwHostV1 *host, void **self)
{
    BdConfig cfg;
    if (host->abi_major != CICFW_MODULE_ABI_MAJOR) return -1;
    memset(&cfg, 0, sizeof cfg);
    g_host = host;
    snprintf(g_dir, sizeof g_dir, "%s", host->dir ? host->dir : "");
    snprintf(g_data, sizeof g_data, "%s", host->struct_size >= offsetof(CicFwHostV1, data_dir) + sizeof host->data_dir &&
             host->data_dir ? host->data_dir : g_dir);
    bd_shared_transport(&cfg.transport);
    cfg.log = on_log; cfg.refresh = on_refresh; cfg.sleep_ms = on_sleep; cfg.ctx = (void *)host;
    cfg.data_dir = g_data; cfg.catalog_dir = g_dir;
    g_app = bd_create(&cfg);
    if (!g_app) return -1;
    host->log(host->ctx, "BMW Diagnostics init");
    *self = g_app;
    return 0;
}

static void mod_shutdown(void *self)
{
    (void)self;
    bd_destroy(g_app);
    g_app = NULL;
}

static int mod_rows(void *self, char rows[][CICFW_ROW_MAX], int max)
{
    (void)self;
    return bd_rows(g_app, rows, max);
}

static int mod_select(void *self, int row)
{
    (void)self;
    bd_select(g_app, row);
    return CICFW_SEL_STAY;
}

static int32_t mod_event(void *self, uint32_t kind, uint32_t id, const void *parcel)
{
    (void)self;
    if (kind == CICFW_MOD_EV_BACK_POLICY)
        return id && bd_has_back(g_app) ? CICFW_BACK_PROVIDED : 0;
    if (kind == CICFW_MOD_EV_DATA_UPDATE && id == 238u && parcel && g_host && g_host->parcel_bytes) {
        unsigned char b[16];
        int n = g_host->parcel_bytes(g_host->ctx, parcel, b, sizeof b);
        unsigned lang = cic_language(b, n);
        if (lang) bd_language(g_app, lang == 4u);
        return 1;
    }
    return 0;
}

static const CicFwModuleV1 g_module = {
    CICFW_MODULE_ABI_MAJOR, sizeof(CicFwModuleV1),
    mod_init, mod_shutdown, mod_rows, mod_select, mod_event
};

const CicFwModuleV1 *cicfw_module_query(void) { return &g_module; }
