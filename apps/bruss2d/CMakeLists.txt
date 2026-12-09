# 2D Brusselator reaction-diffusion driver built against the in-tree ARKODE.
add_executable(bruss2d bruss2d.c)
target_link_libraries(bruss2d PRIVATE sundials_arkode sundials_nvecserial
                      sundials_sunmatrixband sundials_sunlinsolband m)
