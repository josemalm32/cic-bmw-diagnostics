#include "app.h"
#include <cicfw/app.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { P_MAIN, P_ECU, P_FAULT, P_CONFIRM };
enum { A_NONE, A_SCAN, A_CLEARALL, A_ECU, A_BACK, A_READ, A_CLEARECU, A_FAULT,
       A_NEXT, A_PREV, A_CONFIRM, A_CANCEL, A_FILTER };
enum { J_NONE, J_SCAN, J_READ, J_CLEAR, J_DETAIL };
enum { D_NONE, D_LOADING, D_OK, D_NA, D_ERR };

struct BdApp {
    BdConfig cfg;
    BdCatalog cat;
    int cat_ok, spanish;
    int page, ecu_sel, fault_sel, offset, confirm_ecu; /* confirm_ecu -1 = all */
    int only_faults;                /* unit list shows only units with faults */
    int job, job_arg, busy;
    char progress[64], msg[96];
    unsigned n;
    BdEcu ecu[BD_MAX_ECU];
    unsigned char act[BD_ROWS_MAX];
    int arg[BD_ROWS_MAX];
    int dstate;                     /* extended data of the open fault */
    unsigned dn;
    char dl[BD_DETAIL_UW + 4][BD_ROW_MAX];
    const BdEcuDef *text_def;       /* text is the description of text_code in this unit */
    unsigned long text_code;
    char text[200];
};

#define T(a, es, en) ((a)->spanish ? (es) : (en))

/* ---- text helpers ------------------------------------------------------- */

static void cpy(char *dst, unsigned cap, const char *src)
{
    unsigned n = (unsigned)strlen(src);
    if (n >= cap) {
        n = cap - 1u;
        while (n && ((unsigned char)src[n] & 0xc0u) == 0x80u) n--;   /* UTF-8 boundary */
    }
    memcpy(dst, src, n);
    dst[n] = 0;
}

typedef struct { char (*rows)[BD_ROW_MAX]; int n, max; BdApp *a; } Out;

static void put(Out *o, int act, int arg, const char *text)
{
    if (o->n >= o->max) return;
    cpy(o->rows[o->n], BD_ROW_MAX, text);
    o->a->act[o->n] = (unsigned char)act;
    o->a->arg[o->n] = arg;
    o->n++;
}

/* Sets how many items fit and returns the first index to show. */
static void page_window(BdApp *a, Out *o, int total, int *first, int *last)
{
    int avail = o->max - o->n, per;
    if (total <= avail) { *first = 0; *last = total; a->offset = 0; return; }
    per = avail - 2;
    if (a->offset >= total) a->offset = 0;
    a->offset -= a->offset % per;
    if (a->offset) put(o, A_PREV, a->offset > per ? a->offset - per : 0, T(a, "\xe2\x97\x82 Anteriores", "\xe2\x97\x82 Previous"));
    *first = a->offset;
    *last = a->offset + per < total ? a->offset + per : total;
}

static const char *ecu_name(const BdEcu *e)
{
    return e->def ? e->def->name : "";
}

static const char *ecu_short(const BdEcu *e, char *buf)
{
    if (e->def) return e->def->sgbd;
    sprintf(buf, "ECU %02X", e->addr);
    return buf;
}

static unsigned total_dtc(const BdApp *a)
{
    unsigned i, t = 0;
    for (i = 0; i < a->n; i++) t += a->ecu[i].total;
    return t;
}

static int any_cut(const BdApp *a)
{
    unsigned i;
    for (i = 0; i < a->n; i++) if (a->ecu[i].cut) return 1;
    return 0;
}

/* ---- rows ---------------------------------------------------------------- */

/* KWP status (BMW): bit6 present, bit5 stored, bit7 warning lamp.
 * UDS (ISO 14229): bit0 testFailed = present, bit3 confirmed = stored, bit2 pending. */
static int dtc_present(char proto, unsigned st) { return proto == 'U' ? (int)BD_UDS_FAILED(st) : (int)((st >> 6) & 1u); }
static int dtc_lamp(char proto, unsigned st) { return proto == 'U' ? (int)BD_UDS_LAMP(st) : (int)((st >> 7) & 1u); }

static const char *state_word(BdApp *a, char proto, unsigned st)
{
    if (dtc_present(proto, st)) return T(a, "Presente", "Present");
    if (proto == 'U' && !BD_UDS_CONFIRMED(st)) return T(a, "Pendiente", "Pending");
    return T(a, "Almacenada", "Stored");
}

