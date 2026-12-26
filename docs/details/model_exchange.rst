HELICS-FMI model exchange
=========================

FMI 2 and FMI 3 model-exchange FMUs are integrated by HELICS-FMI using
CVODE for models with continuous dynamics. The federate advances the model to
each HELICS time grant using the inputs held since the previous grant. Updated
inputs are applied in event mode at the grant, before outputs are published.

The integrator locates state events using CVODE root finding and also handles
scheduled time events and events requested after a completed integration step.
Discrete states are iterated to convergence, and the solver is restarted using
the FMU's current continuous states after each event. Models with only time
and input events can advance directly to those events without a CVODE solver.

Select model exchange with ``--modelexchange`` when an FMU also provides
co-simulation. An FMU providing only model exchange is selected automatically.
The current implementation uses CVODE regardless of the ``--integrator``
option. FMI 3 scalar floating-point, integer, Boolean, enumeration, and string
variables can be exchanged with HELICS. FMI 3 arrays and binary variables are
not exposed through these interfaces. Clocks and structural parameters are
unsupported for model exchange.

Reference FMU tests cover state events in BouncingBall and time events without
continuous states in Stair for both FMI versions. Dahlquist is checked against
its analytical solution and Van der Pol against an independent RK4 solution.
Controlled tests also cover FMI 3 lifecycle failures, event iteration, completed
steps and termination. Runner tests exercise mixed ME and co-simulation
systems and nonzero model start times. See
``tests/HelicsFmiTests/ModelExchangeHelicsTests.cpp``,
``tests/HelicsFmiTests/ModelExchangeNumericalTests.cpp`` and
``tests/FmiTests/modelExchangeTests.cpp``.
