# PuTTY assumes it owns CMAKE_SOURCE_DIR, so give it an isolated C project.
include(ExternalProject)
set(putty_source "${CMAKE_BINARY_DIR}/putty-source")
set(putty_build "${CMAKE_BINARY_DIR}/putty-build")
ExternalProject_Add(putty_tools
    URL https://the.earth.li/~sgtatham/putty/0.85/putty-0.85.tar.gz
    URL_HASH SHA256=13fd4db2936d03b73812a7bcc2a658e4dd29cc776a56c3670a7fc6f1a0ee8af8
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SOURCE_DIR "${putty_source}"
    BINARY_DIR "${putty_build}"
    PATCH_COMMAND "${CMAKE_COMMAND}" "-Dsource=<SOURCE_DIR>" -P "${CMAKE_CURRENT_LIST_DIR}/PlinkConsole.cmake"
    CMAKE_ARGS -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded -DCMAKE_POLICY_DEFAULT_CMP0091=NEW
    BUILD_COMMAND "${CMAKE_COMMAND}" --build <BINARY_DIR> --config $<CONFIG>
                  --target plink psftp pscp --parallel 4
    INSTALL_COMMAND ""
    EXCLUDE_FROM_ALL TRUE)
add_dependencies(my_cmd putty_tools)
foreach(tool plink psftp pscp)
    install(PROGRAMS "${putty_build}/$<CONFIG>/${tool}.exe" DESTINATION tools)
endforeach()
install(FILES "${putty_source}/LICENCE" DESTINATION . RENAME LICENSE-PuTTY.txt)
