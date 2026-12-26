# Shared CMake helper for multi-board KiCad Nightly (10.99+) projects sharing ${REPO_ROOT}/library.

find_program(KICADCLI_PROGRAM NAMES kicad-cli-nightly kicad-cli REQUIRED)

get_filename_component(KICAD_BIN "${KICADCLI_PROGRAM}" DIRECTORY)
get_filename_component(KICAD_SHARE "${KICAD_BIN}/../share/kicad" ABSOLUTE)
foreach(kind SYMBOL FOOTPRINT 3DMODEL)
    set(key "KICAD10_${kind}_DIR")
    string(TOLOWER "${kind}" folder)
    if(DEFINED ENV{${key}})
        set(${key} "$ENV{${key}}" CACHE PATH "KiCad ${kind} directory")
    else()
        set(${key} "${KICAD_SHARE}/${folder}s" CACHE PATH "KiCad ${kind} directory")
    endif()
endforeach()

set(KICAD_CLI_ENV
    ${CMAKE_COMMAND} -E env
    "KICAD10_SYMBOL_DIR=${KICAD10_SYMBOL_DIR}"
    "KICAD10_FOOTPRINT_DIR=${KICAD10_FOOTPRINT_DIR}"
    "KICAD10_3DMODEL_DIR=${KICAD10_3DMODEL_DIR}")

