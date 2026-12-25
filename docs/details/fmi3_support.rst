FMI 3 support investigation
==========================

The current importer uses the FMI 2 C API and FMI 2 XML structure. The reference
FMU submodule supplies FMI 3 headers and model descriptions, which can serve as
fixtures for a separate importer. FMI 3 execution is not yet supported.

The `FMI 3.0.2 specification <https://fmi-standard.org/docs/3.0.2/>`_ describes
the interface and state machines. The following sequence is a proposed starting
point for implementation.

1. Detect the version before parsing variables. Introduce version-specific XML
   readers and retain a shared representation for HELICS-facing metadata.
   FMI 3 uses typed variable elements, value references, dimensions and
   structural parameters. Model structure references use value references.
2. Add an FMI 3 library loader with platform tuple binary paths, the
   instantiation token and FMI 3 callbacks. Keep FMI 2 entry points intact.
3. Implement Co-Simulation first. Handle the result of `fmi3DoStep`, including
   early return, last successful time, termination and optional event mode.
   Start with scalar numeric and Boolean variables and explicitly reject
   unsupported types and dimensions.
4. Implement Model Exchange with its initialization and event iteration,
   continuous state counts and solver integration. Account for state and
   nominal changes after events.
5. Extend value handling to arrays, strings, binary values, clocks and
   structural reconfiguration as needed. Scheduled Execution requires a
   separate scheduling design and is outside the first milestone.

Verify each milestone with reference FMI 3 FMUs for both metadata and runtime
behavior, and retain the FMI 2 wrapper and HELICS integration tests. Include
negative tests for unsupported capabilities and platforms before enabling
automatic version dispatch.
