# Arm CMSIS-DAP 69cc13a4a4191bb2d74bf23a4ad07f75a29b3441 (Apache-2.0).
set(arm "${CMAKE_CURRENT_SOURCE_DIR}/../third_party/CMSIS-DAP/Firmware")
set(gen "${CMAKE_CURRENT_BINARY_DIR}/arm-dap")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${arm}/Include/DAP.h" "${arm}/Source/DAP.c" "${arm}/Source/JTAG_DP.c")
file(MAKE_DIRECTORY "${gen}")
configure_file("${arm}/../LICENSE" "${gen}/LICENSE" COPYONLY)
sdk_app_inc(${gen})

# RISC-V pin delays.
file(READ "${arm}/Include/DAP.h" header)
string(FIND "${header}" "#if defined(__CC_ARM)" start)
string(FIND "${header}" "// Fixed delay for fast" end)
string(SUBSTRING "${header}" 0 ${start} prefix)
string(SUBSTRING "${header}" ${end} -1 suffix)
file(WRITE "${gen}/DAP.h" "${prefix}#define PIN_DELAY_SLOW dm_pin_delay\n${suffix}")

function(dap_replace var original replacement)
    string(FIND "${${var}}" "${original}" pos)
    if(pos LESS 0)
        message(FATAL_ERROR "Expected source text: ${original}")
    endif()
    string(REPLACE "${original}" "${replacement}" updated "${${var}}")
    set(${var} "${updated}" PARENT_SCOPE)
endfunction()

# Bind Connect to VTREF and cancel work at session boundaries.
file(READ "${arm}/Source/DAP.c" dap)
string(REPLACE "  uint32_t clock;\n  uint32_t delay;" "  uint32_t clock;" dap "${dap}")
foreach(port SWD JTAG)
    dap_replace(dap "PORT_${port}_SETUP();"
        "PORT_${port}_SETUP(); if (!dm_port_live) port = DAP_Data.debug_port = DAP_PORT_DISABLED;")
endforeach()
dap_replace(dap "static void Set_Clock_Delay(uint32_t clock) {"
    "static void Set_Clock_Delay(uint32_t clock) {\n  dm_jtag_clock(clock);")
dap_replace(dap "while (cnt--) {\n      n = DAP_ProcessCommand"
    "while (cnt-- && dm_online) {\n      n = DAP_ProcessCommand")
dap_replace(dap "while ((TIMESTAMP_GET() - timestamp) < wait)"
    "while (dm_online && (TIMESTAMP_GET() - timestamp) < wait)")
file(WRITE "${gen}/DAP.c" "${dap}")

# Sample TDO late in the high half-cycle for the board's level translators.
file(READ "${arm}/Source/JTAG_DP.c" jtag)
dap_replace(jtag "JTAG_CYCLE_TDIO(i_val, bit);"
    "PIN_TDI_OUT(i_val); PIN_TCK_CLR(); PIN_DELAY(); PIN_TCK_SET(); PIN_DELAY(); bit = PIN_TDO_IN();")
file(WRITE "${gen}/JTAG_DP.c" "${jtag}")

set(arm_sources "${gen}/DAP.c" "${arm}/Source/SW_DP.c" "${gen}/JTAG_DP.c")
sdk_app_src(${arm_sources} src/probe/jtag_sequence.c)
set_source_files_properties(${arm_sources} PROPERTIES COMPILE_OPTIONS "-O3;-fwrapv")
set_source_files_properties("${gen}/JTAG_DP.c" PROPERTIES
    COMPILE_DEFINITIONS "JTAG_Sequence=dm_reference_jtag_sequence")
set_source_files_properties(src/probe/jtag_sequence.c PROPERTIES COMPILE_OPTIONS "-O3;-falign-loops=16")
