/* The services of CFW the app uses, on the host. The car is the one of the test: a fake
 * transport (test_app) or the real shared service through its client (test_link). */
#include <cicfw/app.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "fake_cfw.h"

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
void cfw_lock(void) { pthread_mutex_lock(&lock); }
void cfw_unlock(void) { pthread_mutex_unlock(&lock); }

char fake_file[64], fake_text[65536];
int fake_quiet;

void cfw_log(const char *format, ...)
{
    va_list a;
    if (fake_quiet) return;
    va_start(a, format);
    printf("LOG ");
    vprintf(format, a);
    printf("\n");
    va_end(a);
    fflush(stdout);
}

typedef struct { CfwJobFn work; void *arg; } Job;
static Job next;
static void *run(void *arg) { Job j = *(Job *)arg; j.work(j.arg); return 0; }
int cfw_job(CfwJobFn work, CfwJobFn done, void *arg)
{
    static pthread_t t;
    static int used;
    (void)done;
    if (used) pthread_join(t, 0);   /* the app asks for one at a time */
    next.work = work; next.arg = arg; used = 1;
    return pthread_create(&t, 0, run, &next);
}
int cfw_job_cancelled(void) { return 0; }

/* The same names as in the package (tools/build.py). */
static FILE *asset(const char *name)
{
    char path[128];
    const char *folder = !strncmp(name, "dtc-", 4) ? "dtc/" : !strncmp(name, "detail-", 7) ? "detail/" : "";
    snprintf(path, sizeof path, "catalog/%s%s", folder, folder[0] ? strchr(name, '-') + 1 : name);
    return fopen(path, "rb");
}
long cfw_file_size(int where, const char *name)
{
    FILE *f = where == CFW_ASSET ? asset(name) : 0;
    long n;
    if (!f) return -1;
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fclose(f);
    return n;
}
long cfw_file_read(int where, const char *name, uint32_t offset, void *buffer, uint32_t size)
{
    FILE *f = where == CFW_ASSET ? asset(name) : 0;
    long n;
    if (!f) return -1;
    fseek(f, (long)offset, SEEK_SET);
    n = (long)fread(buffer, 1, size, f);
    fclose(f);
    return n;
}
int cfw_file_write(int where, const char *name, const void *bytes, uint32_t size)
{
    if (where != CFW_DATA || size >= sizeof fake_text) return -1;
    snprintf(fake_file, sizeof fake_file, "%s", name);
    memcpy(fake_text, bytes, size);
    fake_text[size] = 0;
    return 0;
}

#ifdef BD_TEST_PORT
#include "cicfw/diagc.h"
#include <stdlib.h>
static CicFwDiagClient car;
static CicFwDiagClient *client(void)
{
    if (!car.port) {
        cicfw_diagc_init(&car);
        car.path = 0;
        car.port = (unsigned)atoi(getenv("BD_TEST_PORT"));
    }
    return &car;
}
static int answer(int rc, const CicFwDiagReply *r, CfwCarReply *out)
{
    out->size = r->size; out->nrc = r->nrc; out->cached = r->cached; out->age_ms = r->age_ms;
    memcpy(out->bytes, r->bytes, r->size);
    return rc;
}
int cfw_car_ready(CfwCarReply *out)
{
    CicFwDiagReply r;
    int rc = cicfw_diagc_ready(client(), &r);
    return answer(rc, &r, out);
}
int cfw_car_query(unsigned ecu, const CfwCarStep *steps, unsigned count, uint32_t age, uint32_t timeout, CfwCarReply *out)
{
    CicFwDiagStep s = {steps[0].bytes, steps[0].size};
    CicFwDiagReply r;
    int rc = cicfw_diagc_query(client(), ecu, &s, count, age, timeout, &r);
    return answer(rc, &r, out);
}
int cfw_car_identify_all(unsigned target, const CfwCarStep *q, CfwCarIdent *out, unsigned max, uint32_t response, uint32_t idle)
{
    return cicfw_diagc_identify_all(client(), target, q->bytes, q->size, (CicFwDiagIdent *)out, max, response, idle);
}
static const char *shown[CICFW_ROWS_MAX];
static char kept[CICFW_ROWS_MAX][CICFW_ROW_MAX];
int cfw_hmi_rows(const char *const *rows, unsigned count)
{
    unsigned i;
    for (i = 0; i < CICFW_ROWS_MAX; ++i) {
        if (i < count) strcpy(kept[i], rows[i]);
        shown[i] = i < count ? kept[i] : 0;
    }
    return 0;
}
void cfw_hmi_own_back(int on) { (void)on; }
const char *fake_row(int i) { return shown[i]; }
#endif