function(add_kicad_board)
    cmake_parse_arguments(BOARD "STEP_NO_DNP;REVIEW_MONO" "NAME;LAYERS;REVIEW_SCALE" "" ${ARGN})

    if(NOT BOARD_NAME)
        message(FATAL_ERROR "add_kicad_board: NAME is required")
    endif()
    if(NOT BOARD_LAYERS)
        set(BOARD_LAYERS 2)
    endif()

    if(BOARD_LAYERS EQUAL 2)
        set(COPPER_LAYERS "F.Cu,B.Cu")
    elseif(BOARD_LAYERS EQUAL 4)
        set(COPPER_LAYERS "F.Cu,In1.Cu,In2.Cu,B.Cu")
    elseif(BOARD_LAYERS EQUAL 6)
        set(COPPER_LAYERS "F.Cu,In1.Cu,In2.Cu,In3.Cu,In4.Cu,B.Cu")
    else()
        message(FATAL_ERROR "add_kicad_board: unsupported LAYERS=${BOARD_LAYERS}")
    endif()

    set(REPO_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../..")
    set(SHARED_LIB_DIR "${REPO_ROOT}/library")
    set(PROJECT_BASE "${CMAKE_CURRENT_SOURCE_DIR}/${BOARD_NAME}")

    file(GLOB BOARD_SCH_FILES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.kicad_sch")
    file(GLOB SHARED_SYM_LIBS CONFIGURE_DEPENDS "${SHARED_LIB_DIR}/*.kicad_sym")
    file(GLOB BOARD_MODELS CONFIGURE_DEPENDS "${SHARED_LIB_DIR}/*.3dshapes/*.step")
    file(GLOB SHARED_FP_LIBS CONFIGURE_DEPENDS "${SHARED_LIB_DIR}/*.pretty/*.kicad_mod")

    set(SCH_INPUTS
        ${BOARD_SCH_FILES}
        ${SHARED_SYM_LIBS}
        "${PROJECT_BASE}.kicad_pro"
        "${CMAKE_CURRENT_SOURCE_DIR}/sym-lib-table")

    set(PCB_INPUTS
        "${PROJECT_BASE}.kicad_pcb"
        ${SCH_INPUTS}
        ${SHARED_FP_LIBS}
        "${CMAKE_CURRENT_SOURCE_DIR}/fp-lib-table")
    if(EXISTS "${PROJECT_BASE}.kicad_dru")
        list(APPEND PCB_INPUTS "${PROJECT_BASE}.kicad_dru")
    endif()

    # 1. ERC
    add_custom_target(erc DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/${BOARD_NAME}_erc.rpt")
    add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/${BOARD_NAME}_erc.rpt"
        COMMAND ${KICAD_CLI_ENV} ${KICADCLI_PROGRAM} sch erc --severity-all --exit-code-violations
            -o "${CMAKE_CURRENT_BINARY_DIR}/${BOARD_NAME}_erc.rpt"
            "${PROJECT_BASE}.kicad_sch"
        DEPENDS ${SCH_INPUTS}
        VERBATIM)

    # 2. DRC + schematic parity + zone refill
    add_custom_target(drc DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/${BOARD_NAME}_drc.json")
    add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/${BOARD_NAME}_drc.json"
        COMMAND ${KICAD_CLI_ENV} ${KICADCLI_PROGRAM} pcb drc --severity-all --schematic-parity --refill-zones
            --exit-code-violations --format json
            -o "${CMAKE_CURRENT_BINARY_DIR}/${BOARD_NAME}_drc.json"
            "${PROJECT_BASE}.kicad_pcb"
        DEPENDS ${PCB_INPUTS}
        VERBATIM)

    # 3. Review PDFs
    set(PCB_REVIEW_ARGS -l "${COPPER_LAYERS},F.SilkS,B.SilkS,Edge.Cuts,Dwgs.User")
    if(BOARD_REVIEW_SCALE)
        # Centre small boards on the worksheet and keep both copper and legend views separate.
        set(PCB_REVIEW_ARGS --scale "${BOARD_REVIEW_SCALE}" --mode-multipage
            -l "${COPPER_LAYERS},F.SilkS,B.SilkS,F.Fab,Dwgs.User" --common-layers Edge.Cuts)
    endif()
    if(BOARD_REVIEW_MONO)
        list(APPEND PCB_REVIEW_ARGS --black-and-white --exclude-value --crossout-DNP-footprints-on-fab-layers)
    endif()
    add_custom_target(pdf DEPENDS
        "${CMAKE_CURRENT_BINARY_DIR}/${BOARD_NAME}_sch.pdf"
        "${CMAKE_CURRENT_BINARY_DIR}/${BOARD_NAME}_pcb.pdf")
    add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/${BOARD_NAME}_sch.pdf"
        COMMAND ${KICAD_CLI_ENV} ${KICADCLI_PROGRAM} sch export pdf --no-background-color
            -o "${CMAKE_CURRENT_BINARY_DIR}/${BOARD_NAME}_sch.pdf"
            "${PROJECT_BASE}.kicad_sch"
        DEPENDS ${SCH_INPUTS}
        VERBATIM)
    add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/${BOARD_NAME}_pcb.pdf"
        COMMAND ${KICAD_CLI_ENV} ${KICADCLI_PROGRAM} pcb export pdf --ibt
            ${PCB_REVIEW_ARGS}
            -o "${CMAKE_CURRENT_BINARY_DIR}/${BOARD_NAME}_pcb.pdf"
            "${PROJECT_BASE}.kicad_pcb"
        DEPENDS "${PROJECT_BASE}.kicad_pcb" "${PROJECT_BASE}.kicad_pro"
        VERBATIM)

    # 4. 3D STEP
    set(STEP_ARGS)
    if(BOARD_STEP_NO_DNP)
        list(APPEND STEP_ARGS --no-dnp)
    endif()
    add_custom_target(step DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/${BOARD_NAME}.step")
    add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/${BOARD_NAME}.step"
        COMMAND ${KICAD_CLI_ENV} ${KICADCLI_PROGRAM} pcb export step --subst-models ${STEP_ARGS}
            -o "${CMAKE_CURRENT_BINARY_DIR}/${BOARD_NAME}.step"
            "${PROJECT_BASE}.kicad_pcb"
        DEPENDS "${PROJECT_BASE}.kicad_pcb" "${PROJECT_BASE}.kicad_pro" ${BOARD_MODELS}
        VERBATIM)

    # 5. Production export scaffold
    set(NETLIST_SOURCE "${CMAKE_CURRENT_BINARY_DIR}/netlist_source.cmake")
    file(GENERATE OUTPUT "${NETLIST_SOURCE}" CONTENT [=[
# Keep the schematic filename in the production archive.
file(READ "${NETLIST}" xml)
string(REGEX REPLACE "<source>[^<]*[/\\\\]([^/\\\\<]+)</source>" "<source>\\1</source>" xml "${xml}")
file(WRITE "${NETLIST}" "${xml}")
]=])
    set(PRODUCTION_DIR "${CMAKE_CURRENT_BINARY_DIR}/${BOARD_NAME}_gerber")
    add_custom_target(production DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/${BOARD_NAME}_gerber.zip")
    add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/${BOARD_NAME}_gerber.zip"
        COMMAND ${CMAKE_COMMAND} -E rm -rf "${PRODUCTION_DIR}"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${PRODUCTION_DIR}"
        COMMAND ${KICAD_CLI_ENV} ${KICADCLI_PROGRAM} pcb export gerbers --disable-aperture-macros --no-x2
            -o "${PRODUCTION_DIR}/"
            -l "${COPPER_LAYERS},F.Mask,B.Mask,F.Paste,B.Paste,F.SilkS,B.SilkS,Edge.Cuts"
            "${PROJECT_BASE}.kicad_pcb"
        COMMAND ${KICAD_CLI_ENV} ${KICADCLI_PROGRAM} pcb export drill --excellon-separate-th
            --excellon-units mm -o "${PRODUCTION_DIR}/" "${PROJECT_BASE}.kicad_pcb"
        COMMAND ${KICAD_CLI_ENV} ${KICADCLI_PROGRAM} pcb export pos --format csv --units mm --side both --smd-only
            -o "${PRODUCTION_DIR}/${BOARD_NAME}_pos.csv" "${PROJECT_BASE}.kicad_pcb"
        COMMAND ${KICAD_CLI_ENV} ${KICADCLI_PROGRAM} sch export bom
            --fields "Reference,Value,Footprint,\${QUANTITY},\${DNP},MPN,LCSC,AssemblyNote"
            --labels "Reference,Value,Footprint,Qty,DNP,MPN,LCSC,AssemblyNote"
            --group-by "Value,Footprint,\${DNP},MPN,LCSC,AssemblyNote"
            -o "${PRODUCTION_DIR}/${BOARD_NAME}_bom.csv" "${PROJECT_BASE}.kicad_sch"
        COMMAND ${KICAD_CLI_ENV} ${KICADCLI_PROGRAM} sch export netlist --format kicadxml
            -o "${PRODUCTION_DIR}/${BOARD_NAME}_netlist.xml" "${PROJECT_BASE}.kicad_sch"
        COMMAND ${CMAKE_COMMAND} "-DNETLIST=${PRODUCTION_DIR}/${BOARD_NAME}_netlist.xml"
            -P "${NETLIST_SOURCE}"
        COMMAND ${CMAKE_COMMAND} -E tar cf "${CMAKE_CURRENT_BINARY_DIR}/${BOARD_NAME}_gerber.zip"
            --format=zip "${BOARD_NAME}_gerber"
        DEPENDS ${PCB_INPUTS} "${NETLIST_SOURCE}"
        VERBATIM)
endfunction()
