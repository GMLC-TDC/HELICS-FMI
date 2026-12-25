Running HELICS-FMI
==================

The ``helics-fmi`` executable loads an FMI 2 FMU or an FMI 3 co-simulation FMU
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
* ``--fmupath`` and ``--extractpath``: specify search paths and an existing
  extraction directory.
* ``--brokerargs``: pass arguments to an automatically created broker.

Run ``helics-fmi --help`` for the current complete list, including HELICS
federate options. The test files in ``tests/test_files/`` contain example
connection and configuration files.
