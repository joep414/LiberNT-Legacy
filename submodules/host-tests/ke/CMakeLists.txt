host_c_test(NAME ke.lock_owner SOURCE t_lock_owner.c COMPONENT ntoskrnl)
host_c_test(NAME ke.xstate_layout SOURCE t_xstate_layout.c COMPONENT ntoskrnl ARCH amd64)
host_c_test(NAME io.error_log_wakeup SOURCE t_error_log_wakeup.c COMPONENT ntoskrnl TIMEOUT 30)
host_c_test(NAME ke.smp_check SOURCE t_smp_check.c COMPONENT ntoskrnl LIBS pthread)
host_c_test(NAME ke.dispatcher_schedules SOURCE t_dispatcher_schedules.c COMPONENT ntoskrnl)
host_c_test(NAME ke.sleep_tick_count SOURCE t_sleep_tick_count.c COMPONENT ntoskrnl ARCH amd64)
host_c_test(NAME ke.po_sleep_refused SOURCE t_po_sleep_refused.c COMPONENT ntoskrnl)
host_c_test(NAME ke.po_noted_callback SOURCE t_po_noted_callback.c COMPONENT ntoskrnl)
host_c_test(NAME ke.po_display_activity SOURCE t_po_display_activity.c COMPONENT ntoskrnl)
host_c_test(NAME wmi.firmware_block SOURCE t_wmi_firmware_block.c COMPONENT ntoskrnl)
host_c_test(NAME ex.rundown_reuse SOURCE t_rundown_reuse.c COMPONENT ntoskrnl)
host_c_test(NAME ke.dpc_barrier SOURCE t_dpc_barrier.c COMPONENT ntoskrnl LIBS pthread TIMEOUT 30)
host_c_test(NAME ke.dpc_retire_window SOURCE t_dpc_retire_window.c COMPONENT ntoskrnl)
host_c_test(NAME ke.nx_policy SOURCE t_nx_policy.c COMPONENT ntoskrnl ARCH amd64)
host_c_test(NAME ke.po_shutdown SOURCE t_po_shutdown.c COMPONENT ntoskrnl)
host_c_test(NAME ke.group_affinity_index SOURCE t_group_affinity_index.c COMPONENT ntoskrnl)
host_c_test(NAME ke.po_display_callbacks_first SOURCE t_po_display_callbacks_first.c COMPONENT ntoskrnl)
host_c_test(NAME ke.po_setting_callbacks SOURCE t_po_setting_callbacks.c COMPONENT ntoskrnl LIBS pthread TIMEOUT 30)
host_c_test(NAME ke.fault_report SOURCE t_fault_report.c COMPONENT ntoskrnl)
host_c_test(NAME ke.process_flags SOURCE t_process_flags.c COMPONENT ntoskrnl)
host_c_test(NAME ke.thread_flags_alert SOURCE t_thread_flags_alert.c COMPONENT ntoskrnl)
host_c_test(NAME ke.thread_flags_preempt SOURCE t_thread_flags_preempt.c COMPONENT ntoskrnl)
host_c_test(NAME io.error_log_references SOURCE t_error_log_references.c COMPONENT ntoskrnl)
host_c_test(NAME io.hard_error_requester SOURCE t_hard_error_requester.c COMPONENT ntoskrnl)
host_c_test(NAME io.hard_error_status SOURCE t_hard_error_status.c COMPONENT ntoskrnl)
host_c_test(NAME io.verify_volume SOURCE t_verify_volume.c COMPONENT ntoskrnl)
host_c_test(NAME ke.pnp_stack_drivers SOURCE t_pnp_stack_drivers.c COMPONENT ntoskrnl)
host_c_test(NAME kd.boot_dump_volume_lock SOURCE t_boot_dump_volume_lock.c COMPONENT ntoskrnl)
host_c_test(NAME ke.system_start_devices SOURCE t_system_start_devices.c COMPONENT ntoskrnl LIBS pthread)
host_c_test(NAME ke.thread_misc_flags SOURCE t_thread_misc_flags.c COMPONENT ntoskrnl)
host_c_test(NAME ke.pnp_software_device_database SOURCE t_pnp_software_device_database.c COMPONENT ntoskrnl)
host_c_test(NAME ke.pnp_changed_ids SOURCE t_pnp_changed_ids.c COMPONENT ntoskrnl)
host_c_test(NAME ke.pnp_update_ids SOURCE t_pnp_update_ids.c COMPONENT ntoskrnl)
host_c_test(NAME ke.pool_kdbg_region SOURCE t_pool_kdbg_region.c COMPONENT ntoskrnl)

if(TARGET ke_smp_check)
    add_test(NAME ke.smp_check_release_low COMMAND ke_smp_check release-low)
endif()

set(KE_ARM_HAL ${LIBERNT_HOST_SOURCE_ROOT}/ntos/hal/armcommon)
set(KE_ARM_HAL_INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/ntos/hal/arm64 ${KE_ARM_HAL} ${KE_ARM_HAL}/include ${KE_ARM_HAL}/gic
    ${LIBERNT_HOST_SOURCE_ROOT}/hal/arch/common/include ${LIBERNT_BINARY_DIR}/hal/arch/common)
host_c_test(NAME hal.acpi_ecam_offset SOURCE t_acpi_ecam_offset.c COMPONENT ntoskrnl ARCH arm64
    INCLUDES ${KE_ARM_HAL_INCLUDES} DEFINES _NTHAL_ _NTHALDLL_)
host_c_test(NAME ke.arm64_cpacr_fp_simd SOURCE t_arm64_cpacr_fp_simd.c COMPONENT ntoskrnl ARCH arm64
    INCLUDES ${KE_ARM_HAL_INCLUDES} DEFINES _NTHAL_ _NTHALDLL_)
host_c_test(NAME io.pnp_boot_setting_allocation SOURCE t_pnp_boot_setting_allocation.c COMPONENT ntoskrnl
    INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/rtl SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/rtl/resourcelength.c)

host_c_test(NAME io.pnp_boot_setting_placement SOURCE t_pnp_boot_setting_placement.c COMPONENT ntoskrnl)

host_c_test(NAME io.pnp_resdb_boot_setting SOURCE t_pnp_resdb_boot_setting.c COMPONENT ntoskrnl
    INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/rtl SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/rtl/resourcelength.c)

