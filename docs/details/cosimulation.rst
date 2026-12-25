---------------------------
HELICS FMI CO-simulation
---------------------------

For an FMI co-simulation FMU, the FMU performs its own integration. The
HELICS-FMI federate exchanges values and advances the FMU as the federation
progresses. See ``src/helicsFMI/FmiCoSimFederate.cpp`` for the implementation.
