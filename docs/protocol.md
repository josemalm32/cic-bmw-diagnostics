# Protocol and discovery

| Step | KWP2000 (E series) | UDS (F series) |
|---|---|---|
| Ident request | `1A 80` | `22 F1 50` |
| Ident reply | `5A 80 <8 bytes> <diag16> <var 2 ASCII>...` (DDE in the car: diag `0010`, var `5744`) | `62 F1 50 <index24>` (EdiabasLib oracle, F01) |
| Catalog key | address + diag + var (`*` = any) | address + index |
| Fault read | `18 02 FF FF` -> `58 NN {code16 status}*NN` | `19 02 0C` -> `59 02 mask {code24 status}*` |
| Clear | `14 FF FF` -> `54 FF FF` | `14 FF FF FF` -> `54` |

The shared service of CFW finds the tester address: FA, F7, F4 and then the other `06/E0`..`06/FE` instances the CIC offers,
taking the one that reaches the engine (12). On the E90, F7 and FA reach PT-CAN and F4 only K-CAN. On the E60 family F7, FA and F4
leave the engine silent and F2 reaches it: there the service keeps a second session for the units that only answer the first tester. Chassis (`BAUREIHE`) in T_GRTB is not exclusive:
E87 SGBDs such as JBBF87 serve E90 too, so the scan matches by identity and ignores the chassis.

KWP status byte: bit 6 present, bit 5 stored, bit 7 warning lamp. UDS uses the ISO 14229 bits
(0 test failed, 2 pending, 3 confirmed, 7 warning indicator). Records with none of bits 0, 2 and 3 are not faults and
are discarded, also when a unit ignores the mask of the request.

## Automatic discovery

Since 0.2.0 the plugin reads CAS 40 / 22 10 10, VIN characters 4-7 mapped
through catalog/types.txt (unique W codes from local NCS E-series AT tables).
E89X IDENT_FUNKTIONAL uses EF / 1A 80. For unknown series also try F01
DF / 22 F1 50. The physical engine address 12 is probed directly even when absent from group replies (1500 ms). Other physical identification requests have a 500 ms timeout. Other physical addresses need a validated group reply for the fast scan. Below three candidates, missing known CAS or transport
failure triggers the full scan. This cannot detect all partial replies.
The minimum count is checked before individual identification. A lost connection
is opened again by the shared service and the read repeated once; after three requests in a row without a connection the scan stops waiting for the service.
Requests that change the car are sent only once.
Since 0.2.1 the complete scan is only a fallback. The chassis helps select the protocol,
while identity matching keeps shared ECUs eligible. No VIN is persisted.

## Extended data (KWP `17 <code16>` -> `57 01 <code16> <status> <body>`)

Layout is not uniform. `tools/bmw_detail.py` feeds a response of distinct bytes to the PRG job
`FS_LESEN_DETAIL`, finds where the frequency (HFK), LZ counter and km (x8) are, takes the environment
list per fault from `FORTTEXTE` (UW_1..24, DDE family) or `FUMWELTMATRIX`, and keeps an SGBD only if our
decoding equals the oracle on three faults (171 of 375 KWP SGBDs; DDE D73N57B0 included). Failures:
variable art/symptom bytes, digital bit environments, positions not found. Those units show "format not
verified" instead of guessing. KWP status byte: bit6 present, bit5 stored, bit7 lamp.
