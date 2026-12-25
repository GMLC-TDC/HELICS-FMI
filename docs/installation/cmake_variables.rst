CMake configuration
===================

The following options control common HELICS-FMI builds. Pass them to CMake as
``-D<name>=<value>``. See the root ``CMakeLists.txt`` and ``config/cmake/`` for
additional options and current defaults.

* ``CMAKE_CXX_STANDARD``: C++ standard; defaults to 23 and cannot be below 23.
* ``BOOST_INSTALL_PATH``: hint for locating Boost.
* ``HELICS_INSTALL_PATH``: hint for locating an installed HELICS package.
* ``HELICS_FMI_HELICS_SUBPROJECT``: build HELICS from source if the required
  installed targets are unavailable.
* ``HELICS_FMI_FORCE_HELICS_SUBPROJECT``: use the HELICS source subproject even
  if an installed package is available.
* ``HELICS_FMI_HELICS_PACKAGE_DOWNLOAD``: download the HELICS C++ SDK if the
  required installed targets are unavailable; supported on 64-bit MSVC 2022 or
  newer.
* ``HELICS_FMI_BUILD_TESTS``: build the project tests; defaults to ``ON``.
* ``HELICS_FMI_DISABLE_VCPKG``: do not automatically use the toolchain indicated
  by the ``VCPKG_ROOT`` environment variable.
* ``ENABLE_KLU``: enable SuiteSparse KLU support. When enabled, the build must
  find SuiteSparse or use its configured download/build path.
* ``HELICS_FMI_GENERATE_DOXYGEN_DOC``: add a Doxygen documentation target when
  Doxygen is available.
* ``ENABLE_CLANG_TOOLS``: enable the configured clang development targets.
* ``HELICS_FMI_ENABLE_PACKAGE_BUILD``: enable CPack configuration.

For a source build, CMake's ``FETCHCONTENT_SOURCE_DIR_HELICS`` can point to a
local HELICS checkout. Use it with ``HELICS_FMI_FORCE_HELICS_SUBPROJECT=ON``
to select that checkout even if another HELICS package is installed.