static void fault_label(BdApp *a, const BdEcu *e, const BdDtc *d, char *out, unsigned cap)
{
    snprintf(out, cap, e->proto == 'U' ? "%06lX  %s%s" : "%04lX  %s%s", d->code,
             state_word(a, e->proto, d->status), dtc_lamp(e->proto, d->status) ? "  MIL" : "");
}

/* Units with faults first (most faults on top), then unreadable, then clean; stable. */
static int rank(const BdEcu *e) { return e->state == 2 ? 1 : (e->total || e->cut ? 2 : 0); }

static void rows_main(BdApp *a, Out *o)
{
    unsigned i, j, idx[BD_MAX_ECU], shown = 0;
    int first, last;
    if (a->busy) put(o, A_NONE, 0, a->progress);
    else put(o, A_SCAN, 0, T(a, "Diagnosis autom\xc3\xa1tica", "Automatic diagnosis"));
    if (a->n) {
        char b[64];
        snprintf(b, sizeof b, T(a, "%u unidades  \xc2\xb7  %u%s aver\xc3\xad" "as", "%u units  \xc2\xb7  %u%s faults"),
                 a->n, total_dtc(a), any_cut(a) ? "+" : "");
        put(o, A_NONE, 0, b);
    }
    if (a->msg[0]) put(o, A_NONE, 0, a->msg);
    if (!a->n) return;
    put(o, A_FILTER, 0, a->only_faults ? T(a, "Mostrar: unidades con aver\xc3\xad" "as", "Show: units with faults")
                                       : T(a, "Mostrar: todas las unidades", "Show: all units"));
    for (i = 0; i < a->n; i++) {
        const BdEcu *e = &a->ecu[i];
        if (a->only_faults && !rank(e)) continue;
        for (j = shown; j > 0; j--) {          /* insertion: rank, then fault count */
            const BdEcu *p = &a->ecu[idx[j - 1]];
            if (rank(p) > rank(e) || (rank(p) == rank(e) && p->total >= e->total)) break;
            idx[j] = idx[j - 1];
        }
        idx[j] = i;
        shown++;
    }
    if (!shown) put(o, A_NONE, 0, T(a, "Ninguna unidad con aver\xc3\xad" "as", "No unit with faults"));
    o->max--;                                   /* room for Clear all at the end */
    page_window(a, o, (int)shown, &first, &last);
    for (i = (unsigned)first; i < (unsigned)last; i++) {
        const BdEcu *e = &a->ecu[idx[i]];
        char b[BD_ROW_MAX * 2], sb[16];
        if (e->state == 2) snprintf(b, sizeof b, "(?) %s %s", ecu_short(e, sb), ecu_name(e));
        else snprintf(b, sizeof b, "(%u%s) %s %s", e->total, e->cut ? "+" : "", ecu_short(e, sb), ecu_name(e));
        put(o, A_ECU, (int)idx[i], b);
    }
    if (last < (int)shown) put(o, A_NEXT, last, T(a, "Siguientes \xe2\x96\xb8", "Next \xe2\x96\xb8"));
    o->max++;
    put(o, A_CLEARALL, 0, T(a, "Borrar todas las aver\xc3\xad" "as", "Clear all faults"));
}

static void rows_ecu(BdApp *a, Out *o)
{
    const BdEcu *e = &a->ecu[a->ecu_sel];
    unsigned i;
    int first, last;
    char b[BD_ROW_MAX * 2], sb[16];
    put(o, A_BACK, 0, T(a, "\xe2\x80\xb9 Atr\xc3\xa1s", "\xe2\x80\xb9 Back"));
    snprintf(b, sizeof b, "%s %s", ecu_short(e, sb), ecu_name(e));
    put(o, A_NONE, 0, b);
    if (a->busy) put(o, A_NONE, 0, a->progress);
    else if (e->state == 0) put(o, A_NONE, 0, T(a, "Sin leer", "Not read"));
    else if (e->state == 2) put(o, A_NONE, 0, T(a, "Lectura no disponible", "Read not available"));
    else if (!e->total && !e->cut) put(o, A_NONE, 0, T(a, "Sin aver\xc3\xad" "as", "No faults"));
    else {
        snprintf(b, sizeof b, T(a, "%u%s aver\xc3\xad" "as  \xc2\xb7  %s %02X", "%u%s faults  \xc2\xb7  %s %02X"),
                 e->total, e->cut ? "+" : "", e->proto == 'U' ? "UDS" : "KWP", e->addr);
        put(o, A_NONE, 0, b);
    }
    o->max -= 2;                                /* room for the two actions at the end */
    page_window(a, o, (int)e->count, &first, &last);
    for (i = (unsigned)first; i < (unsigned)last; i++) {
        fault_label(a, e, &e->dtc[i], b, sizeof b);
        put(o, A_FAULT, (int)i, b);
    }
    if (last < (int)e->count) put(o, A_NEXT, last, T(a, "Siguientes \xe2\x96\xb8", "Next \xe2\x96\xb8"));
    if ((e->total > e->count || e->cut) && last >= (int)e->count)
        put(o, A_NONE, 0, T(a, "(lista recortada)", "(list truncated)"));
    o->max += 2;
    put(o, A_READ, 0, e->state == 1 ? T(a, "Leer de nuevo", "Read again") : T(a, "Leer aver\xc3\xad" "as", "Read faults"));
    put(o, A_CLEARECU, 0, T(a, "Borrar aver\xc3\xad" "as de esta unidad", "Clear faults of this unit"));
}

