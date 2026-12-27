Running HELICS-FMI
==================

The ``helics-fmi`` executable loads an FMI 2 or FMI 3 FMU
and runs it as a HELICS
federate. For example::

   helics-fmi --autobroker --step=0.1s --stoptime=4s feedthrough.fmu

This starts a broker automatically and runs with the specified step and stop
times. Use explicit time units in command-line values. An existing federation
can instead supply the necessary HELICS connection options.

Common options include:

* ``-i, --input``: specify an input file instead of using a positional argument.
* ``--step`` and ``--stoptime``: set the step size and stop time. ``--stop`` is
  a deprecated alternative to ``--stoptime``.
* ``--cosim`` and ``--modelexchange``: select the FMI execution mode when the
  FMU supports it.
* ``--integrator``: accepts ``cvode``, ``arkode``, or ``boost``. The current
  model-exchange federate constructs a CVODE solver regardless of this option.
* ``--input_variables`` and ``--output_variables``: specify FMU variables by name.
* ``--set``: supply initial values as a semicolon-separated list, for example
  ``--set "p1=34;p2=19.5"``.
* ``--fmupath`` and ``--extractpath``: specify search paths and a parent directory
  for archive extraction. Each archive is unpacked into a new subdirectory.
  The runner keeps extractions under an explicit ``--extractpath`` and removes
  its default extractions after the last instance closes. To use a previously
  unpacked FMU, pass its directory with a ``.fmu`` suffix as the model input.
* ``--brokerargs``: pass arguments to an automatically created broker.

Run ``helics-fmi --help`` for the current complete list, including HELICS
federate options. The test files in ``tests/test_files/`` contain example
connection and configuration files.

Units
-----

Automatically registered real-valued interfaces use the FMI variable unit or
its inherited type unit. When an FMU provides an SI base definition, HELICS-FMI
exchanges the value in those base units using the FMI factor and offset.
Relative quantities use only the factor. Configure peers to use scale-only
units for differences such as temperature changes, for example kelvins.
Display units are presentation metadata, and ``--set`` values use the FMU's
native units.

HELICS time and runner time options remain in seconds. FMI 3 models can declare
a different time unit for their independent variable. The importer converts
between seconds and that unit and rejects independent variables whose units
are incompatible with time.
