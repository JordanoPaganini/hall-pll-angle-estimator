# Changelog

Changes that affect use or maintenance of the firmware are recorded here. Versions follow Semantic Versioning. An entry describes the reviewed source state; a release tag is created separately.

## [v1.2.0] - Unreleased (pending approval)

- Add a Hall edge driven digital PLL with a 10 kHz predictor, timestamped angle, relative mechanical position and explicit estimate validity.
- Add optional relative Hall sector calibration with candidate tables per direction. Publish electric angle, speed and validity, with direction available on demand.
- Add optional SWO terminal diagnostics with cumulative severity levels, selectable details and persistent fatal status.
- Add a SimNodus bench and operational notes, with firmware intentionally unloaded.
- Record host checks and STM32 Debug/Release builds in the Portuguese code guides. Motor calibration, timing and energy efficiency remain subject to simulation and hardware validation.

## [v1.1.0] - Unreleased Hall acquisition milestone

### Added

- Capture both edges of the three Hall signals independently with TIM2 CH1/CH2/CH3 on PA0/PA1/PA2. TIM2 CH4 supplies the stopped rotor deadline without GPIO polling.
- Validate six configurable Hall states and adjacent transitions, determine the electrical sector, diagnose direction and reversals, and count invalid or ambiguous events.
- Publish a coherent snapshot with capture timestamp, valid interval in timer ticks, stopped state, direction, and diagnostic counters. Handle the first capture, timer wraparound, restart, and a one second default timeout.
- Calculate nonnegative electrical speed in rad/s, mechanical speed in rad/s, and mechanical speed in rpm only when the corresponding API is called.
- Add host tests for sequence handling, timing, clock derivation, timeout, invalid states, speed calculations, and optional ISR instrumentation.

### Changed

- Keep the motor parameters together in `main()`. Only pole pairs and the forward Hall sequence are required; signal inversion and timeout have documented defaults. The unused maximum rpm parameter was removed.
- Derive the TIM2 counter frequency from the active APB1 clock and timer prescaler during initialization. Keep ISR profiling compiled out by default; enabling `HALL_ENCODER_PROFILE_ISR=1` adds DWT cycle statistics for measurement builds.
- Place application modules under `Modules/HallEncoder/Inc` and `Modules/HallEncoder/Src`, with source and include paths configured for Debug and Release. The public names distinguish Hall acquisition from the derived rotor measurements.
- Add separate Portuguese code guides for Hall acquisition and rotor calculations, and record the related documentation and embedded code standards in `.codex/`.

### Validation

- GCC host tests pass with profiling disabled and enabled.
- STM32CubeIDE Release and Debug builds pass without errors or warnings. Hardware capture, electrical noise tolerance, and worst case ISR time still require board or HIL measurements.

## [v1.0.0] - Initial project

- Established the STM32CubeMX/CubeIDE firmware base and repository conventions. Functional Hall acquisition was introduced in v1.1.0.
