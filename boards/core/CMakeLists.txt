cmake_minimum_required(VERSION 3.18)
project(debug_mini_core VERSION 1.0.0 LANGUAGES NONE
    DESCRIPTION "Debug Mini — 4-layer USB HS HPM5321 core PCB (K448, 54.5 x 60.0 mm)")

include("${CMAKE_CURRENT_SOURCE_DIR}/../../cmake/kicad_board.cmake")
add_kicad_board(NAME debug_mini_core LAYERS 4 REVIEW_SCALE 1.60 REVIEW_MONO STEP_NO_DNP)