host_c_test(NAME kd.break_in_keyboard SOURCE t_kd_break_in.c COMPONENT ntoskrnl)
host_c_test(NAME kd.break_in_network SOURCE t_kd_net_break_in.c COMPONENT ntoskrnl)
host_c_test(NAME ps.working_set_watch_query SOURCE t_working_set_watch_query.c COMPONENT ntoskrnl)
host_c_test(NAME ps.process_fault_flags SOURCE t_process_fault_flags.c COMPONENT ntoskrnl)
host_c_test(NAME kd.terminal_size_answer SOURCE t_kd_terminal_size_answer.c COMPONENT ntoskrnl)
host_c_test(NAME ke.fstub_partition_style SOURCE t_fstub_partition_style.c COMPONENT ntoskrnl)
host_c_test(NAME ps.tls_cell SOURCE t_ps_tls_cell.c COMPONENT ntoskrnl)
host_c_test(NAME ps.suspend_ended_thread SOURCE t_suspend_ended_thread.c COMPONENT ntoskrnl)
host_c_test(NAME ke.amd64_hal_ipi_abi SOURCE t_amd64_hal_ipi_abi.c COMPONENT lib_hal_smp ARCH amd64)
host_c_test(NAME ke.kd_bus_data SOURCE t_kd_bus_data.c COMPONENT ntoskrnl)
host_c_test(NAME ke.kd_usb_keyboard_drop SOURCE t_kd_usb_keyboard_drop.c COMPONENT ntoskrnl)
host_c_test(NAME ke.kd_boot_log_crash_drop SOURCE t_kd_boot_log_crash_drop.c COMPONENT ntoskrnl)
host_c_test(NAME ke.kd_boot_log_system_partition SOURCE t_kd_boot_log_system_partition.c COMPONENT ntoskrnl)
host_c_test(NAME ke.kd_boot_log_ring SOURCE t_kd_boot_log_ring.c COMPONENT ntoskrnl)
host_c_test(NAME kd.log_release SOURCE t_kd_log_release.c COMPONENT ntoskrnl)
host_c_test(NAME kd.dbgcap_ring_release SOURCE t_dbgcap_ring_release.c)
host_c_test(NAME ke.user_name_capture.object_by_name SOURCE t_user_name_capture_object.c COMPONENT ntoskrnl)
host_c_test(NAME ke.user_name_capture.paging_file_name SOURCE t_user_name_capture_paging.c COMPONENT ntoskrnl)
host_c_test(NAME mm.paging_file_old_dump SOURCE t_paging_file_old_dump.c COMPONENT ntoskrnl)
host_c_test(NAME mm.mdl_chunks_no_trim SOURCE t_mdl_chunks_no_trim.c COMPONENT ntoskrnl)
host_c_test(NAME mm.contiguous_irql SOURCE t_mm_contiguous_irql.c COMPONENT ntoskrnl)
host_c_test(NAME kd.live_dump_copy SOURCE t_live_dump_copy.c COMPONENT ntoskrnl)
host_c_test(NAME kd.crash_dump_transfers SOURCE t_crash_dump_transfers.c COMPONENT ntoskrnl)
host_c_test(NAME ke.amd64_cache_range_flush SOURCE t_amd64_cache_range_flush.c COMPONENT ntoskrnl ARCH amd64)
host_c_test(NAME ke.quark_cache_topology SOURCE t_quark_cache_topology.c COMPONENT ntoskrnl)
foreach(Arch i386 amd64)
    host_extract(${CMAKE_CURRENT_BINARY_DIR}/${Arch}_invalidate_code.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/ntos/ke/${Arch}/cpu.c
        FUNCTIONS KiInvalidateCachesWorker? KeInvalidateAllCaches)
    host_c_test(NAME ke.${Arch}_invalidate_all_caches SOURCE t_invalidate_all_caches.c COMPONENT ntoskrnl
        INCLUDES ${CMAKE_CURRENT_BINARY_DIR} DEFINES TEST_CODE="${Arch}_invalidate_code.h"
        SOURCES ${CMAKE_CURRENT_BINARY_DIR}/${Arch}_invalidate_code.h)
endforeach()
host_extract(${CMAKE_CURRENT_BINARY_DIR}/i386_memory_type_state.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/ntos/include/internal/i386/ke.h
    BLOCKS "typedef struct _KI_MEMORY_TYPE_CHANGE" "} KI_MEMORY_TYPE_CHANGE, *PKI_MEMORY_TYPE_CHANGE;")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/i386_memory_type_change.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/ntos/ke/i386/mtrr.c
    FUNCTIONS KiBeginMemoryTypeChange KiEndMemoryTypeChange)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/i386_pat_code.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/ntos/ke/i386/patpge.c
    FUNCTIONS KiLoadPageAttributeTable KiInitializePAT)
host_c_test(NAME ke.i386_pat SOURCE t_i386_pat.c COMPONENT ntoskrnl INCLUDES ${CMAKE_CURRENT_BINARY_DIR}
    SOURCES ${CMAKE_CURRENT_BINARY_DIR}/i386_memory_type_state.h ${CMAKE_CURRENT_BINARY_DIR}/i386_memory_type_change.h
            ${CMAKE_CURRENT_BINARY_DIR}/i386_pat_code.h)
host_c_test(NAME ke.i386_mtrr_write_combine SOURCE t_i386_mtrr_write_combine.c COMPONENT ntoskrnl
    INCLUDES ${CMAKE_CURRENT_BINARY_DIR} SOURCES ${CMAKE_CURRENT_BINARY_DIR}/i386_memory_type_state.h)
host_c_test(NAME kd.file_io_silent SOURCE t_kd_file_io_silent.c COMPONENT ntoskrnl)
host_c_test(NAME ex.workqueue_dynamic_exit SOURCE t_workqueue_dynamic_exit.c COMPONENT ntoskrnl)
host_c_test(NAME ex.time_zone_clock SOURCE t_ex_time_zone_clock.c COMPONENT ntoskrnl)
host_c_test(NAME ex.worker_handback SOURCE t_ex_worker_handback.c COMPONENT ntoskrnl)
host_c_test(NAME io.boot_driver_up_only SOURCE t_io_boot_driver_up.c COMPONENT ntoskrnl)
host_c_test(NAME io.boot_device_usage SOURCE t_io_boot_device_usage.c COMPONENT ntoskrnl)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/cm_decode.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/rtl/resourcelength.c
    BLOCKS "typedef struct _RTLP_LENGTH_FORM" "}" "static const RTLP_LENGTH_FORM RtlpLengthForms" "}"
    FUNCTIONS RtlpExpandLength RtlCmDecodeMemIoResource)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/cm_next.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/ntos/io/pnpdbg.c
    FUNCTIONS PipGetNextCmPartialDescriptor)
