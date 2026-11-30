# Embedded Code Standard

## Scope and module boundaries

- Keep CubeMX owned peripheral setup in `STM32/hall_angle_estimator/Core` and independent application modules under `STM32/hall_angle_estimator/Modules`.
- Give a module its own `Inc` and `Src` directories when it has a stable public interface. Add narrower subdirectories only when they make a growing module easier to navigate.
- Group code by responsibility. A source file may contain several small private helpers when they share state and a timing path; line count alone is not a reason to split it.
- Name files and public functions for the capability they provide. Do not describe planned angle calculations as implemented behavior.

## Public interfaces and configuration

- Expose only parameters that affect behavior. Remove values that are merely illustrative or are never consumed.
- Keep motor configuration grouped in the application. Document which fields are required and which zero initialized fields select a defined default. Validate required fields and unsupported combinations at initialization.
- Put public constants, types, units, defaults, and feature switches in public headers. Keep register flag masks and other implementation only constants in the corresponding source file.
- Make units explicit in function names or contracts. A status must distinguish unavailable data from a physical zero.
- Do not store or calculate derived quantities on every Hall transition when consumers can request them from a coherent snapshot.

## Timing and optional diagnostics

- Keep the capture ISR bounded and free of division, floating point, text logging, blocking calls, dynamic allocation, and unrelated work.
- Use captured timer values for event timing. Treat ISR latency and execution cycles as separate measurements.
- Compile optional instrumentation out by default. A disabled feature must not touch DWT registers or add branches and statistics updates to the ISR. Describe the build switch and its cost when enabled.
- Prefer an evident implementation that meets measured timing requirements. Add micro optimizations only to address an observed limit.

## Generated files and build integration

- Edit generated source only inside `USER CODE` sections. If a generated line outside those sections must change, update the `.ioc`, regenerate with CubeMX, and review the diff.
- Modules outside `Core` must be present in both Debug and Release source paths, and their public `Inc` directory must be present in both compiler include paths. Recheck these paths after CubeMX regeneration.
- Do not edit vendor HAL/LL code to implement application behavior.

## Review and evidence

- Run the host tests and an STM32 build after source moves, public API changes, or build setting changes. Record the command, result, and what the test environment does not simulate.
- Review the diff for stale names, duplicate objects, generated file churn, warnings, and accidental changes outside the requested scope.
- Report hardware timing, electrical noise, and ISR cycle budgets as unverified until measured on the target board.
