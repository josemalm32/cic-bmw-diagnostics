#ifndef BD_TRANSPORT_SHARED_H
#define BD_TRANSPORT_SHARED_H
#include "app.h"
/* Real transport: the shared diagnosis service of CFW (cicfw/diagc.h). Used only
 * from the worker thread. Clear-DTC is gated by app.c. */
void bd_shared_transport(BdTransport *t);
#endif