host_c_test(NAME io.resource_reclaim SOURCE t_io_resource_reclaim.c COMPONENT ntoskrnl
            INCLUDES ${CMAKE_CURRENT_BINARY_DIR} SOURCES ${CMAKE_CURRENT_BINARY_DIR}/cm_decode.h ${CMAKE_CURRENT_BINARY_DIR}/cm_next.h)
host_c_test(NAME io.object_flags SOURCE t_io_object_flags.c COMPONENT ntoskrnl)
host_c_test(NAME mm.system_image_keeps_section SOURCE t_mm_system_image_section.c COMPONENT ntoskrnl)
host_c_test(NAME ke.amd64_freeze_targets SOURCE t_amd64_freeze_targets.c COMPONENT ntoskrnl ARCH amd64)
host_c_test(NAME ke.amd64_freeze_switch SOURCE t_amd64_freeze_switch.c COMPONENT ntoskrnl ARCH amd64)
host_c_test(NAME kd.switch_processor SOURCE t_kd_switch_processor.c COMPONENT ntoskrnl)

host_c_test(NAME kd.switch_unavailable_arm SOURCE t_kd_switch_unavailable.c COMPONENT ntoskrnl ARCH arm
    DEFINES KD_SWITCH_SOURCE="ntos/ke/arm/mproc.c" KD_SWITCH_OTHER_ARCHITECTURE)
host_c_test(NAME kd.switch_unavailable_ppc SOURCE t_kd_switch_unavailable.c COMPONENT ntoskrnl ARCH ppc
    DEFINES KD_SWITCH_SOURCE="ntos/ke/ppc/mp.c" KD_SWITCH_OTHER_ARCHITECTURE)
host_c_test(NAME kd.switch_unavailable_i386 SOURCE t_kd_switch_unavailable.c COMPONENT ntoskrnl
    DEFINES KD_SWITCH_SOURCE="ntos/ke/i386/freeze.c")

host_c_test(NAME ke.amd64_freeze_timeout SOURCE t_amd64_freeze_timeout.c COMPONENT ntoskrnl ARCH amd64)
host_c_test(NAME ke.amd64_freeze_held_waiter SOURCE t_amd64_freeze_held_waiter.c COMPONENT ntoskrnl ARCH amd64)
host_c_test(NAME ke.amd64_freeze_publication SOURCE t_amd64_freeze_publication.c COMPONENT ntoskrnl ARCH amd64 LIBS pthread TIMEOUT 30)
host_c_test(NAME ke.amd64_freeze_debug_registers SOURCE t_amd64_freeze_debug_registers.c COMPONENT ntoskrnl ARCH amd64)
host_c_test(NAME ke.freeze_owner SOURCE t_freeze_owner.c COMPONENT ntoskrnl)
host_c_test(NAME ke.ready_queue_balance SOURCE t_ready_queue_balance.c COMPONENT ntoskrnl ARCH amd64)
host_c_test(NAME ke.ready_queue_starvation SOURCE t_ready_queue_starvation.c COMPONENT ntoskrnl ARCH amd64)
host_c_test(NAME ke.bugcheck_freeze_failure SOURCE t_bugcheck_freeze_failure.c COMPONENT ntoskrnl)

host_c_test(NAME ke.apc_delivery_order SOURCE t_apc_delivery_order.c COMPONENT ntoskrnl ARCH arm64)
add_test(NAME ke.apc_delivery_order_control COMMAND ke_apc_delivery_order lose-interrupts)
set_tests_properties(ke.apc_delivery_order_control PROPERTIES WILL_FAIL TRUE)

# TODO: compile trapc.c and usercall.c themselves in this test
function(ke_extract OUTPUT)
    cmake_parse_arguments(E "" "SOURCE" "FUNCTIONS" ${ARGN})
    add_custom_command(OUTPUT ${OUTPUT}
        COMMAND ${CMAKE_COMMAND} "-DSOURCE=${E_SOURCE}" "-DOUTPUT=${OUTPUT}" "-DFUNCTIONS=${E_FUNCTIONS}"
                -P ${CMAKE_CURRENT_SOURCE_DIR}/extract.cmake
        DEPENDS ${E_SOURCE} ${CMAKE_CURRENT_SOURCE_DIR}/extract.cmake
        VERBATIM)
endfunction()
ke_extract(${CMAKE_CURRENT_BINARY_DIR}/arm64_service_leave.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/ntos/include/internal/arm64/ke.h
    FUNCTIONS KiLeaveServiceException)
ke_extract(${CMAKE_CURRENT_BINARY_DIR}/arm64_service_exit.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/ntos/ke/arm64/usercall.c
    FUNCTIONS KiExceptionExit)
ke_extract(${CMAKE_CURRENT_BINARY_DIR}/arm64_service_frame_code.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/ntos/ke/arm64/trapc.c
    FUNCTIONS KiArm64LinkServiceFrame? KiArm64HandleSystemService KiArm64DeliverServiceUserApc KiArm64UserServiceInstruction
              KiArm64UserServiceDispatch KiArm64UserServiceComplete)
add_executable(ke_arm64_service_frame t_arm64_service_frame.c
    ${CMAKE_CURRENT_BINARY_DIR}/arm64_service_leave.h
    ${CMAKE_CURRENT_BINARY_DIR}/arm64_service_exit.h
    ${CMAKE_CURRENT_BINARY_DIR}/arm64_service_frame_code.h)
target_compile_options(ke_arm64_service_frame PRIVATE -std=gnu11 -Wall)
target_include_directories(ke_arm64_service_frame PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME ke.arm64_service_frame COMMAND ke_arm64_service_frame ${LIBERNT_HOST_SOURCE_ROOT}/ntos/ke/arm64/trapvec.S)

if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux")
    find_program(KE_ARM64_CLANG NAMES clang)
    find_program(KE_ARM64_LD NAMES ld.lld)
    find_program(KE_ARM64_QEMU NAMES qemu-aarch64)
    find_program(KE_ARM64_NM NAMES llvm-nm)
    find_program(KE_ARM64_OBJDUMP NAMES llvm-objdump)
