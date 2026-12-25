# Contributors

This file recognizes contributors to HELICS-FMI and identifies software used
by the project. See [CONTRIBUTING.md](CONTRIBUTING.md) to contribute. The
individual list is not intended to replace source-file copyright notices.

## Individual contributors

### Lawrence Livermore National Lab

- Ryan Mast
- Philip Top
- Corey Mcneish
- Mert Korkali
- Brian Kelley

### Lawrence Berkeley National Lab

- Jonathan Coignard
- Thiery Nuidoi

### Pacific Northwest National Lab

- Trevor Hardy

## Libraries and code used by HELICS-FMI

The entries below describe direct dependencies and sources used by the current
project build. Submodule licenses are available after submodules are initialized.
Dependencies supplied by an installed or source-built HELICS, or by other
dependencies, may differ by configuration and are documented by those projects.
Consult the referenced license files and source notices for the applicable terms.

- [HELICS](https://github.com/GMLC-TDC/HELICS): HELICS-FMI uses the C++ and
  apps libraries to expose FMUs as federates. HELICS may be installed, built as
  a subproject, or obtained as an SDK; see `config/cmake/addHELICS.cmake`.
- [GridDyn](https://github.com/LLNL/GridDyn): FMI import, format interpreter,
  solver, and utility code share origins with GridDyn. GridDyn is not a required
  linked dependency; the implementations can differ.
- [Boost](https://www.boost.org/): an external dependency used, for example,
  by the FMI importer through Boost.DLL. See the
  [Boost Software License](https://www.boost.org/LICENSE_1_0.txt).
- [JSON for Modern C++](https://github.com/nlohmann/json), by Niels Lohmann:
  vendored headers in `ThirdParty/nlohmann/` provide JSON parsing. The headers
  identify the [MIT license](https://github.com/nlohmann/json/blob/develop/LICENSE.MIT).
- [pugixml](https://github.com/zeux/pugixml), by Arseny Kapoulkine: the XML
  reader uses the `ThirdParty/pugixml` submodule. See its
  [license](ThirdParty/pugixml/LICENSE.md).
- [toml++](https://github.com/marzer/tomlplusplus), by Mark Gillard: the TOML
  reader uses the `ThirdParty/tomlplusplus` submodule. See its
  [license](ThirdParty/tomlplusplus/LICENSE).
- [Better Enums](https://github.com/aantron/better-enums), by Anton Bachin:
  `ThirdParty/better_enums/enum.h` supplies FMI enumerations. See its
  [license](ThirdParty/better_enums/LICENSE.md).
- [LLNL units](https://github.com/LLNL/units): used for units of measurement;
  the build uses the `ThirdParty/units` submodule or an external target. See its
  [license](ThirdParty/units/LICENSE).
- [gmlc/utilities](https://github.com/GMLC-TDC/utilities): shared utilities used
  by the readers and other components. The build can reuse a HELICS target or
  use the `ThirdParty/utilities` submodule. See its
  [license](ThirdParty/utilities/LICENSE).
- [gmlc/concurrency](https://github.com/GMLC-TDC/concurrency): the included
  `gmlc/libguarded` headers are used by project utilities. They include adapted
  [libGuarded](https://github.com/copperspice/libguarded) code by Ansel
  Sermersheim. See the [concurrency license](ThirdParty/concurrency/LICENSE)
  and [libGuarded license](ThirdParty/concurrency/gmlc/libguarded/LICENSE).
- [SUNDIALS](https://github.com/LLNL/sundials): CVODE and ARKODE are used by
  the model-exchange solvers via the `ThirdParty/sundials` submodule. See its
  [license](ThirdParty/sundials/LICENSE) and [notice](ThirdParty/sundials/NOTICE).
- [SuiteSparse](https://github.com/DrTimothyAldenDavis/SuiteSparse): KLU is an
  optional sparse solver dependency controlled by `ENABLE_KLU`. It can be found
  externally or built through the configured SuiteSparse download; licensing
  depends on the components and distribution used.
- [zlib](https://zlib.net/), by Jean-loup Gailly and Mark Adler, and
  [MiniZip](https://www.winimage.com/zLibDll/minizip.html), by Gilles Vollant
  and contributors: vendored copies are built for FMU archive handling. See
  [zlib's license](ThirdParty/Zlib/zlib-1.3.2/LICENSE), MiniZip's
  [source notice](ThirdParty/Minizip/zip.h), and its
  [Info-ZIP license](ThirdParty/Minizip/LICENSE.Info-Zip).
- [Reference FMUs](https://github.com/modelica/Reference-FMUs), from the
  Modelica Association Project FMI: `ThirdParty/reference` supplies FMI headers
  and the FMI 2 reference FMUs built for tests. See its
  [license](ThirdParty/reference/LICENSE.txt).
- [GoogleTest](https://github.com/google/googletest): the `ThirdParty/googletest`
  submodule supplies GoogleTest and GoogleMock when tests are enabled. See its
  [license](ThirdParty/googletest/LICENSE).

The repository also retains an `spdlog` submodule and `addSpdlog.cmake` helper,
but the current top-level build does not invoke that helper. HELICS and other
dependencies may use additional libraries such as fmt or spdlog independently.

## Other included code and build scripts

- Retained legacy files `src/fmi/fmi_import1.cpp`, `src/fmi/fmi_import2.cpp`,
  and `config/cmake/mergestaticlibs.cmake` carry Modelon AB FMI Library notices.
  They are not included in the current targets; preserve their original notices.
- [ucm](https://github.com/onqtam/ucm), by Viktor Kirilov, is included from
  `ThirdParty/cmake/ucm.cmake` for runtime configuration. The file contains its
  license notice.
- `ThirdParty/cmake/CodeCoverage.cmake` retains its copyright and license notice
  from Lars Bilke. `config/cmake/clang-cxx-dev-tools.cmake` credits guidance by
  Emmanuel Fleury. Other retained CMake modules include their own attribution
  and license notices; not all are used by the current build.