static void rows_fault(BdApp *a, Out *o)
{
    const BdEcu *e = &a->ecu[a->ecu_sel];
    const BdDtc *d = &e->dtc[a->fault_sel];
    const char *text = a->text;
    char b[120];
    unsigned len, cut, i;
    int first, last;
    put(o, A_BACK, 0, T(a, "\xe2\x80\xb9 Atr\xc3\xa1s", "\xe2\x80\xb9 Back"));
    snprintf(b, sizeof b, e->proto == 'U' ? "%06lX  %s%s" : "%04lX  %s%s", d->code,
             state_word(a, e->proto, d->status), dtc_lamp(e->proto, d->status) ? "  MIL" : "");
    put(o, A_NONE, 0, b);
    if (!e->def || a->text_def != e->def || a->text_code != d->code) {
        a->text_def = e->def; a->text_code = d->code;
        if (!e->def || bd_catalog_text(e->def->sgbd, d->code, a->text, sizeof a->text)) a->text[0] = 0;
    }
    if (!text[0]) text = T(a, "(sin descripci\xc3\xb3n)", "(no description)");
    len = (unsigned)strlen(text);
    for (cut = 0; cut < len && o->n < 5; ) {
        unsigned take = len - cut > 58u ? 58u : len - cut;
        char part[64];
        if (take == 58u) {                         /* break on a space when possible */
            unsigned k = take;
            while (k > 30u && text[cut + k] != ' ') k--;
            if (text[cut + k] == ' ') take = k;
        }
        memcpy(part, text + cut, take);
        part[take] = 0;
        put(o, A_NONE, 0, part);
        cut += take;
        while (text[cut] == ' ') cut++;
    }
    snprintf(b, sizeof b, T(a, "Estado: %02X (%s)", "Status: %02X (%s)"), d->status,
             e->proto == 'U' ? (BD_UDS_CONFIRMED(d->status) ? T(a, "confirmada", "confirmed") : T(a, "no confirmada", "unconfirmed"))
                             : ((d->status >> 5) & 1u ? T(a, "guardada", "saved") : T(a, "no guardada", "not saved")));
    put(o, A_NONE, 0, b);
    if (a->dstate == D_LOADING) put(o, A_NONE, 0, T(a, "Leyendo datos ampliados...", "Reading extended data..."));
    else if (a->dstate == D_NA) put(o, A_NONE, 0, e->proto == 'U' ? T(a, "Datos ampliados UDS: pendiente", "UDS extended data: pending")
                                                                  : T(a, "Datos ampliados: formato sin verificar", "Extended data: format not verified"));
    else if (a->dstate == D_ERR) put(o, A_NONE, 0, T(a, "Datos ampliados no disponibles", "Extended data not available"));
    else if (a->dstate == D_OK) {
        int room = o->max - o->n;
        page_window(a, o, (int)a->dn, &first, &last);
        (void)room;
        for (i = (unsigned)first; i < (unsigned)last; i++) put(o, A_NONE, 0, a->dl[i]);
        if (last < (int)a->dn) put(o, A_NEXT, last, T(a, "Siguientes \xe2\x96\xb8", "Next \xe2\x96\xb8"));
    }
}