endif()
host_c_test(NAME ke.crash_control_type SOURCE t_registry_value_type.c COMPONENT ntoskrnl DEFINES CASE_IODUMP)
host_c_test(NAME kd.dump_registry_type SOURCE t_registry_value_type.c COMPONENT ntoskrnl DEFINES CASE_KDDUMP)
host_c_test(NAME ex.sysinfo_registry_type SOURCE t_registry_value_type.c COMPONENT ntoskrnl DEFINES CASE_SYSINFO)
host_c_test(NAME io.interface_name SOURCE t_io_interface_name.c COMPONENT ntoskrnl)
host_c_test(NAME ob.rollback_handle_count SOURCE t_ob_rollback_handle_count.c COMPONENT ntoskrnl)
host_c_test(NAME ob.creator_access SOURCE t_ob_creator_access.c COMPONENT ntoskrnl)
host_c_test(NAME ke.shared_flag_words SOURCE t_shared_flag_words.c COMPONENT ntoskrnl)
host_c_test(NAME dbgk.queue_message SOURCE t_dbgk_queue_message.c COMPONENT ntoskrnl)
host_c_test(NAME se.token_attributes SOURCE t_se_token_attributes.c COMPONENT ntoskrnl)
add_library(ke_rtl_tables OBJECT ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/rtl/hashtable.c ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/rtl/sid.c)
hostwdk_flags(ke_rtl_tables)
target_include_directories(ke_rtl_tables BEFORE PRIVATE ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/rtl)
host_c_test(NAME se.lowbox_entries SOURCE t_se_lowbox_entries.c COMPONENT ntoskrnl LIBS $<TARGET_OBJECTS:ke_rtl_tables>)
host_c_test(NAME se.linked_sessions SOURCE t_se_linked_sessions.c COMPONENT ntoskrnl)
host_c_test(NAME se.token_lock_order SOURCE t_se_token_lock_order.c COMPONENT ntoskrnl)
host_c_test(NAME se.access_filter_lock SOURCE t_se_access_filter_lock.c COMPONENT ntoskrnl)
host_c_test(NAME se.token_adjust_write SOURCE t_se_token_adjust_write.c COMPONENT ntoskrnl)
host_c_test(NAME se.token_dynamic_part SOURCE t_se_token_dynamic_part.c COMPONENT ntoskrnl)
host_c_test(NAME se.token_set_lock SOURCE t_se_token_set_lock.c COMPONENT ntoskrnl)
host_c_test(NAME se.privilege_level SOURCE t_se_privilege_level.c COMPONENT ntoskrnl LIBS $<TARGET_OBJECTS:ke_rtl_tables>
    SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/rtl/acl.c ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/rtl/sd.c
        ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/rtl/accessmask.c
    INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/rtl)
host_c_test(NAME se.process_token SOURCE t_se_process_token.c COMPONENT ntoskrnl LIBS $<TARGET_OBJECTS:ke_rtl_tables> -Wl,--gc-sections
    SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/rtl/acl.c ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/rtl/sd.c
        ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/rtl/accessmask.c
    INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/rtl
    OPTIONS -ffunction-sections -fdata-sections)
host_c_test(NAME ob.token_label SOURCE t_ob_token_label.c COMPONENT ntoskrnl LIBS $<TARGET_OBJECTS:ke_rtl_tables>
    SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/rtl/acl.c ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/rtl/sd.c
        ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/rtl/accessmask.c
    INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/rtl)
host_c_test(NAME se.creator_sacl SOURCE t_se_creator_sacl.c COMPONENT ntoskrnl LIBS $<TARGET_OBJECTS:ke_rtl_tables>
    SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/rtl/acl.c ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/rtl/sd.c
        ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/rtl/accessmask.c
    INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/rtl)
host_c_test(NAME se.audit_client SOURCE t_se_audit_client.c COMPONENT ntoskrnl)
host_c_test(NAME se.token_admin SOURCE t_se_token_admin.c COMPONENT ntoskrnl LIBS $<TARGET_OBJECTS:ke_rtl_tables>
    SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/rtl/sidhash.c
    INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/rtl)
host_c_test(NAME fsrtl.notify_name SOURCE t_fsrtl_notify_name.c COMPONENT ntoskrnl)
host_c_test(NAME inbv.display_release SOURCE t_inbv_display_release.c COMPONENT ntoskrnl)
host_c_test(NAME kd.stop_screen SOURCE t_kd_stop_screen.c COMPONENT ntoskrnl)
host_c_test(NAME kd.unanswered_prompt SOURCE t_kd_unanswered_prompt.c COMPONENT ntoskrnl)
host_c_test(NAME inbv.boot_screen_query SOURCE t_inbv_boot_screen_query.c COMPONENT ntoskrnl)
host_c_test(NAME inbv.memory_display SOURCE t_inbv_memory_display.c COMPONENT ntoskrnl)
host_c_test(NAME inbv.memory_display_once SOURCE t_inbv_memory_display_once.c COMPONENT ntoskrnl)
host_c_test(NAME inbv.screen_given_up SOURCE t_inbv_screen_given_up.c COMPONENT ntoskrnl)
host_c_test(NAME bootvid.memory_display SOURCE t_bootvid_memory_display.c
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/drivers/base/bootvid)
host_c_test(NAME ke.alpc_callback SOURCE t_alpc_callback.c COMPONENT ntoskrnl)
host_c_test(NAME ke.alpc_reply_in_progress SOURCE t_alpc_reply_in_progress.c COMPONENT ntoskrnl)
host_c_test(NAME hal.pci_route_cache SOURCE t_pci_route_cache.c COMPONENT ntoskrnl)

host_c_test(NAME ke.arm64_counter_read SOURCE t_arm64_counter_read.c COMPONENT ntoskrnl ARCH arm64
    INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/ntos/arch/arm64/include)
host_c_test(NAME ke.arm64_counter_read_user SOURCE t_arm64_counter_read_user.c COMPONENT ntdll ARCH arm64)

host_c_test(NAME ke.riscv_idle_clock SOURCE t_riscv_idle_clock.c COMPONENT ntoskrnl ARCH riscv64)
host_c_test(NAME ke.arm_boot_mark SOURCE t_arm_boot_mark.c COMPONENT ntoskrnl ARCH arm
    OPTIONS -fsanitize=address,undefined -fno-sanitize-recover=all LIBS -fsanitize=address,undefined)
