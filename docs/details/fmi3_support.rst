FMI 3 support
=============

HELICS-FMI supports FMI 3 co-simulation and model exchange alongside FMI 2.
FMI 1 support is not a project goal. The FMI 3 importer reads
model metadata, loads the native binary, instantiates the FMU with a log
callback and resource path, initializes it, and advances it at HELICS time
grants. FMU-requested termination is propagated to the federate.

Scalar floating-point, integer, Boolean, enumeration and string inputs and
outputs can be exchanged through HELICS. The FMI 3 wrapper handles the full
``UInt64`` range. Values exchanged through HELICS must fit in a signed 64-bit
integer. Array and binary variables are skipped with a
warning during automatic interface registration; explicitly selecting one is
an error. FMI 3 FMUs containing clocks are rejected.

The FMI 2 and FMI 3 wrappers reject scalar inputs outside the native type's
range before calling the FMU. The importer checks the selected interface's
required symbols and the FMI 3 getter and setter symbols needed by configured
HELICS bindings before execution. Simulation uses cached function pointers.

The current implementation does not negotiate event mode or early returns.
FMUs must handle their internal events and complete each requested step at the
HELICS grant; a different last successful time or an early return is reported
as an error. A fixed-step FMU also fails if a HELICS grant requires a different
step size. Model exchange uses CVODE for continuous states and supports state
events, scheduled time events and completed-step events. See
:doc:`model_exchange` for details. Scheduled execution, externally managed
clocks, and structural reconfiguration remain future work. System files can mix
FMI 2 and FMI 3 FMUs. Per-FMU configuration files remain unsupported for FMI 3,
and nonzero start times are supported only for model exchange.

The importer also offers ``saveState()`` and ``restoreState()`` for
co-simulation FMUs that advertise state support. Saved states retain the
originating instance until released and can only be restored to that instance.
This API does not enable HELICS rollback automatically.

When tests are enabled, the reference FMU submodule builds FMI 2 and FMI 3
fixtures in separate CMake build trees. Tests cover metadata, binary loading,
instance lifetime, value exchange, internal events, resources, HELICS time
grants, and runner execution. The `FMI 3.0.2 specification
<https://fmi-standard.org/docs/3.0.2/>`_ describes the interfaces and state
machines.
