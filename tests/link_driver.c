/* Runs a whole diagnosis through the real MOIP transport. Driven by test_link.py. */
#include "app.h"
#include "transport_shared.h"
#include <stdio.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#define pause_ms(n) Sleep(n)
#else
#include <unistd.h>
#define pause_ms(n) usleep((n) * 1000)
#endif
static void on_log(void *c, const char *s) { (void)c; printf("LOG %s\n", s); fflush(stdout); }
static void none(unsigned ms) { (void)ms; }
int main(void)
{
    static char rows[BD_ROWS_MAX][BD_ROW_MAX];
    BdConfig cfg;
    BdApp *a;
    int i, n, k;
    memset(&cfg, 0, sizeof cfg);
    bd_shared_transport(&cfg.transport);
    cfg.log = on_log; cfg.sleep_ms = none; cfg.catalog_dir = ".";
    a = bd_create(&cfg);
    if (!a) return 2;
    bd_rows(a, rows, BD_ROWS_MAX);
    bd_select(a, 0);
    for (i = 0; i < 1200; i++) {
        pause_ms(100);
        n = bd_rows(a, rows, BD_ROWS_MAX);
        if (!strcmp(rows[0], "Automatic diagnosis")) break;
    }
    for (k = 0; k < n; k++) printf("ROW %s\n", rows[k]);
    bd_destroy(a);
    return 0;
}