host_c_test(NAME ke.arm_abort_status SOURCE t_arm_abort_status.c COMPONENT ntoskrnl ARCH arm)
host_c_test(NAME ke.arm_startup_root SOURCE t_arm_startup_root.c COMPONENT ntoskrnl ARCH arm)
host_c_test(NAME ke.arm_dpc_stack SOURCE t_arm_dpc_stack.c COMPONENT ntoskrnl ARCH arm)
host_c_test(NAME ke.arm_firmware_call SOURCE t_arm_firmware_call.c COMPONENT ntoskrnl ARCH arm)
set(KE_ARM_HAL ${LIBERNT_HOST_SOURCE_ROOT}/ntos/hal)
host_c_test(NAME ke.arm_secondary_dispatch SOURCE t_arm_secondary_dispatch.c COMPONENT ntoskrnl ARCH arm
    INCLUDES ${KE_ARM_HAL}/armcommon/include ${KE_ARM_HAL}/armcommon/gic ${KE_ARM_HAL}/armcommon ${KE_ARM_HAL}/arm
             ${LIBERNT_HOST_SOURCE_ROOT}/hal/arch/common/include)

find_program(KE_ARM_CLANG NAMES clang)
find_program(KE_ARM_LD NAMES ld.lld ld.lld-mp-21 ld.lld-mp-19)
find_program(KE_ARM_QEMU NAMES qemu-system-arm)
if(KE_ARM_CLANG AND KE_ARM_LD AND KE_ARM_QEMU)
    set(KE_ARM_OVERFLOW_DIR ${CMAKE_CURRENT_BINARY_DIR}/arm-stack-overflow)
    set(KE_ARM_TARGET --target=armv7a-none-eabi -mfloat-abi=softfp -march=armv7-a -mfpu=vfpv3)
    set(KE_ARM_TRAP ${CMAKE_CURRENT_BINARY_DIR}/arm_trap.o)
    add_custom_command(OUTPUT ${KE_ARM_TRAP}
        COMMAND ${KE_ARM_CLANG} ${KE_ARM_TARGET} -I ${LIBERNT_HOST_SOURCE_ROOT} -MD -MF ${KE_ARM_TRAP}.d
                -c ${CMAKE_CURRENT_SOURCE_DIR}/arm_trap.S -o ${KE_ARM_TRAP}
        DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/arm_trap.S
        DEPFILE ${KE_ARM_TRAP}.d
        VERBATIM)
    add_custom_command(OUTPUT ${KE_ARM_OVERFLOW_DIR}/harness_asm.o
        COMMAND ${KE_ARM_CLANG} ${KE_ARM_TARGET} -c ${CMAKE_CURRENT_SOURCE_DIR}/arm_stack_overflow_harness.S
                -o ${KE_ARM_OVERFLOW_DIR}/harness_asm.o
        DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/arm_stack_overflow_harness.S
        VERBATIM)
    set(KE_ARM_OVERFLOW_IMAGES)
    foreach(Scenario 1 2)
        add_custom_command(OUTPUT ${KE_ARM_OVERFLOW_DIR}/image${Scenario}.elf
            COMMAND ${KE_ARM_CLANG} ${KE_ARM_TARGET} -O1 -mthumb -ffreestanding -fno-builtin -DSCENARIO=${Scenario}
                    -c ${CMAKE_CURRENT_SOURCE_DIR}/arm_stack_overflow_harness.c -o ${KE_ARM_OVERFLOW_DIR}/harness${Scenario}.o
            COMMAND ${KE_ARM_LD} --unresolved-symbols=ignore-all -T ${CMAKE_CURRENT_SOURCE_DIR}/arm_harness.ld -o ${KE_ARM_OVERFLOW_DIR}/image${Scenario}.elf
                    ${KE_ARM_TRAP} ${KE_ARM_OVERFLOW_DIR}/harness_asm.o ${KE_ARM_OVERFLOW_DIR}/harness${Scenario}.o
            DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/arm_stack_overflow_harness.c ${CMAKE_CURRENT_SOURCE_DIR}/arm_harness.ld
                    ${KE_ARM_TRAP} ${KE_ARM_OVERFLOW_DIR}/harness_asm.o
            VERBATIM)
        list(APPEND KE_ARM_OVERFLOW_IMAGES ${KE_ARM_OVERFLOW_DIR}/image${Scenario}.elf)
    endforeach()
    add_custom_target(ke_arm_stack_overflow_images ALL DEPENDS ${KE_ARM_OVERFLOW_IMAGES})
    add_test(NAME ke.arm_stack_overflow
        COMMAND ${CMAKE_COMMAND} -DQEMU=${KE_ARM_QEMU}
                -DIMAGE_1=${KE_ARM_OVERFLOW_DIR}/image1.elf
                "-DWHAT_1=a kernel stack overflow into the guard bugchecks UNEXPECTED_KERNEL_MODE_TRAP/EXCEPTION_DOUBLE_FAULT on the panic stack"
                -DIMAGE_2=${KE_ARM_OVERFLOW_DIR}/image2.elf
                "-DWHAT_2=an ordinary kernel data abort still reaches KiArmTrapDispatch"
                -P ${CMAKE_CURRENT_SOURCE_DIR}/arm_qemu_semihost.cmake)
    set_tests_properties(ke.arm_stack_overflow PROPERTIES TIMEOUT 60)

    set(KE_ARM_CALL_DIR ${CMAKE_CURRENT_BINARY_DIR}/arm-call-on-stack)
    add_custom_command(OUTPUT ${KE_ARM_CALL_DIR}/image.elf
        COMMAND ${CMAKE_COMMAND} -E make_directory ${KE_ARM_CALL_DIR}
        COMMAND ${KE_ARM_CLANG} ${KE_ARM_TARGET} -c ${CMAKE_CURRENT_SOURCE_DIR}/arm_call_on_stack_harness.S
                -o ${KE_ARM_CALL_DIR}/harness_asm.o
        COMMAND ${KE_ARM_CLANG} ${KE_ARM_TARGET} -O1 -mthumb -ffreestanding -fno-builtin
                -c ${CMAKE_CURRENT_SOURCE_DIR}/arm_call_on_stack_harness.c -o ${KE_ARM_CALL_DIR}/harness.o
        COMMAND ${KE_ARM_LD} --unresolved-symbols=ignore-all -T ${CMAKE_CURRENT_SOURCE_DIR}/arm_harness.ld
                -o ${KE_ARM_CALL_DIR}/image.elf ${KE_ARM_TRAP} ${KE_ARM_CALL_DIR}/harness_asm.o ${KE_ARM_CALL_DIR}/harness.o
        DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/arm_call_on_stack_harness.S ${CMAKE_CURRENT_SOURCE_DIR}/arm_call_on_stack_harness.c
                ${CMAKE_CURRENT_SOURCE_DIR}/arm_harness.ld ${KE_ARM_TRAP}
        VERBATIM)
    add_custom_target(ke_arm_call_on_stack_image ALL DEPENDS ${KE_ARM_CALL_DIR}/image.elf)
    add_dependencies(ke_arm_call_on_stack_image ke_arm_stack_overflow_images)
    add_test(NAME ke.arm_call_on_stack
        COMMAND ${CMAKE_COMMAND} -DQEMU=${KE_ARM_QEMU} -DIMAGE_1=${KE_ARM_CALL_DIR}/image.elf
                "-DWHAT_1=KiArmCallOnStack runs the routine on the given stack and returns to the caller's stack"
                -P ${CMAKE_CURRENT_SOURCE_DIR}/arm_qemu_semihost.cmake)
    set_tests_properties(ke.arm_call_on_stack PROPERTIES TIMEOUT 60)
