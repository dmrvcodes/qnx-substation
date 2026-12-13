add_executable(mmsd mmsd.c model/static_model.c)
target_include_directories(mmsd PRIVATE model ../protd)
set_source_files_properties(model/static_model.c PROPERTIES COMPILE_OPTIONS "-w")
target_link_libraries(mmsd PRIVATE iec61850_stack relay_warnings Threads::Threads)

add_executable(mmsd_client client.c model/static_model.c)
target_include_directories(mmsd_client PRIVATE model)
target_link_libraries(mmsd_client PRIVATE iec61850_stack relay_warnings Threads::Threads)
