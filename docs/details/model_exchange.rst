=========================================
HELICS FMI Model exchange Details
===========================================

For an FMI model-exchange FMU, HELICS-FMI integrates the model using a solver.
The current federate constructs a CVODE solver; see
``src/helicsFMI/FmiModelExchangeFederate.cpp``.
