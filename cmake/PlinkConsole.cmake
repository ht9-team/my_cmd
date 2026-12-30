# Apply only the Windows terminal frontend adaptation to the hash-pinned source.
set(file "${source}/windows/plink.c")
file(READ "${file}" code)
if(code MATCHES "mycmd_console_size")
    return()
endif()
function(insert_before marker addition)
    string(FIND "${code}" "${marker}" pos)
    if(pos EQUAL -1)
        message(FATAL_ERROR "PuTTY integration point changed: ${marker}")
    endif()
    string(REPLACE "${marker}" "${addition}${marker}" code "${code}")
    set(code "${code}" PARENT_SCOPE)
endfunction()
insert_before("static void plink_echoedit_update" [=[
/* My Cmd: use the real console dimensions for the SSH PTY and its resize
 * notifications. All backend calls stay on PuTTY's event-loop thread. */
static bool mycmd_console;
static int mycmd_cols, mycmd_rows;
static void mycmd_console_size(void *ctx, unsigned long now)
{
    CONSOLE_SCREEN_BUFFER_INFO info;
    if (GetConsoleScreenBufferInfo(outhandle, &info)) {
        int width = info.srWindow.Right - info.srWindow.Left + 1;
        int height = info.srWindow.Bottom - info.srWindow.Top + 1;
        if (width != mycmd_cols || height != mycmd_rows) {
            mycmd_cols = width;
            mycmd_rows = height;
            if (backend)
                backend_size(backend, width, height);
            else {
                conf_set_int(conf, CONF_width, width);
                conf_set_int(conf, CONF_height, height);
            }
        }
    }
    if (backend && backend_connected(backend))
        schedule_timer(TICKSPERSEC/5, mycmd_console_size, NULL);
}
static void mycmd_input_mode(void)
{
    /* ENABLE_VIRTUAL_TERMINAL_INPUT, without local line editing or Ctrl+C handling. */
    SetConsoleMode(inhandle, 0x0200);
}

]=])
insert_before("    SetConsoleMode(inhandle, mode);" [=[
    if (mycmd_console && !echo && !edit && backend && backend_sendok(backend)) {
        mycmd_input_mode();
        return;
    }
]=])
insert_before("        stdin_handle = handle_input_new" [=[
        if (mycmd_console) {
            mycmd_input_mode();
            mycmd_console_size(NULL, 0);
        }
]=])
insert_before("        error = backend_init(vt, plink_seat" [=[
        DWORD output_mode;
        if (getenv("MY_CMD_SESSION") && !conf_get_bool(conf, CONF_nopty) &&
            conf_get_int(conf, CONF_protocol) == PROT_SSH &&
            GetConsoleMode(outhandle, &output_mode) && GetConsoleMode(inhandle, &orig_console_mode)) {
            mycmd_console = true;
            SetConsoleCP(CP_UTF8);
            SetConsoleOutputCP(CP_UTF8);
            SetConsoleMode(outhandle, output_mode | 0x0004); /* ENABLE_VIRTUAL_TERMINAL_PROCESSING */
            mycmd_console_size(NULL, 0);
        }
]=])
file(WRITE "${file}" "${code}")
