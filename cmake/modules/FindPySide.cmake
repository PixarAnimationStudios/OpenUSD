#
# Copyright 2016 Pixar
#
# Licensed under the terms set forth in the LICENSE.txt file available at
# https://openusd.org/license.
#
if (NOT PYTHON_EXECUTABLE)
    message(FATAL_ERROR "Unable to find Python executable - PySide not present")
    return()
endif()

execute_process(
    COMMAND "${PYTHON_EXECUTABLE}" "-c" "import PySide6"
    RESULT_VARIABLE pySideImportResult 
)

if (pySideImportResult EQUAL 0)
    message(STATUS "Found PySide6")
else()
    message(FATAL_ERROR "Did not find PySide6 with ${PYTHON_EXECUTABLE}")
endif()

find_program(
    PYSIDEUICBINARY
    REQUIRED
    NAMES pyside6-uic python3-pyside6-uic
    HINTS "${PYSIDE_BIN_DIR}")

message(STATUS "Found ${PYSIDEUICBINARY}")