endif()

find_program(KE_ARM64_QEMU NAMES qemu-system-aarch64)
if(KE_ARM_CLANG AND KE_ARM_LD AND KE_ARM64_QEMU)
    set(KE_ARM64_CPACR ${CMAKE_CURRENT_BINARY_DIR}/arm64-cpacr)
    set(KE_ARM64_TARGET --target=aarch64-none-elf -march=armv8.2-a)
    add_custom_command(OUTPUT ${KE_ARM64_CPACR}.elf
        COMMAND ${KE_ARM_CLANG} ${KE_ARM64_TARGET} -I ${LIBERNT_HOST_SOURCE_ROOT}
                -c ${CMAKE_CURRENT_SOURCE_DIR}/arm64_cpacr_harness.S -o ${KE_ARM64_CPACR}-asm.o
        COMMAND ${KE_ARM_CLANG} ${KE_ARM64_TARGET} -O1 -ffreestanding -fno-builtin -mgeneral-regs-only -mstrict-align
                -c ${CMAKE_CURRENT_SOURCE_DIR}/arm64_cpacr_harness.c -o ${KE_ARM64_CPACR}.o
        COMMAND ${KE_ARM_LD} --unresolved-symbols=ignore-all -T ${CMAKE_CURRENT_SOURCE_DIR}/arm_harness.ld
                -o ${KE_ARM64_CPACR}.elf ${KE_ARM64_CPACR}-asm.o ${KE_ARM64_CPACR}.o
        DEPENDS arm64_cpacr_harness.S arm64_cpacr_harness.c arm_harness.ld
                ${LIBERNT_HOST_SOURCE_ROOT}/bootloader/arch/arm64/entry.S ${LIBERNT_HOST_SOURCE_ROOT}/ntos/hal/arm64/smp_trampoline.S
        VERBATIM)
    add_custom_target(ke_arm64_cpacr_entry_image ALL DEPENDS ${KE_ARM64_CPACR}.elf)
    add_test(NAME ke.arm64_cpacr_entry
        COMMAND ${CMAKE_COMMAND} -DQEMU=${KE_ARM64_QEMU} "-DMACHINE=virt,virtualization=on;-cpu;max" -DIMAGE_1=${KE_ARM64_CPACR}.elf
                "-DWHAT_1=the boot loader and the processor start code enable FP/SIMD in the real CPACR_EL1"
                -P ${CMAKE_CURRENT_SOURCE_DIR}/arm_qemu_semihost.cmake)
    set_tests_properties(ke.arm64_cpacr_entry PROPERTIES TIMEOUT 60)
endif()

set(KE_IOARCNAME ${LIBERNT_HOST_SOURCE_ROOT}/ntos/io/iomgr/ioarcname.c)
host_c_test(NAME ke.arc_system_partition_wait SOURCE t_arc_system_partition_wait.c COMPONENT ntoskrnl)

set(KE_ACPI_SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/drivers/bus/acpi)
host_c_test(NAME ke.acpi_pdo_power_state SOURCE t_acpi_pdo_power_state.c COMPONENT acpi DEFINES ACPI_USE_SYSTEM_INTTYPES
    SOURCES ${KE_ACPI_SOURCE}/busmgr/bus.c ${KE_ACPI_SOURCE}/busmgr/power.c)
host_c_test(NAME ke.acpi_power_resource_gpio SOURCE t_acpi_power_resource_gpio.c COMPONENT acpi DEFINES ACPI_USE_SYSTEM_INTTYPES
    SOURCES ${KE_ACPI_SOURCE}/busmgr/bus.c)

if(CMAKE_C_COMPILER_ID MATCHES "Clang")
    set(FrameLimit -Wframe-larger-than=640 -Werror=frame-larger-than)
else()
    set(FrameLimit -Werror=frame-larger-than=640)
endif()
host_c_test(NAME ke.cmbatt_stack SOURCE t_cmbatt_stack.c COMPONENT cmbatt OPTIONS ${FrameLimit})

host_extract(${CMAKE_CURRENT_BINARY_DIR}/i386_boot_address_types.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/ndk/i386/mmtypes.h
    BLOCKS "typedef struct _HARDWARE_PTE_X86" "} HARDWARE_PTE_X86, *PHARDWARE_PTE_X86;")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/i386_boot_address_gdt.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/ndk/i386/ketypes.h
    BLOCKS "typedef struct _KGDTENTRY" "} KGDTENTRY, *PKGDTENTRY;")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/i386_boot_address_kiinit.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/ntos/ke/i386/kiinit.c
    FUNCTIONS KiGetMachineBootPointers)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/i386_boot_address_patpge.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/ntos/ke/i386/patpge.c
    FUNCTIONS Ki386IdentityMapMakeValid Ki386ConvertPte)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/i386_boot_address_nmi.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/ntos/ke/i386/traphdlr.c
    BLOCKS "    NmiTss = (PKTSS)" "    KeGetPcr()->TSS = NmiTss;")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/i386_boot_address_double_fault.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/ntos/ke/i386/traphdlr.c
    BLOCKS "    DfTss  = (PKTSS)" "    KeGetPcr()->TSS = DfTss;")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/i386_boot_address_ldt.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/ntos/ke/i386/ldt.c
    FUNCTIONS PspIsDescriptorValid)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/i386_boot_address_ldt_base.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/ntos/ke/i386/ldt.c
    FUNCTIONS KiGetProcessLdt)
