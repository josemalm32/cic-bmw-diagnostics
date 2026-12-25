/* Runs a whole diagnosis: the app as CFW loads it, through the real shared service. Driven by test_link.py. */
#include <cicfw/app.h>
#include <stdio.h>
#include <string.h>
#include "fake_cfw.h"
#ifdef _WIN32
#include <windows.h>
#define pause_ms(n) Sleep(n)
#else
#include <unistd.h>
#define pause_ms(n) usleep((n) * 1000)
#endif
int main(void)
{
    const CfwApp *a = cfw_app_query();
    int i;
    if (a->abi != CFW_APP_ABI || a->start()) return 2;
    a->language(2);
    a->select(0);
    for (i = 0; i < 1200; i++) {
        pause_ms(100);
        a->tick(100);
        if (!strcmp(fake_row(0), "Automatic diagnosis")) break;
    }
    for (i = 0; i < (int)CICFW_ROWS_MAX && fake_row(i); i++) printf("ROW %s\n", fake_row(i));
    return 0;
}
