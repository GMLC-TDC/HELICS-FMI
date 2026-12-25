---------------------------
HELICS FMI CO-simulation
---------------------------

For an FMI co-simulation FMU, the FMU performs its own integration. The
HELICS-FMI federate exchanges values and advances the FMU as the federation
progresses. See ``src/helicsFMI/FmiCoSimFederate.cpp`` for the implementation.

The FMI 2 federate requests each communication point from HELICS and advances
the FMU to the granted time. An FMU advertising variable communication steps
can follow an earlier grant or a shorter final step. A fixed-step FMU reports
an error if the grant requires a different step size. Pending FMI 2 steps are
polled before outputs are published, with a 30-second timeout.

The FMI 2 importer tracks capabilities separately for model exchange and
co-simulation. State snapshots are available through ``saveState()`` and
``restoreState()`` when the selected interface advertises state support.
Snapshots retain their originating instance until released and cannot be
restored to another instance.