static void rows_confirm(BdApp *a, Out *o)
{
    char b[BD_ROW_MAX * 2], sb[16];
    put(o, A_CANCEL, 0, T(a, "Cancelar", "Cancel"));
    if (a->confirm_ecu < 0)
        snprintf(b, sizeof b, T(a, "Confirmar: borrar aver\xc3\xad" "as de %u unidades", "Confirm: clear faults of %u units"), a->n);
    else
        snprintf(b, sizeof b, T(a, "Confirmar: borrar %s", "Confirm: clear %s"), ecu_short(&a->ecu[a->confirm_ecu], sb));
    put(o, A_CONFIRM, 0, b);
    put(o, A_NONE, 0, T(a, "Veh\xc3\xad" "culo parado y contacto dado", "Vehicle stopped, ignition on"));
    put(o, A_NONE, 0, T(a, "Se guarda el informe anterior", "The previous report is saved first"));
}

int bd_rows(BdApp *a, char rows[][BD_ROW_MAX], int max)
{
    Out o;
    if (!a || max < 8) return 0;
    if (max > (int)BD_ROWS_MAX) max = (int)BD_ROWS_MAX;
    o.rows = rows; o.n = 0; o.max = max; o.a = a;
    cfw_lock();
    memset(a->act, 0, sizeof a->act);
    if (!a->cat_ok) put(&o, A_NONE, 0, T(a, "Cat\xc3\xa1logo no encontrado", "Catalog not found"));
    else if (a->page == P_ECU && (unsigned)a->ecu_sel < a->n) rows_ecu(a, &o);
    else if (a->page == P_FAULT && (unsigned)a->ecu_sel < a->n &&
             (unsigned)a->fault_sel < a->ecu[a->ecu_sel].count) rows_fault(a, &o);
    else if (a->page == P_CONFIRM && (a->confirm_ecu < 0 ? a->n : (unsigned)a->confirm_ecu < a->n)) rows_confirm(a, &o);
    else { a->page = P_MAIN; rows_main(a, &o); }
    cfw_unlock();
    return o.n;
}

/* Use the actual first row from the last render, even during a refresh. */
int bd_has_back(BdApp *a)
{
    int present;
    cfw_lock();
    present = a->act[0] == A_BACK || a->act[0] == A_CANCEL;
    cfw_unlock();
    return present;
}

/* ---- select -------------------------------------------------------------- */

static void work(void *arg);

static void start_job(BdApp *a, int job, int arg)
{
    if (cfw_job(work, 0, a)) return;
    a->job = job; a->job_arg = arg; a->busy = 1; a->msg[0] = 0;
}

int bd_select(BdApp *a, int row)
{
    int act, arg;
    if (!a || row < 0 || row >= (int)BD_ROWS_MAX) return 0;
    cfw_lock();
    act = a->act[row]; arg = a->arg[row];
    switch (act) {
    case A_BACK:
        a->offset = 0;
        a->page = a->page == P_FAULT ? P_ECU : P_MAIN;
        if (a->page == P_ECU) a->dstate = D_NONE;
        break;
    case A_NEXT:
    case A_PREV: a->offset = arg; break;                /* arg = first item of the target page */
    case A_ECU: a->ecu_sel = arg; a->page = P_ECU; a->offset = 0; break;
    case A_FAULT:
        a->fault_sel = arg; a->page = P_FAULT; a->offset = 0; a->dn = 0;
        a->dstate = D_NONE;
        if (!a->busy) { a->dstate = D_LOADING; start_job(a, J_DETAIL, a->ecu_sel); }
        break;
    case A_CANCEL: a->page = a->confirm_ecu < 0 ? P_MAIN : P_ECU; break;
    case A_SCAN: if (!a->busy) start_job(a, J_SCAN, 0); break;
    case A_FILTER: a->only_faults = !a->only_faults; a->offset = 0; break;
    case A_READ: if (!a->busy) start_job(a, J_READ, a->ecu_sel); break;
    case A_CLEARALL:
        if (a->busy) break;
        if (!a->n) { cpy(a->msg, sizeof a->msg, T(a, "Haz primero una diagnosis", "Run a diagnosis first")); break; }
        a->confirm_ecu = -1; a->page = P_CONFIRM;
        break;
    case A_CLEARECU:
        if (a->busy) break;
        a->confirm_ecu = a->ecu_sel; a->page = P_CONFIRM;
        break;
    case A_CONFIRM:
        if (a->busy) break;
        start_job(a, J_CLEAR, a->confirm_ecu);
        a->page = a->confirm_ecu < 0 ? P_MAIN : P_ECU;
        break;
    default: break;
    }
    cfw_unlock();
    return 0;
}

