# BMW Diagnostics

**A fault-code tester built into the BMW CIC.** Scan every control unit of the car, read its fault
memory with plain descriptions and the stored freeze-frame data, and clear faults per unit or all at
once. Right on the original screen, with the iDrive controller. No cable, no laptop, no adapter.

Runs as an isolated [CFW](https://github.com/josemalm32/cic-plugin-framework) app on BMW E and F series cars with CIC HIGH.

![BMW Diagnostics on a CIC display: last diagnosis with 17 units and their fault counts](docs/images/cic-diagnosis.jpg)

## Highlights

- **Automatic diagnosis**: finds the control units fitted to the car and reads all their fault memories in
  one pass.
- **802 ECU variants** of the E and F series (E46 to F90), **566 fault tables** with the original BMW texts.
- **Fault details**: present, stored or pending, warning lamp, frequency, mileage, LZ counter and the environment
  values recorded with the fault (engine speed, pressures, temperatures...).
- **Safe clearing**: a confirmation page that starts on *Cancel*, a report saved before every clear, and
  a re-read afterwards to show what is left.
- **Native BMW list**: the CIC's own menu, driven like any other BMW screen. No overlay.
- KWP2000 (E series) and UDS (F series), English and Spanish following the CIC language.

## Screens

Every screen follows the same order: what you can do first, a summary, the content, and the actions
that change the car at the end of the list.

```text
Unit list                              Unit
  Automatic diagnosis                    ‹ Back
  17 units · 8 faults                    D73N57B0 Dieselelektronik
  Show: all units                        3 faults · KWP 12
  (3) D73N57B0 Dieselelektronik          4A5E  Stored
  (1) VGSG90 Verteilergetriebe           4A5F  Present  MIL
  (0) JBBF70 Junction Box                40E9  Stored
  ...                                    Read again
  Clear all faults                       Clear faults of this unit
```

- **Units with faults come first**, the unit with the most faults on top; units that could not be read
  follow, then the clean ones.
- **Show** switches between all units and only the units with faults.
- **Fault** page: code and state, description, status and the extended data read on opening.
- **Clear faults** page: Cancel first, then the confirmation with the unit or number of units.
- Long lists page with *Previous* and *Next* rows.

## Installation

Needs [CFW](https://github.com/josemalm32/cic-plugin-framework) 0.12.0 or later and `REMOTE_HMI` active.

1. Download the release ZIP that has CFW and BMW Diagnostics, and extract it to the root of a FAT32 USB stick.
2. Insert the stick with the CIC running. It installs or updates both, and restarts the CIC if something changed.
3. If CFW is already installed, the ZIP of the app alone is enough: extract it to the stick, open
   **Settings > CFW > Install and manage apps** and install **BMW Diagnostics**.
4. Open **Vehicle information > BMW Diagnostics**.

## Using it

1. Park the car with the ignition on and select **Automatic diagnosis**. Opening the app alone sends
   nothing to the car.
2. The list fills with every unit that answered and its fault count, faults first. Select **Show** to
   hide the clean units.
3. Select a unit to list its faults; select a fault for its description and freeze-frame data.
4. **Clear faults of this unit** or **Clear all faults** ask for confirmation first. The previous report is
   written to `before-clear.txt` in the app's data folder, the clear is sent and the memory is read again.

Clearing works per unit: KWP and UDS erase a whole fault memory, not a single code.

| From | Back goes to |
| --- | --- |
| Fault | Unit |
| Unit | Unit list |
| Clear faults | The list it came from, without clearing |
| Unit list | Vehicle information (iDrive BACK) |

## How it works

The app talks to the control units through CFW's shared diagnosis service, which uses the CIC's own diagnosis
route over the car's buses and serves every app through one connection (the tester address that reaches the units
is found automatically). Discovery reads the vehicle type from
the CAS, sends a functional identification to the whole bus and identifies each candidate. A full
address sweep runs automatically when the quick discovery finds too few units.

The app runs in a process of its own, apart from the BMW interface: if it fails, CFW ends it and the CIC goes on. [BMW Alerts](https://github.com/josemalm32/cic-bmw-alerts) and the
[Live Monitor](https://github.com/josemalm32/cic-live-monitor) can be installed and running at the same time.

- [Protocol and discovery](docs/protocol.md): requests, identification, extended data layout
- [Architecture and catalog](docs/architecture.md): sources, catalog generation, build
- [Changelog](docs/CHANGELOG.md)

## License

The original software is available under the [PolyForm Noncommercial License 1.0.0](LICENSE.md).
You may use, modify and share it for noncommercial purposes under those terms.
For commercial use, including sales, paid installations and bundling with a paid product
or service, contact [josemalm32](https://github.com/josemalm32) for a separate license.

See [NOTICE.md](NOTICE.md) for the required attribution and third-party terms.
