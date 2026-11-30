# Hall PLL Angle Estimator

![C](https://img.shields.io/badge/C-Embedded-00599C?logo=c&logoColor=white)
![STM32](https://img.shields.io/badge/STM32-STM32F407VET6-03234B?logo=stmicroelectronics&logoColor=white)
![Python](https://img.shields.io/badge/Python-Tools%20%26%20Analysis-3776AB?logo=python&logoColor=white)
![License](https://img.shields.io/badge/License-MIT-green.svg)

A bare-metal embedded project for reading three Hall sensor signals and estimating rotor position with a phase-locked loop (PLL).

## Overview

The project targets the STM32F407VET6 and is designed to interpret Hall states and transitions, determine rotation direction, estimate speed, and provide continuous mechanical and electrical rotor angles. Its output is intended for future integration with a field-oriented control (FOC) system.

## Technology

- C for the embedded firmware
- STM32F407VET6 target hardware
- Bare-metal execution without an RTOS
- Python for host-side tools, simulation, and analysis

## Status

Version 1.2.0 is in local review. The STM32 firmware captures Hall edges with TIM2 and runs a 10 kHz phase predictor with edge-based corrections. It publishes estimate electrical angle, electrical speed and validity. Relative mechanical angle and direction are available on demand. Optional Hall sector calibration produces explicit candidate tables. See [Hall acquisition](docs/leitura-hall.md), [rotor calculations](docs/calculos-rotor.md) and the [PLL guide and diagnostic code table](docs/pll.md).

## Simulation

The SimNodus 0.20.0 bench is saved in [simulation/hall-bench.snx](simulation/hall-bench.snx), with a [diagram preview](simulation/hall-bench.png). It connects an ESP32-C3 stimulus generator to the STM32F407VET6 Hall inputs and reserves a separate UART link. Both devices intentionally have no firmware. See [simulator working notes](.codex/simnodus.md) for automation, connections, validation evidence and emulator limits.

## License

This project is licensed under the [MIT License](LICENSE).