/* ---- worker -------------------------------------------------------------- */

static int bd_query(BdApp *a, unsigned addr, const unsigned char *req, unsigned n,
                    unsigned char *resp, unsigned *rn, unsigned *nrc, unsigned ms)
{
    BdTransport *t = &a->cfg.transport;
    int rc = t->query(t->ctx, addr, req, n, resp, rn, nrc, ms);
    const char *s = t->status ? t->status(t->ctx) : "";
    if (s[0]) cfw_log("%s", s);                  /* why a request or the session failed */
    return rc;
}

static void set_progress(BdApp *a, const char *text)
{
    cfw_lock();
    cpy(a->progress, sizeof a->progress, text);
    cfw_unlock();
    a->cfg.refresh();
}

static void read_dtc(BdApp *a, unsigned idx)
{
    unsigned char resp[512u];
    unsigned rn = 0, nrc = 0, total = 0;
    BdDtc tmp[BD_MAX_DTC];
    char proto;
    unsigned addr;
    int r, n = -1;
    cfw_lock();
    proto = a->ecu[idx].proto; addr = a->ecu[idx].addr;
    cfw_unlock();
    r = proto == 'U' ? bd_query(a, addr, BD_REQ_UDS_DTC, 3, resp, &rn, &nrc, 3000u)
                     : bd_query(a, addr, BD_REQ_KWP_DTC, 4, resp, &rn, &nrc, 3000u);
    if (r == 0) n = proto == 'U' ? bd_dtc_uds(resp, rn, tmp, BD_MAX_DTC, &total)
                                 : bd_dtc_kwp(resp, rn, tmp, BD_MAX_DTC, &total);
    cfw_lock();
    if (n < 0) { a->ecu[idx].state = 2; a->ecu[idx].count = a->ecu[idx].total = 0; a->ecu[idx].cut = 0; }
    else {
        a->ecu[idx].state = 1; a->ecu[idx].count = (unsigned)n; a->ecu[idx].total = total;
        a->ecu[idx].cut = proto == 'U' && rn == BD_CUT;   /* KWP states its count */
        memcpy(a->ecu[idx].dtc, tmp, (unsigned)n * sizeof tmp[0]);
    }
    cfw_unlock();
}

static void save_report(BdApp *a, const char *name)
{
    char *text;
    unsigned i, k, at = 0, cap;
    cfw_lock();
    for (cap = i = 0; i < a->n; i++) cap += 48u + a->ecu[i].count * 16u;
    text = (char *)malloc(cap + 1u);
    for (i = 0; text && i < a->n; i++) {
        const BdEcu *e = &a->ecu[i];
        at += (unsigned)snprintf(text + at, cap + 1u - at, "ECU\t%02X\t%c\t%s\t%u\n", e->addr, e->proto,
                                 e->def ? e->def->sgbd : "-", e->total);
        for (k = 0; k < e->count; k++)
            at += (unsigned)snprintf(text + at, cap + 1u - at, "DTC\t%06lX\t%02X\n", e->dtc[k].code, e->dtc[k].status & 0xffu);
    }
    cfw_unlock();
    if (!text || cfw_file_write(CFW_DATA, name, text, at)) cfw_log("%s not written", name);
    free(text);
}

/* CAS.PRG STATUS_FAHRGESTELLNUMMER. Keep the VIN local to this call. */
static int vehicle_series(BdApp *a, char series[4])
{
    static const unsigned char req[] = {0x22, 0x10, 0x10};
    unsigned char r[512];
    unsigned n = 0, nrc, i;
    char line[32];
    BdFile fp;
    int rc = bd_query(a, 0x40, req, 3, r, &n, &nrc, 500);
    if (rc < 0) return -1;
    if (rc || n != 20 || memcmp(r, "\x62\x10\x10", 3)) return 0;
    for (i = 3; i < n; ++i)
        if (!r[i] || !strchr("0123456789ABCDEFGHJKLMNPRSTUVWXYZ", r[i])) return 0;
    if (bd_open(&fp, "types.txt")) return 0;
    while (bd_line(&fp, line, sizeof line)) {
        if (strlen(line) >= 8 && !memcmp(line, r + 6, 4) && line[4] == ' ' && line[5] == 'E') {
            memcpy(series, line + 5, 3);
            break;
        }
    }
    return 0;
}