add_executable(ke_i386_boot_address_shift t_i386_boot_address_shift.c ${CMAKE_CURRENT_BINARY_DIR}/i386_boot_address_types.h
    ${CMAKE_CURRENT_BINARY_DIR}/i386_boot_address_gdt.h ${CMAKE_CURRENT_BINARY_DIR}/i386_boot_address_kiinit.h
    ${CMAKE_CURRENT_BINARY_DIR}/i386_boot_address_patpge.h ${CMAKE_CURRENT_BINARY_DIR}/i386_boot_address_nmi.h
    ${CMAKE_CURRENT_BINARY_DIR}/i386_boot_address_double_fault.h ${CMAKE_CURRENT_BINARY_DIR}/i386_boot_address_ldt.h
    ${CMAKE_CURRENT_BINARY_DIR}/i386_boot_address_ldt_base.h)
target_compile_options(ke_i386_boot_address_shift PRIVATE -std=gnu11 -g -O1 -Wall -Wno-pointer-to-int-cast -Wno-int-to-pointer-cast
                       -fsanitize=undefined -fno-sanitize-recover=undefined)
target_link_options(ke_i386_boot_address_shift PRIVATE -fsanitize=undefined)
target_include_directories(ke_i386_boot_address_shift PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
foreach(_case descriptor page_table convert nmi double_fault ldt_entry ldt_base)
    add_test(NAME ke.i386_boot_address_shift_${_case} COMMAND ke_i386_boot_address_shift ${_case})
endforeach()

host_c_test(NAME ke.cmbatt_time SOURCE t_cmbatt_time.c COMPONENT cmbatt)
host_c_test(NAME ke.cmbatt_trip_point SOURCE t_cmbatt_trip_point.c COMPONENT cmbatt)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/i386_ldt_switch_gdt.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/ndk/i386/ketypes.h
    BLOCKS "typedef struct _KGDTENTRY" "} KGDTENTRY, *PKGDTENTRY;")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/i386_ldt_switch_load.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/ntos/ke/i386/ldt.c
    FUNCTIONS KiLoadProcessLdt?)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/i386_ldt_switch_swap.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/ntos/ke/i386/context.c
    FUNCTIONS KiSwapProcess)
add_executable(ke_i386_ldt_switch t_i386_ldt_switch.c ${CMAKE_CURRENT_BINARY_DIR}/i386_ldt_switch_gdt.h
    ${CMAKE_CURRENT_BINARY_DIR}/i386_ldt_switch_load.h ${CMAKE_CURRENT_BINARY_DIR}/i386_ldt_switch_swap.h)
target_compile_options(ke_i386_ldt_switch PRIVATE -std=gnu11 -g -O1 -Wall -Wno-unused-function)
target_include_directories(ke_i386_ldt_switch PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME ke.i386_ldt_switch COMMAND ke_i386_ldt_switch)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/i386_floating_save_context.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/ntos/include/internal/i386/ke.h
    BLOCKS "typedef struct _FLOATING_SAVE_CONTEXT" "} FLOATING_SAVE_CONTEXT, *PFLOATING_SAVE_CONTEXT;")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/i386_floating_save_trap.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/ntos/ke/i386/traphdlr.c
    FUNCTIONS KiTrap07Handler)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/i386_floating_save_save.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/ntos/ke/i386/cpu.c
    BLOCKS "KeSaveFloatingPointState(" "}")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/i386_floating_save_restore.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/ntos/ke/i386/cpu.c
    BLOCKS "KeRestoreFloatingPointState(" "}")
add_executable(ke_i386_floating_save t_i386_floating_save.c ${CMAKE_CURRENT_BINARY_DIR}/i386_floating_save_context.h
    ${CMAKE_CURRENT_BINARY_DIR}/i386_floating_save_trap.h ${CMAKE_CURRENT_BINARY_DIR}/i386_floating_save_save.h
    ${CMAKE_CURRENT_BINARY_DIR}/i386_floating_save_restore.h)
