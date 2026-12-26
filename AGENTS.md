# Repository Guidelines

## Project context

HELICS-FMI runs Functional Mock-up Units (FMUs) as HELICS federates. The current
importer and reference tests support FMI 2 and FMI 3 co-simulation and model
exchange (see `docs/details/fmi3_support.rst` for limitations). HELICS coordinates time and data exchange
between federates, while each simulator retains control of its own model.
Preserve federate autonomy and prefer local, opt-in behavior.
FMI 2 support must be preserved while adding FMI 3. FMI 1 support is not a goal.

- `src/fmi/`: FMU import, metadata, FMI objects, and dynamic library handling.
- `src/helicsFMI/`: HELICS federates for FMI co-simulation and model exchange.
- `src/solvers/`: integration and solver interfaces used by model exchange.
- `src/formatInterpreters/` and `src/utilities/`: configuration readers and shared utilities.
- `src/main/`: executable and runner; `tests/`: importer, federate, and executable tests.
- `config/cmake/`: dependency discovery and build configuration; `ThirdParty/`:
  dependencies and submodules, including reference FMUs.

## Related repositories

- The sibling HELICS checkout may be available at `../HELICS`. Consult its
  `AGENTS.md`, application API, and tests when investigating federate behavior,
  timing, configuration, or dependency changes. HELICS-FMI requires HELICS 3.7.1
  or newer with the C++ and apps libraries; test compatibility with the minimum
  supported version when changing HELICS API usage.
- The sibling GridDyn checkout may be available at `../griddyn`. It is a power
  system simulator with related FMI import code in `src/fmi/`, HELICS integration
  in `src/helics/`, and solver code. Use it as a reference when investigating
  analogous importer or solver behavior; it is not a required HELICS-FMI build
  dependency. The implementations can differ, so verify changes locally rather
  than assuming they are interchangeable.
- These paths are local conveniences, not portable build requirements. Follow
  the relevant repository's guidance when working in a sibling checkout.

## Engineering guidance

- Keep changes focused and preserve existing CLI, configuration, and FMU-facing
  behavior unless a change is requested. Update documentation and tests for
  user-visible changes.
- Test changes to time requests, grants, initialization, or data exchange across
  the FMI and HELICS boundary, including relevant ordering and timing interactions.
  Cover co-simulation and model exchange separately when the change affects both.
- Treat FMI lifecycle, error status, resource paths, binary loading, cleanup, and
  platform architecture as important compatibility boundaries. Consider Windows
  and Linux differences when changing paths or dynamic libraries.
- Avoid incidental changes to vendored code or submodule pointers. Honor any
  more specific `AGENTS.md` in a subtree.
- Follow the existing C++ style and `.clang-format`; check CMake and other
  formatting against the repository's configuration and pre-commit hooks.

## Build and test

The project requires CMake 3.28 or newer, C++23, Boost 1.83 or newer, and HELICS.
Initialize the submodules if needed. CMake searches for an installed HELICS;
set `HELICS_INSTALL_PATH` to its installation, enable
`HELICS_FMI_HELICS_SUBPROJECT` for a source build, or use
`HELICS_FMI_HELICS_PACKAGE_DOWNLOAD` for the supported 64-bit MSVC SDK. The
source build normally fetches HELICS 3.7.1; to use a local checkout with
FetchContent, configure with `-DFETCHCONTENT_SOURCE_DIR_HELICS=<path>` alongside
`-DHELICS_FMI_FORCE_HELICS_SUBPROJECT=ON`. See `config/cmake/addHELICS.cmake`
and `config/cmake/addHELICSsubproject.cmake` for current behavior.

Tests are enabled by default with `HELICS_FMI_BUILD_TESTS`; the FMI tests build
FMI 2 and FMI 3 reference FMUs from `ThirdParty/reference` in separate build
trees. Use an appropriate existing build
directory and configuration, or configure one for the available toolchain:

```sh
cmake -S . -B build -DHELICS_FMI_BUILD_TESTS=ON
cmake --build build --config Debug --parallel 4
ctest --test-dir build -C Debug --output-on-failure
```

For focused checks, build a specific target and run its CTest entry, for example:

```sh
cmake --build build --config Debug --target helics_fmi-tests --parallel 4
ctest --test-dir build -C Debug -R '^helics_fmi-tests$' --output-on-failure
```

Other CTest entries are `fmi-tests`, `helics_fmi_executable-tests`, and
`helics_fmi_fail_executable-tests`. Run relevant focused tests before broader
tests, and run `git diff --check` for changes. Report any unavailable dependencies
or tests that could not be run.

On Windows, if MSBuild fails before compilation with `MSB6001` and a duplicate
environment key mentioning both `Path` and `PATH`, the related repositories use
this workaround for the child process:

```bat
cmd /v:on /c "set Path=& cmake --build build --config Debug --parallel 4"
```

Use normal build commands unless that specific collision occurs. Existing build
directories can use different generators and dependencies; inspect their caches
before assuming they match a requested configuration.