/* Every open goes through here so a failure always leaves its cause in the log. */
static int open_transport(BdApp *a, int allow_clear)
{
    BdTransport *t = &a->cfg.transport;
    int rc = t->open(t->ctx, allow_clear);
    const char *s = t->status ? t->status(t->ctx) : "";
    if (rc || s[0]) cfw_log("transport open rc=%d %s", rc, s);
    return rc;
}

/* Intersect responders with the original physical address lists. Never
 * allow a functional destination into the individual fault/clear paths. */
static int discover_vehicle(BdApp *a, unsigned addr[2][160], unsigned na[2], char series[4])
{
    unsigned char seen[2][256] = {{0}};
    unsigned p, i, count[2] = {0, 0}, responders = 0;
    BdTransport *t = &a->cfg.transport;
    if (vehicle_series(a, series) < 0 || t->discover(t->ctx, 'K', seen[0]) < 0 ||
        (!series[0] && t->discover(t->ctx, 'U', seen[1]) < 0)) return -1;
    for (p = 0; p < 2; ++p)
        for (i = 0; i < na[p]; ++i) {
            unsigned id = addr[p][i];
            if (id >= 256 || id == 0xdf || id == 0xef) continue;
            if (seen[p][id]) ++responders;
            /* Probe the physical engine even if the group reply missed it.
             * An extra probe must never count towards the fast scan threshold. */
            if (seen[p][id] || (id == 0x12 && (!p || (!series[0] && !seen[0][id]))))
                addr[p][count[p]++] = id;
        }
    /* Reject sparse replies and a missing CAS after a successful CAS read. */
    cfw_log("discovery responders=%u engine12 KWP=%u UDS=%u",
            responders, (unsigned)seen[0][0x12], (unsigned)seen[1][0x12]);
    if (responders < 3 || (series[0] && !seen[0][0x40])) return 0;
    na[0] = count[0]; na[1] = count[1];
    return 1;
}

static void do_scan(BdApp *a)
{
    unsigned addrs[2][160], na[2], i, p, step = 0, steps;
    char pb[64];
    int quit = 0, rc;
    static const char kinds[2] = {'K', 'U'};
    cfw_lock(); a->n = 0; a->offset = 0; cfw_unlock();
    if ((rc = open_transport(a, 0)) != 0) {
        cfw_lock();
        snprintf(a->msg, sizeof a->msg, T(a, "Sin acceso al servicio de diagn\xc3\xb3stico (E%d)",
                                             "Diagnosis service unavailable (E%d)"), -rc);
        cfw_unlock();
        return;
    }
    for (p = 0; p < 2; p++) na[p] = bd_catalog_addresses(&a->cat, kinds[p], NULL, addrs[p], 160u);
    if (a->cfg.transport.discover) {
        char series[4] = {0};
        int fast;
        set_progress(a, T(a, "Identificando el coche", "Identifying vehicle"));
        fast = discover_vehicle(a, addrs, na, series);
        if (fast < 0) {
            BdTransport *t = &a->cfg.transport;
            t->close(t->ctx);
            if (open_transport(a, 0)) {
                cfw_lock();
                cpy(a->msg, sizeof a->msg, T(a, "Error de transporte", "Transport error"));
                cfw_unlock();
                return;
            }
        }
        if (fast <= 0)
            for (p = 0; p < 2; p++) na[p] = bd_catalog_addresses(&a->cat, kinds[p], NULL, addrs[p], 160u);
        cfw_lock();
        snprintf(a->msg, sizeof a->msg, "%s%s%s", series, series[0] ? " - " : "",
                 fast > 0 ? T(a, "Unidades detectadas", "Detected units")
                          : T(a, "Barrido completo", "Full scan"));
        cfw_unlock();
    }
    steps = na[0] + na[1];
    for (p = 0; p < 2 && !quit; p++) {
        for (i = 0; i < na[p] && !quit; i++) {
            unsigned char resp[512u];
            unsigned rn = 0, nrc = 0, diag = 0, dup, k;
            unsigned long index = 0;
            char var[5] = "*";
            const BdEcuDef *def = NULL;
            int r, ok;
            step++;
            quit = cfw_job_cancelled();
            snprintf(pb, sizeof pb, T(a, "Diagnosis %u/%u (%u unidades)", "Diagnosis %u/%u (%u units)"),
                     step, steps, a->n);
            set_progress(a, pb);
            {
                unsigned timeout = addrs[p][i] == 0x12 ? 1500u : 500u;
                unsigned tries = addrs[p][i] == 0x12 ? 2u : 1u;   /* the engine may miss the first request */
                do {
                    r = bd_query(a, addrs[p][i], p ? BD_REQ_UDS_IDENT : BD_REQ_KWP_IDENT,
                                 p ? 3u : 2u, resp, &rn, &nrc, timeout);
                    if (addrs[p][i] == 0x12)
                        cfw_log("engine12 ident proto=%c rc=%d bytes=%u nrc=%02X", kinds[p], r, rn, nrc);
                } while (r == 2 && --tries && !cfw_job_cancelled());
            }
            if (r != 0) continue;
            ok = p == 0 ? bd_ident_kwp(resp, rn, &diag, var) == 0
                        : bd_ident_uds(resp, rn, &index) == 0;
            if (!ok) continue;
            if (p == 1) diag = (unsigned)index;
            dup = 0;
            for (k = 0; k < a->n; k++) if (a->ecu[k].addr == addrs[p][i]) dup = 1;
            if (dup || a->n >= BD_MAX_ECU) continue;
            def = bd_catalog_find(&a->cat, kinds[p], addrs[p][i], diag, p == 0 ? var : NULL, NULL);
            cfw_lock();
            memset(&a->ecu[a->n], 0, sizeof a->ecu[0]);
            a->ecu[a->n].def = def; a->ecu[a->n].addr = addrs[p][i]; a->ecu[a->n].proto = kinds[p];
            k = a->n++;
            cfw_unlock();
            read_dtc(a, k);
        }
    }
    cfw_lock();
    if (!a->n) {
        const char *s = a->cfg.transport.status ? a->cfg.transport.status(a->cfg.transport.ctx) : "";
        if (!strncmp(s, "registry ", 9)) s += 9;    /* offered instances, short enough for the row */
        snprintf(a->msg, sizeof a->msg, "%s%s%.*s%s", T(a, "Sin respuesta", "No unit answered"),
                 s[0] ? " (" : "", (int)strcspn(s, ";") > 36 ? 36 : (int)strcspn(s, ";"), s, s[0] ? ")" : "");
    }
    cfw_unlock();
    a->cfg.transport.close(a->cfg.transport.ctx);
    save_report(a, "last.txt");
}