target_compile_options(ke_i386_floating_save PRIVATE -std=gnu11 -g -O1 -Wall -Wno-unused-function)
target_include_directories(ke_i386_floating_save PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME ke.i386_floating_save COMMAND ke_i386_floating_save)

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    host_extract(${CMAKE_CURRENT_BINARY_DIR}/i386_ldt_growth_code.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/ntos/ke/i386/ldt.c
        BLOCKS "typedef struct _KI_LDT_CHANGE" "} KI_LDT_CHANGE, *PKI_LDT_CHANGE;"
        FUNCTIONS KiGetProcessLdt KiSetProcessLdt KiGrowProcessLdt KiSetLdtEntry NtSetLdtEntries)
    add_executable(ke_i386_ldt_growth t_i386_ldt_growth.c ${CMAKE_CURRENT_BINARY_DIR}/i386_ldt_growth_code.h
        ${CMAKE_CURRENT_BINARY_DIR}/i386_ldt_switch_gdt.h ${CMAKE_CURRENT_BINARY_DIR}/i386_boot_address_ldt.h)
    target_compile_options(ke_i386_ldt_growth PRIVATE -std=gnu11 -g -O1 -Wall -Wno-unused-function -Wno-unused-variable
                           -Wno-pointer-to-int-cast -Wno-int-to-pointer-cast)
    target_include_directories(ke_i386_ldt_growth PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
    add_test(NAME ke.i386_ldt_growth COMMAND ke_i386_ldt_growth)

    host_extract(${CMAKE_CURRENT_BINARY_DIR}/i386_trap_exit_frame.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/ndk/i386/ketypes.h
        BLOCKS "typedef struct _KTRAP_FRAME" "} KTRAP_FRAME, *PKTRAP_FRAME;")
    host_extract(${CMAKE_CURRENT_BINARY_DIR}/i386_trap_exit_type.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/ntos/include/internal/i386/trap_x.h
        BLOCKS "typedef struct _KI_TRAP_EXIT" "} KI_TRAP_EXIT;")
    host_extract(${CMAKE_CURRENT_BINARY_DIR}/i386_trap_exit_code.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/ntos/ke/i386/traphdlr.c
        FUNCTIONS KiIsBiosCallReturn? KiClearFaultingSelectors KiRecoverTrapExit KiReturnToLdtStack?)
    add_executable(ke_i386_trap_exit t_i386_trap_exit.c ${CMAKE_CURRENT_BINARY_DIR}/i386_trap_exit_frame.h
        ${CMAKE_CURRENT_BINARY_DIR}/i386_trap_exit_type.h ${CMAKE_CURRENT_BINARY_DIR}/i386_trap_exit_code.h)
    target_compile_options(ke_i386_trap_exit PRIVATE -std=gnu11 -g -O1 -Wall -Wno-unused-function
                           -Wno-pointer-to-int-cast -Wno-int-to-pointer-cast)
    target_include_directories(ke_i386_trap_exit PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
    add_test(NAME ke.i386_trap_exit COMMAND ke_i386_trap_exit)

    include(CheckCSourceRuns)
    set(CMAKE_REQUIRED_FLAGS "-m32 -static -nostdlib -fno-pie")
    set(CMAKE_REQUIRED_LINK_OPTIONS -no-pie)
    check_c_source_runs("void _start(void) { for (;;) __asm__(\"int \$0x80\" : : \"a\"(1), \"b\"(0)); }" HOST_RUNS_BARE_M32)
    unset(CMAKE_REQUIRED_FLAGS)
    unset(CMAKE_REQUIRED_LINK_OPTIONS)
    if(HOST_RUNS_BARE_M32)
        enable_language(ASM)
        set(_macros ${LIBERNT_HOST_SOURCE_ROOT}/ntos/include/internal/i386/asmmacro.S)
        set(_trap ${LIBERNT_HOST_SOURCE_ROOT}/ntos/ke/i386/trap.s)
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${_macros} ${_trap})
        file(READ ${_macros} _text)
        string(FIND "${_text}" "#define KI_RESTORE_EAX " _start)
        string(SUBSTRING "${_text}" ${_start} -1 _exit_macro)
        file(READ ${_trap} _text)
        string(REGEX MATCH "KiTrapExitStub KiSystemCallTrapReturn,[^\n]*\n" _exit_stub "${_text}")
        string(FIND "${_text}" "PUBLIC _KiSystemCallTrampoline@12" _start)
        string(SUBSTRING "${_text}" ${_start} -1 _trampoline)
        string(REGEX REPLACE "\nEND[ \t\r\n]*$" "\n" _trampoline "${_trampoline}")
        foreach(_part _exit_macro _trampoline)
            string(REPLACE "@\\Name\\()@4" "_\\Name" ${_part} "${${_part}}")
            string(REGEX REPLACE "@[0-9]+" "" ${_part} "${${_part}}")
        endforeach()
        configure_file(i386_system_call_host.S.in i386_system_call_host.S @ONLY)
        host_extract(${CMAKE_CURRENT_BINARY_DIR}/i386_system_call_code.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/ntos/ke/i386/traphdlr.c
            BLOCKS "extern CHAR KiSystemCallCopyArguments" "extern CHAR KiSystemCallCopyFault"
            FUNCTIONS KiRecoverSystemCallCopy KiSystemServiceDispatch KiSystemServiceHandler KiGuiConversionFailure)
        host_extract(${CMAKE_CURRENT_BINARY_DIR}/i386_system_call_link.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/ntos/include/internal/i386/ke.h
            BLOCKS "typedef struct _KI_SERVICE_EXCEPTION_STATE" "} KI_SERVICE_EXCEPTION_STATE"
            FUNCTIONS KiGetLinkedTrapFrame KiLinkTrapFrame KiLeaveServiceException)
        host_extract(${CMAKE_CURRENT_BINARY_DIR}/i386_system_call_context.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/ntos/ke/i386/exp.c
            FUNCTIONS KiUpdateDr7 KiRecordDr7 KiEspFromTrapFrame KiEspToTrapFrame KiSsFromTrapFrame KiSsToTrapFrame
                      KeContextToTrapFrame KeTrapFrameToContext)
        host_extract(${CMAKE_CURRENT_BINARY_DIR}/i386_system_call_context_type.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/xdk/x86/ke.h
            BLOCKS "typedef struct _FLOATING_SAVE_AREA" "} FLOATING_SAVE_AREA" "typedef struct _CONTEXT {" "} CONTEXT")
        host_extract(${CMAKE_CURRENT_BINARY_DIR}/i386_system_call_fx_type.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/ndk/i386/ketypes.h
            BLOCKS "typedef struct _FNSAVE_FORMAT" "} FX_SAVE_AREA")
        add_executable(ke_i386_system_call t_i386_system_call.c ${CMAKE_CURRENT_BINARY_DIR}/i386_system_call_host.S
            ${CMAKE_CURRENT_BINARY_DIR}/i386_system_call_code.h ${CMAKE_CURRENT_BINARY_DIR}/i386_trap_exit_frame.h
            ${CMAKE_CURRENT_BINARY_DIR}/i386_system_call_link.h ${CMAKE_CURRENT_BINARY_DIR}/i386_system_call_context.h
            ${CMAKE_CURRENT_BINARY_DIR}/i386_system_call_context_type.h ${CMAKE_CURRENT_BINARY_DIR}/i386_system_call_fx_type.h)
        target_compile_definitions(ke_i386_system_call PRIVATE $<$<COMPILE_LANGUAGE:ASM>:_M_IX86>)
        target_compile_options(ke_i386_system_call PRIVATE -m32 -g -fno-pie $<$<COMPILE_LANGUAGE:C>:-std=gnu11>
            $<$<COMPILE_LANGUAGE:C>:-O1> $<$<COMPILE_LANGUAGE:C>:-Wall> $<$<COMPILE_LANGUAGE:C>:-Wno-unused-function>
            $<$<COMPILE_LANGUAGE:C>:-ffreestanding> $<$<COMPILE_LANGUAGE:C>:-fno-stack-protector> $<$<COMPILE_LANGUAGE:C>:-mgeneral-regs-only>)
        target_link_options(ke_i386_system_call PRIVATE -m32 -static -nostdlib -no-pie)
        target_include_directories(ke_i386_system_call PRIVATE ${CMAKE_CURRENT_BINARY_DIR} ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/asm)
        add_test(NAME ke.i386_system_call COMMAND ke_i386_system_call)
    endif()
endif()


host_c_test(NAME ke.stack_expansion_wait SOURCE t_stack_expansion_wait.c COMPONENT ntoskrnl TIMEOUT 60)

host_c_test(NAME ex.user_locale SOURCE t_ex_user_locale.c COMPONENT ntoskrnl)
