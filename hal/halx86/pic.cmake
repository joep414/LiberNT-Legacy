
# The 8259 interrupt controllers with the 8254 timer. CONFIG_SMP keeps the
# locks and the IRQLs the same as in the rest of the HAL; a machine that runs
# on this layer always reports a single processor.

list(APPEND HAL_PIC_ASM_SOURCE
    generic/systimer.S
    generic/trap.S
    pic/pic.S)

list(APPEND HAL_PIC_SOURCE
    generic/clock.c
    generic/profil.c
    generic/timer.c
    pic/halinit.c
    pic/irql.c
    pic/pic.c)

add_asm_files(lib_hal_pic_asm ${HAL_PIC_ASM_SOURCE})
add_library(lib_hal_pic OBJECT ${HAL_PIC_SOURCE} ${lib_hal_pic_asm})
add_dependencies(lib_hal_pic asm bugcodes xdk)
target_compile_definitions(lib_hal_pic PRIVATE CONFIG_SMP HALP_PIC_LAYER)
