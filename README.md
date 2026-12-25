# HELICS-FMI

[![Build Status](https://dev.azure.com/HELICS-test/HELICS_FMI/_apis/build/status/GMLC-TDC.HELICS-FMI?branchName=main)](https://dev.azure.com/HELICS-test/HELICS_FMI/_build/latest?definitionId=8&branchName=main)
[![pre-commit.ci status](https://results.pre-commit.ci/badge/github/GMLC-TDC/HELICS-FMI/main.svg)](https://results.pre-commit.ci/latest/github/GMLC-TDC/HELICS-FMI/main)

Executable and tools that connect [Functional Mock-up Units (FMUs)](https://fmi-standard.org/) to [HELICS](https://github.com/GMLC-TDC/HELICS). FMI 2.0 and basic FMI 3.0 co-simulation are supported. FMI 3 model exchange, clocks, arrays, binary values, and early returns are not yet supported.

## Building

HELICS-FMI requires CMake 3.28 or newer, a compiler and standard library supporting C++23, Boost 1.83 or newer, and HELICS 3.7.1 or newer with its C++ and apps libraries enabled.

### Windows

For building with Visual Studio the cmake-gui is recommended.
Set the build directory to an empty path, for example HELICS-FMI/build, and the source directory to the HELICS-FMI directory.
HELICS-FMI will attempt to locate an existing HELICS installation and use those files. If one does not exist, enable `HELICS_FMI_HELICS_SUBPROJECT` to build HELICS from source or `HELICS_FMI_HELICS_PACKAGE_DOWNLOAD` to download the 64-bit MSVC SDK.

### Linux and others

An installed HELICS package can also be used on other platforms. Otherwise, enable `HELICS_FMI_HELICS_SUBPROJECT` to build HELICS from source.

See the [installation guide](docs/installation/index.rst) for command-line build and test instructions.

## Executing

`helics-fmi` runs an FMU as a HELICS federate:

```sh
helics-fmi feedthrough.fmu
```

```sh
helics-fmi --autobroker --step=0.1s --stoptime=4.0s feedthrough.fmu
```

The second example starts a broker and specifies the step and stop times. Pass additional broker arguments with `--brokerargs`. Run `helics-fmi --help` for the available options.

## Source Repo

The HELICS-FMI source code is hosted on GitHub: [https://github.com/GMLC-TDC/HELICS-FMI](https://github.com/GMLC-TDC/HELICS-FMI)

## Citation

General citation for HELICS:
T. Hardy, B. Palmintier, P. Top, D. Krishnamurthy and J. Fuller, "HELICS: A Co-Simulation Framework for Scalable Multi-Domain Modeling and Analysis," in IEEE Access, doi: 10.1109/ACCESS.2024.3363615, available at [https://ieeexplore.ieee.org/document/10424422](https://ieeexplore.ieee.org/document/10424422/)

## Release

HELICS-FMI is distributed under the terms of the BSD-3 clause license. All new
contributions must be made under this license. [LICENSE](LICENSE)

SPDX-License-Identifier: BSD-3-Clause

Portions of the code written by LLNL with release number
LLNL-CODE-780177
