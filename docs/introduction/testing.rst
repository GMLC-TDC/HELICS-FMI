Testing
========

Project tests use GoogleTest and FMI 2 reference FMUs. They are enabled by
default with ``HELICS_FMI_BUILD_TESTS=ON``. Initialize the submodules and build
the project before running CTest::

   cmake --build build --config Debug --parallel
   ctest --test-dir build -C Debug --output-on-failure

The principal CTest entries are:

* ``fmi-tests``: FMI importer and wrapper behavior.
* ``helics_fmi-tests``: federates, solver interfaces, and related utilities.
* ``helics_fmi_executable-tests``: runner and executable integration.
* ``helics_fmi_fail_executable-tests``: runner and executable error handling.

To build and run one group::

   cmake --build build --config Debug --target helics_fmi-tests --parallel
   ctest --test-dir build -C Debug -R '^helics_fmi-tests$' --output-on-failure

Use the same configuration for building and testing with multi-configuration
generators. Reference FMUs are built as dependencies of the test targets.
The repository's ``.github/workflows/``, ``.ci/``, and ``.circleci/``
directories contain CI configuration; ``scripts/run-ci-tests.sh`` provides a
CTest-based CI runner.
