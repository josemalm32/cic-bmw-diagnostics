# Architecture and catalog

## Runtime

BMW Diagnostics is an isolated CFW app (`type=app`, one `app.so`, framework ABI 7). CFW runs it in a process of its own and
gives it everything it uses: the BMW list, files, a background job and the car. It links no library and uses no QNX header.

| Part | Thread | Role |
| --- | --- | --- |
| `src/main.c` | app | Entry points of the app: rows, select, Back policy, language |
| `src/app.c` | app + job | Page model (rows and actions) and the diagnosis job |
| `src/proto.c` | job | Identification and fault parsers, requests |
| `src/catalog.c` | job | Reads `ecus.tsv`, fault texts and extended-data layouts |
| `src/transport.c` | job | Requests to the car through CFW's shared diagnosis service |

`third_party/cfw-diag/` is a verbatim copy of the diagnosis service of CFW and its client. Only the tests build it (see
`SOURCE.txt`).

The app thread never waits for the car. `select` only changes the page model or queues work (scan, read, clear, extended data).
The CFW job runs it and the next tick repaints the list. `cfw_lock` protects what both threads use.

### Pages

Four pages: unit list, unit, fault and clear confirmation. `bd_rows` renders the current page as rows of
the native BMW list (up to 32 rows of 64 bytes) and remembers the action of each row for `bd_select`.

| Page | Rows |
| --- | --- |
| Unit list | Automatic diagnosis (or progress), summary, Show filter, units sorted by faults, Clear all faults |
| Unit | Back, name, fault count with protocol and address, faults, Read again, Clear faults of this unit |
| Fault | Back, code and state, description, status, extended data |
| Clear faults | Cancel, confirmation, conditions |

Lists longer than the page get *Previous* and *Next* rows; the actions at the end of a page stay visible.

Pages with a Back or Cancel row handle the iDrive BACK themselves: the first row of the last render decides it and the app
tells CFW with `cfw_hmi_own_back`.

## Catalog

The catalog is plain text derived from the EDIABAS PRG files and committed in `catalog/`:

| File | Content |
| --- | --- |
| `ecus.tsv` | 802 rows: series, protocol, address, variant, diagnostic index, SGBD, group, name |
| `dtc/<SGBD>.txt` | 566 fault tables: code and text |
| `detail/<SGBD>.txt` | 171 extended-data layouts (KWP) |
| `types.txt` | CAS VIN type keys mapped to E-series chassis |

CFW installs the files of an app in one folder, so the package holds `dtc-<SGBD>.txt` and `detail-<SGBD>.txt`.

```powershell
python tools/bmw_catalog.py C:/EDIABAS/Ecu C:/EDIABAS/EnglishEcu catalog
python tools/bmw_detail.py        # learns and checks the extended-data layouts
```

`bmw_catalog.py` reads `T_GRTB` (`ZUORDNUNGSTABELLE`, `...UDS`, `...HYBRID`) for the units of every E and
F series and the `FORTTEXTE` table of each SGBD. `bmw_detail.py` feeds the PRG job `FS_LESEN_DETAIL` a
response of distinct bytes in EdiabasLib, finds frequency, LZ counter, mileage and environment values,
and keeps a layout only when its decoding equals EdiabasLib on three faults.

PRG files, EdiabasLib and anything vehicle-specific stay in `private/` and never go into Git.

## Build

It needs Docker with the free SH4 GCC image of CFW and the CFW SDK 0.12.0 or later in `CFW_SDK` (default
`../cic-plugin-framework/out/sdk`). `docs/apps.md` of the SDK tells how to get the compiler. No QNX SDK is used.

```powershell
python tools/run_host_tests.py    # page model, job and parsers against a simulated car
python tools/build.py             # app.so + ZIP in out/
```

The ZIP holds `plugins/bmw-diagnostics/` with `plugin.ini`, `app.so`, the catalog and the licences.