static void do_read(BdApp *a, int idx)
{
    if (open_transport(a, 0)) return;
    read_dtc(a, (unsigned)idx);
    a->cfg.transport.close(a->cfg.transport.ctx);
    save_report(a, "last.txt");
}

static void do_detail(BdApp *a, int idx)
{
    unsigned char resp[512], q[3] = {0x17, 0, 0};
    unsigned rn = 0, nrc = 0, i, n = 0, addr, fault;
    unsigned long code;
    char proto, sgbd[20] = "";
    BdDetail d;
    BdDetailOut out;
    int spanish, r, state = D_NA;
    char lines[BD_DETAIL_UW + 4][BD_ROW_MAX];
    cfw_lock();
    proto = a->ecu[idx].proto; addr = a->ecu[idx].addr; fault = (unsigned)a->fault_sel;
    code = a->ecu[idx].dtc[fault].code; spanish = a->spanish;
    if (a->ecu[idx].def) cpy(sgbd, sizeof sgbd, a->ecu[idx].def->sgbd);
    cfw_unlock();
    if (proto == 'K' && sgbd[0] && bd_catalog_detail(sgbd, code, &d) == 0) {
        q[1] = (unsigned char)(code >> 8); q[2] = (unsigned char)code;
        state = D_ERR;
        if (!open_transport(a, 0)) {
            r = bd_query(a, addr, q, 3, resp, &rn, &nrc, 3000u);
            a->cfg.transport.close(a->cfg.transport.ctx);
            if (r == 0 && resp[0] == 0x57 && rn >= 5 && ((unsigned)resp[2] << 8 | resp[3]) == (code & 0xffffu) &&
                bd_detail_decode(resp, rn, &d, &out) == 0) {
                char b[100];
                if (out.has_hfk) { snprintf(b, sizeof b, spanish ? "Frecuencia: %u veces" : "Frequency: %u times", out.hfk); cpy(lines[n++], BD_ROW_MAX, b); }
                if (out.has_km) { snprintf(b, sizeof b, spanish ? "Kilometraje: %lu km" : "Mileage: %lu km", out.km); cpy(lines[n++], BD_ROW_MAX, b); }
                if (out.has_lz) { snprintf(b, sizeof b, spanish ? "Contador LZ: %u" : "LZ counter: %u", out.lz); cpy(lines[n++], BD_ROW_MAX, b); }
                for (i = 0; i < out.n && n < BD_DETAIL_UW + 4; i++) {
                    const char *unit = d.u[i].unit;
                    if (!strcmp(unit, "-") || !strcmp(unit, "hex")) unit = "";
                    snprintf(b, sizeof b, d.u[i].kind == 2 ? "%.36s: 0x%s %s" : "%.36s: %s %s", d.u[i].name, out.text[i], unit);
                    cpy(lines[n++], BD_ROW_MAX, b);
                }
                state = D_OK;
            }
        }
    }
    cfw_lock();
    if (a->page == P_FAULT && a->ecu_sel == idx && (unsigned)a->fault_sel == fault) {
        a->dstate = state; a->dn = n;
        for (i = 0; i < n; i++) memcpy(a->dl[i], lines[i], BD_ROW_MAX);
    }
    cfw_unlock();
}

