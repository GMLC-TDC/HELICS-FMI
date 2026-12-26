Installation
============

Requirements
------------

HELICS-FMI requires CMake 3.28 or newer, a compiler and standard library with
C++23 support, Boost 1.83 or newer, and HELICS 3.7.1 or newer with its C++ and
apps libraries. The project supports FMI 2 and FMI 3 co-simulation and model exchange.

Initialize the repository's submodules before building::

   git submodule update --init --recursive

Build
-----

CMake searches for an installed HELICS package. Set ``HELICS_INSTALL_PATH`` if
it is not found automatically. For example, with a suitable installation::

   cmake -S . -B build -DHELICS_INSTALL_PATH=/path/to/helics
   cmake --build build --config Release --parallel

Alternatively, enable ``HELICS_FMI_HELICS_SUBPROJECT`` to build HELICS from
source when a suitable installation is not found. For a 64-bit MSVC 2022 or
newer build, ``HELICS_FMI_HELICS_PACKAGE_DOWNLOAD`` can download the HELICS
C++ SDK. Both approaches can require network access and other dependencies.
Visual Studio users can also configure these options using CMake GUI.

The ``--config`` argument selects a configuration for multi-configuration
generators. For a single-configuration generator, set
``-DCMAKE_BUILD_TYPE=Release`` when configuring instead.

Run the tests and install, if desired::

   ctest --test-dir build -C Release --output-on-failure
   cmake --install build --config Release --prefix /path/to/install

See :doc:`../introduction/testing` for test targets and
:doc:`cmake_variables` for configuration options.

.. toctree::
   :maxdepth: 1

   cmake_variables
