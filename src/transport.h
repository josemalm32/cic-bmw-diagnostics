#ifndef BD_TRANSPORT_H
#define BD_TRANSPORT_H
#include "app.h"
/* Real transport: the shared diagnosis service of CFW. Used only from the job.
 * Clear-DTC is gated by app.c. */
void bd_car_transport(BdTransport *t);
#endif
