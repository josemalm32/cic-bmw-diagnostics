# Architecture and catalog

## Runtime

BMW Diagnostics is a CFW `native` module (`bmw_diagnostics.so`, module ABI 1, framework ABI 6). It is
loaded into the CFW runtime and needs no renderer or child process.

| Part | Thread | Role |
| --- | --- | --- |
| `src/module.c` | HMI | CFW adapter: rows, select, Back policy, language |
| `src/app.c` | HMI + worker | Page model (rows and actions) and the diagnosis worker |
| `src/proto.c` | worker | Identification and fault parsers, requests |
| `src/catalog.c` | worker | Loads `catalog/ecus.tsv`, fault texts and extended-data layouts |
| `src/transport_shared.c` | worker | Client of CFW's shared diagnosis service (`cfwdiagd`) |
| `third_party/cfw-diag/` | | Verbatim copy of the CFW client: `diag.h`, `diagc.h`, `module.h`, `client.c`, `moip.c`, `net.h`; `diagd.c` for the tests (see `SOURCE.txt`) |

The HMI thread never waits for the car. `select` only changes the page model or
queue a job (scan, read, clear, extended data); the worker runs it and asks CFW to refresh the list.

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

`CICFW_MOD_EV_BACK_POLICY` is answered from the first row of the last render: pages with a Back or
Cancel row handle the iDrive BACK themselves.

## Catalog

The catalog is plain text derived from the EDIABAS PRG files and committed in `catalog/`:

| File | Content |
| --- | --- |
| `ecus.tsv` | 802 rows: series, protocol, address, variant, diagnostic index, SGBD, group, name |
| `dtc/<SGBD>.txt` | 566 fault tables: code and text |
| `detail/<SGBD>.txt` | 171 extended-data layouts (KWP) |
| `types.txt` | CAS VIN type keys mapped to E-series chassis |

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

```powershell
python tools/run_host_tests.py    # page model, worker and parsers against a simulated car
python tools/build.py --sh4       # SH4 module + ZIP in out/
```

The ZIP holds `plugins/bmw-diagnostics/` with `plugin.ini`, `bmw_diagnostics.so` and the catalog.
