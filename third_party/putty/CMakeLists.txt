cmake_minimum_required(VERSION 3.24)
# Client subset of PuTTY 0.85. Keep its platform checks and assertion
# flags scoped to C targets. The application owns the Win32 resource and entry.
project(putty LANGUAGES C)
set(CMAKE_C_STANDARD 99)
if(UNIX)
  set(PUTTY_GTK_VERSION NONE CACHE STRING "")
  set(PUTTY_GSSAPI OFF CACHE STRING "")
endif()
include(cmake/setup.cmake)
add_compile_definitions(HAVE_CMAKE_H)

include_directories(terminal)

add_library(utils STATIC
  ${GENERATED_COMMIT_C})
add_dependencies(utils cmake_commit_c)
add_subdirectory(utils)
add_subdirectory(stubs)

add_library(logging OBJECT
  logging.c utils/logeventf.c)

add_library(eventloop STATIC
  callback.c timing.c)

add_library(console STATIC
  clicons.c console.c)

add_library(settings STATIC
  cmdline.c settings.c)

add_library(crypto STATIC
  proxy/cproxy.c proxy/sshproxy.c)
add_subdirectory(crypto)

add_library(network STATIC
  errsock.c x11disp.c
  $<TARGET_OBJECTS:logging>
  proxy/proxy.c
  proxy/http.c
  proxy/socks4.c
  proxy/socks5.c
  proxy/telnet.c
  proxy/newmain.c
  proxy/local.c
  proxy/interactor.c)

add_library(noterminal STATIC
  stubs/no-term.c ldisc.c)

add_library(all-backends OBJECT
  pinger.c)

add_library(sftpclient STATIC
  psftpcommon.c)
add_subdirectory(ssh)

add_library(otherbackends STATIC
  $<TARGET_OBJECTS:all-backends>
  $<TARGET_OBJECTS:logging>)
add_subdirectory(otherbackends)

add_subdirectory(${platform})
configure_file(cmake/cmake.h.in ${GENERATED_SOURCES_DIR}/cmake.h)

# Plink and the transfer front ends run in separate invocations of the same
# executable. Give each transfer front end private names for its callbacks.
foreach(client pscp psftp)
  foreach(symbol psftp_main sftp_recvdata sftp_senddata sftp_sendbuffer
                 list_directory_from_sftp_warn_unsorted list_directory_from_sftp_print)
    set_property(SOURCE ${client}.c APPEND PROPERTY COMPILE_DEFINITIONS
                 "${symbol}=${client}_${symbol}")
  endforeach()
endforeach()

set(clients mycmd.c ${platform}/plink.c pscp.c psftp.c stubs/no-lineedit.c)
set(client_libs sftpclient eventloop noterminal console sshclient otherbackends
                settings network crypto utils)
if(WIN32)
  add_library(putty_cli STATIC ${clients} windows/no-jump-list.c)
  target_link_libraries(putty_cli PRIVATE ${client_libs} ${platform_libraries})
else()
  add_subdirectory(charset)
  file(READ LICENCE putty_license)
  string(REPLACE "\n" "\\n" putty_license "${putty_license}")
  string(REPLACE [=["]=] [=[\"]=] putty_license "${putty_license}")
  configure_file(unix/cli.c.in cli.c @ONLY)
  add_executable(putty_cli ${clients} ${CMAKE_CURRENT_BINARY_DIR}/cli.c unix/unicode.c unix/no-gtk.c)
  set_target_properties(putty_cli PROPERTIES OUTPUT_NAME my_cmd)
  target_link_options(putty_cli PRIVATE -static -s)
  target_link_libraries(putty_cli PRIVATE -Wl,--start-group ${client_libs} charset -Wl,--end-group)
endif()
be_list(putty_cli MyCmd SSH SERIAL OTHERBACKENDS)
