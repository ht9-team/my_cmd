# Windows client subset of PuTTY 0.85. Keep its platform checks and assertion
# flags scoped to C targets. The application owns the Win32 resource and entry.
project(putty LANGUAGES C)
set(CMAKE_C_STANDARD 99)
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

add_subdirectory(windows)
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

add_library(putty_cli STATIC mycmd.c windows/plink.c pscp.c psftp.c
  stubs/no-lineedit.c windows/no-jump-list.c)
be_list(putty_cli MyCmd SSH SERIAL OTHERBACKENDS)
target_link_libraries(putty_cli PRIVATE sftpclient eventloop noterminal console
  sshclient otherbackends settings network crypto utils ${platform_libraries})
