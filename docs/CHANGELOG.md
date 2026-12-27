# Changelog

Versions follow `version` in `packaging/plugin.ini`.

## 0.5.2 - Clearing faults, and the engine of the E60 family

- Faults of KWP control units are cleared with `14 FF FF`, the request BMW uses for all of them. Some units refused the
  earlier `14 FF 00` or did nothing.
- When the diagnosis service is not available, the code comes first in the text: the end of the line did not fit on the page.
- With CFW 0.12.3, the scan finds the engine and other units that only answer through another tester, as on the E60 family.

## 0.5.1 - Second try for the engine

- When the engine ECU does not answer the first identification request, it is asked once more. It was sometimes missing from
  the list until the next scan.

## 0.5.0 - Isolated app

- The app runs in a process of its own instead of inside the BMW interface. A failure of the app no longer restarts the CIC.
- It is built with a free SH4 GCC and the CFW SDK, without the QNX SDK.
- The pages, the catalog and the way of reading and clearing faults are the same.
- Needs CFW 0.12.0.

## 0.4.0 - Shared diagnosis

- The app reads the car through the shared diagnosis service of CFW instead of a connection of its own, so it no longer
  collides with BMW Alerts or the Live Monitor. The app on the screen goes first.
- The route to the units is found once and serves every app.
- Clearing faults is still sent only once and never repeated by itself.
- Needs CFW 0.11.0.

## 0.3.3 - Only real faults on F series

- UDS units: only pending and confirmed faults are read and counted. The list used to include every code the unit
  knows whose self-test had not finished, so a healthy car could show more than a thousand faults.
- UDS faults are shown as *Present*, *Stored* or *Pending*.
- When a fault list does not fit in one answer the count ends in `+` instead of looking exact.

## 0.3.2 - A diagnosis survives lost connections

- When the connection with the CIC's diagnosis service is lost, the app reconnects and repeats the read instead
  of leaving the remaining units out of the list. Clearing faults is never repeated by itself.
- Notices about an earlier session, an error from one unit or a very long fault list no longer end the diagnosis.
- Very long fault lists show the faults that fit.
- The plugin log records why each request or connection failed.

## 0.3.1 - Automatic diagnosis route

- The app finds by itself the diagnosis tester that reaches the car's units: F7, FA, F4 and then the other
  instances offered by the CIC. Cars that do not offer F7 no longer stop at *Diagnosis service unavailable*.
- *No unit answered* shows the diagnosis instances the CIC offers. The plugin log records them with the result
  per tester.
- *Diagnosis service unavailable* shows a code: E1 connection failed, E2 network off, E3 service not ready.
  The plugin log records the cause.

## 0.3.0 - Clearer menus

- Unit list: units with faults first (most faults on top), then unreadable, then clean units.
- Unit list: summary *N units · M faults* under the scan row and a **Show** row that switches between all
  units and only units with faults. *Clear all faults* moves to the end and appears after a diagnosis.
- Unit page: fault count with protocol and address under the name; *Read again* and *Clear faults of this
  unit* move to the end of the list.
- Host test runner puts the compiler's runtime first on `PATH` on Windows.

## 0.2.4

- Scan logging goes through the CFW host log.

## 0.2.2

- Automatic discovery: CAS vehicle type, functional identification and direct identification of the
  engine unit, with a full address sweep as fallback.
- Back navigation integrated with the CFW Back policy.
- Vehicle photo and PolyForm Noncommercial license.

## 0.2.0

- Fault list shows code and state; the fault page reads the extended data (frequency, mileage, LZ counter,
  environment values) on opening.

## 0.1.0

- Native BMW HMI plugin: scan, fault list, fault text from the catalog, clear per unit or all with
  confirmation and report.
- E/F-series catalog generated from the EDIABAS PRG files.
