# Route DAP alternate settings to the EP3 session handler.
set(core "$ENV{HPM_SDK_BASE}/middleware/cherryusb/core/usbd_core.c")
get_filename_component(core "${core}" REALPATH)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${core}")
file(READ "${core}" source)
set(hook [=[
    if (intf_num == 1 && is_device_configured(busid) &&
        (setup->bRequest == USB_REQUEST_GET_INTERFACE || setup->bRequest == USB_REQUEST_SET_INTERFACE)) {
        extern bool dm_dap_alt_request(const struct usb_setup_packet *, uint8_t **, uint32_t *);
        return dm_dap_alt_request(setup, data, len);
    }

]=])
set(match "    uint8_t intf_num = LO_BYTE(setup->wIndex);")
dap_replace(source "${match}" "${match}\n${hook}")
get_target_property(sources ${HPM_SDK_LIB} SOURCES)
list(FIND sources "${core}" index)
if(index LESS 0)
    message(FATAL_ERROR "Recheck Debug Mini DAP SET_INTERFACE adaptation for this CherryUSB version")
endif()
set(output "${CMAKE_CURRENT_BINARY_DIR}/mini-usb/usbd_core.c")
file(WRITE "${output}" "${source}")
list(REMOVE_AT sources ${index})
list(APPEND sources "${output}")
set_property(TARGET ${HPM_SDK_LIB} PROPERTY SOURCES "${sources}")
