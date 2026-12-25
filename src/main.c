/* Isolated CFW app: the BMW list and the diagnosis job. */
#include <cicfw/app.h>
#include <string.h>
#include "transport.h"

static BdApp *g_app;
static volatile int g_changed;                     /* set by the job */
static char g_rows[BD_ROWS_MAX][BD_ROW_MAX];       /* the ones on the screen */
static int g_count;

typedef char same_row_size[BD_ROW_MAX == CICFW_ROW_MAX && BD_ROWS_MAX == CICFW_ROWS_MAX ? 1 : -1];

static void changed(void) { g_changed = 1; }

static void show(int always)
{
    static char now[BD_ROWS_MAX][BD_ROW_MAX];
    const char *row[BD_ROWS_MAX];
    int i, n;
    g_changed = 0;
    memset(now, 0, sizeof now);
    n = bd_rows(g_app, now, (int)BD_ROWS_MAX);
    if (!always && n == g_count && !memcmp(now, g_rows, sizeof now)) return;
    memcpy(g_rows, now, sizeof now);
    g_count = n;
    for (i = 0; i < n; i++) row[i] = g_rows[i];
    cfw_hmi_own_back(bd_has_back(g_app));
    cfw_hmi_rows(row, (unsigned)n);
}

static int start(void)
{
    BdConfig cfg;
    memset(&cfg, 0, sizeof cfg);
    bd_car_transport(&cfg.transport);
    cfg.refresh = changed;
    g_app = bd_create(&cfg);
    if (!g_app) return -1;
    show(1);
    return 0;
}

static void tick(uint32_t elapsed)
{
    (void)elapsed;
    if (g_changed) show(0);
}

static void select_row(int row)
{
    bd_select(g_app, row);
    show(0);
}

static void hmi(uint32_t id) { if (id == CFW_HMI_LIST) show(1); }

static void language(uint32_t id)
{
    bd_language(g_app, id == 4u);
    show(0);
}

static const CfwApp app = {
    .abi = CFW_APP_ABI, .struct_size = sizeof(CfwApp),
    .start = start, .tick = tick, .select = select_row, .hmi = hmi, .language = language,
};

const CfwApp *cfw_app_query(void) { return &app; }