static void do_clear(BdApp *a, int which)
{
    unsigned i, from, to, cleared = 0, failed = 0;
    int rc;
    char b[96];
    save_report(a, "before-clear.txt");
    if ((rc = open_transport(a, 1)) != 0) {
        cfw_lock();
        snprintf(a->msg, sizeof a->msg, T(a, "Sin acceso al servicio de diagn\xc3\xb3stico (E%d)",
                                             "Diagnosis service unavailable (E%d)"), -rc);
        cfw_unlock();
        return;
    }
    cfw_lock();
    from = which < 0 ? 0u : (unsigned)which; to = which < 0 ? a->n : (unsigned)which + 1u;
    cfw_unlock();
    for (i = from; i < to && !cfw_job_cancelled(); i++) {
        unsigned char resp[512u];
        unsigned rn = 0, nrc = 0, addr;
        char proto;
        int r;
        cfw_lock(); addr = a->ecu[i].addr; proto = a->ecu[i].proto; cfw_unlock();
        snprintf(b, sizeof b, T(a, "Borrando %u/%u", "Clearing %u/%u"), i - from + 1u, to - from);
        set_progress(a, b);
        r = proto == 'U' ? bd_query(a, addr, BD_REQ_UDS_CLEAR, 4, resp, &rn, &nrc, 5000u)
                         : bd_query(a, addr, BD_REQ_KWP_CLEAR, 3, resp, &rn, &nrc, 5000u);
        if (r == 0) cleared++; else failed++;
        read_dtc(a, i);                                  /* verify */
    }
    a->cfg.transport.close(a->cfg.transport.ctx);
    cfw_lock();
    {
        unsigned left = 0;
        for (i = from; i < to; i++) left += a->ecu[i].total;
        snprintf(a->msg, sizeof a->msg, T(a, "Borrado: %u ok, %u rechazadas, quedan %u", "Cleared: %u ok, %u rejected, %u left"),
                 cleared, failed, left);
    }
    cfw_unlock();
    save_report(a, "last.txt");
}

/* The job of cfw_job: the app thread keeps answering the menu meanwhile. */
static void work(void *arg)
{
    BdApp *a = (BdApp *)arg;
    int job, jarg;
    cfw_lock();
    job = a->job; jarg = a->job_arg;
    cfw_unlock();
    if (job == J_SCAN) do_scan(a);
    else if (job == J_READ) do_read(a, jarg);
    else if (job == J_CLEAR) do_clear(a, jarg);
    else if (job == J_DETAIL) do_detail(a, jarg);
    cfw_lock();
    a->job = J_NONE; a->busy = 0; a->progress[0] = 0;
    cfw_unlock();
    a->cfg.refresh();
}

/* ---- lifecycle ----------------------------------------------------------- */

BdApp *bd_create(const BdConfig *cfg)
{
    BdApp *a = (BdApp *)calloc(1, sizeof *a);
    if (!a) return NULL;
    a->cfg = *cfg;
    a->confirm_ecu = -1;
    a->cat_ok = bd_catalog_load(&a->cat) == 0;
    return a;
}

void bd_language(BdApp *a, int spanish)
{
    cfw_lock(); a->spanish = spanish ? 1 : 0; cfw_unlock();
}

int bd_idle(BdApp *a)
{
    int idle;
    cfw_lock(); idle = !a->busy && !a->job; cfw_unlock();
    return idle;
}

unsigned bd_ecu_count(BdApp *a)
{
    unsigned n;
    cfw_lock(); n = a->n; cfw_unlock();
    return n;
}
