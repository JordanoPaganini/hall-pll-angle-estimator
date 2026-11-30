# SimNodus working notes

## Entry points

- Verified installation: `C:\Users\anaca\Desktop\Jordano Paganini\SimNodus-0.20.0` (version 0.20.0, checked 2026-11-29).
- Circuit: `simulation/hall-bench.snx`. Open it in SimNodus; the saved circuit intentionally has no firmware on either MCU.
- Local manuals next to the executable: `AUTOMATION.md` (automation/MCP), `MICROCONTROLLER.md` (emulator capabilities), `USER-GUIDE.md` (UI). Search the relevant section before reading entire manuals.
- Official repository: https://github.com/RicardoKers/SimNodus . Prefer the installed version's manuals when `main` differs.
- Engineering decision and future validation scope: the **Bancada de simulação sem motor** section in https://app.notion.com/p/3e0e56aa8ef981828284c34cbb3a051f . Do not rewrite the PLL documentation as part of simulator maintenance.

## Efficient automation

Prefer the bundled MCP server, `simnodus-cli.exe mcp`, over mouse automation. It uses newline-delimited JSON-RPC on stdin/stdout: initialize, send `notifications/initialized`, then `tools/list` / `tools/call`. This was exercised through a temporary Python subprocess client; no global Codex configuration was changed. Keep the same server process for dependent edits: headless sessions start with an empty project.

For visible work, start `simnodus.exe --control`, then use `simnodus-cli.exe mcp --window`. Alternatively enable **Tools > Allow External Control** in an existing window. It is disabled again each application session. Do not discard an unsaved user project. A window server reconnects for each call. External control uses a local named pipe, not a network service.

The CLI is a fallback using the same commands/backend: `commands`, `describe TYPE`, `inspect FILE`, `check FILE`, `exec FILE.jsonl`; `connect FILE.jsonl` controls the window. MCP tool names replace dots with underscores, for example `project_open`, `circuit_inspect`, `component_add`, `wire_connect`, `project_save`, `view_export` (window only). Query schemas/part descriptions rather than guessing parameters or pin names.

- Grid coordinates are integers; positive y points down. Part descriptions give pin offsets and bounds.
- Pins use `U2.PA0`; wires are orthogonal. `wire_connect` rejects obstructed routes; use explicit corners or short stubs and net labels. Identical labels electrically connect; `GND` is node zero.
- Inspect actual net membership after wiring. A successful `circuit_check` alone does not establish intended connectivity or firmware correctness.
- `project_save` creates `.snx.bak` on subsequent saves. Use `with_files: true` when packaging future firmware; do not commit machine-specific absolute firmware paths.
- `view_fit` frames the drawing; `view_export` saves PNG/SVG without needing screenshots or UI navigation.
- Avoid repeated checks: inspect the changed connections, check once after the final circuit change, export and review the drawing. Simulate only when an actual behavioral question needs verification.

## Current bench

| Net | Generator U1: ESP32-C3-DevKitM-1 | Target U2: STM32F407VET6 |
| --- | --- | --- |
| H1 | GPIO4 | PA0 / TIM2_CH1 |
| H2 | GPIO5 | PA1 / TIM2_CH2 |
| H3 | GPIO6 | PA2 / TIM2_CH3 |
| UART_ESP_TX | GPIO7, future UART1 TX | PA10, future USART1 RX |
| UART_STM_TX | GPIO10, future UART1 RX | PA9, future USART1 TX |

UART is reserved wiring: pin routing, baud rate and protocol still need future firmware. Hall edges travel on the three GPIO nets. Do not use PA2 for UART: it is already H3. ESP32 UART0 GPIO20/21 remain free for future console use.

V1 supplies 3.3 V; both devices share GND. STM32 supply/reference pins and VBAT are tied to the supply; BOOT0 is grounded. Y1 is 25 MHz, matching the existing firmware's HSE_VALUE and PLLM=25. C1/C2 are illustrative 22 pF load capacitors; the simulator does not model crystal oscillation. NRST has an emulated pull-up and is left open. This is a simulator fixture, not a production board schematic: physical crystal loading, decoupling and VCAP requirements must be designed for the real board separately.

H1/H2/H3 have voltage probes. Named nets replace long crossing wires. Preview: `simulation/hall-bench.png`.

## Timing and limits that matter

- **Transient mode does not execute MCU firmware.** Use interactive mode for future MCU work.
- The bench saves `max_step = 1 us`, `exact_edges = true`, speed 1. These are starting settings, not verified precision or performance. Default 100 us steps are too coarse to assume accurate Hall timestamps. TIM2's 84 MHz tick is about 11.90 ns; 1 us is still about 84 ticks. Characterize timestep/quantum effects against the analyzer before defining error tolerances. Exact edges do not prove equivalence to hardware.
- STM32F407 timer input filters are **not simulated** in 0.20.0. Do not claim validation of ICFilter=2 or physical noise rejection. Both-edge input capture is listed as supported; this bench has not exercised it with firmware.
- ESP32-C3 emulation is experimental. Verify generated waveforms before treating the generator as the timing reference. It needs a merged flash `.bin` starting at address zero, or the supported application image with its build's `flash_args` beside it. STM32 takes an `.elf` for STM32F407VE.
- No crystal means HSE never becomes ready. Changing the crystal without matching HSE_VALUE changes clocks and serial timing.
- The bench validates neither Hall algorithms nor PLL accuracy, ISR budgets, electrical noise, startup torque or energy efficiency. Future PLL tests also need known phase/time ground truth; three Hall levels alone do not supply it.

## Evidence from initial setup

On Windows with the installed 0.20.0: MCP initialization identified `simnodus` 0.20.0 and exposed 32 headless tools. Opened bundled `examples/01_Analog_circuits/05_RC_charging_transient.snx`, checked it (0 errors, 0 warnings), and ran a 50 ms transient. The queried source-side `V(R1.2)` stayed at 5 V; this is a basic engine/measurement smoke check, not a measured RC charging curve.

Built and saved the bench through MCP; `circuit_check` returned 0 errors and 0 warnings. `circuit_inspect` confirmed each Hall and UART net's two endpoint pins, common supply/ground, and two distinct crystal nets. Reopened it in the desktop through MCP and visually reviewed the exported PNG. No MCU firmware was created, loaded or run. No embedded build or host tests were needed because firmware and build settings were not changed.
