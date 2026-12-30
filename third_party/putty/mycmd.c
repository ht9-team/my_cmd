/* Adapter for the three upstream PuTTY console clients. Each invocation
 * runs in a fresh process with its own event loop, callbacks and settings. */
#include "putty.h"
#include "ssh.h"
#include "psftp.h"
#include "ssh/sftp.h"
#include "mycmd.h"

int mycmd_plink(void);
int mycmd_file_transfer(void);

const bool share_can_be_downstream = true;
bool share_can_be_upstream;
unsigned cmdline_tooltype;
wchar_t *mycmd_tool_command;
static enum MyCmdTool selected;
static const char *tool_name;

void cmdline_error(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    console_print_error_msg_fmt_v(tool_name, fmt, ap);
    va_end(ap);
    exit(1);
}

/* Both file clients supply the same API to PuTTY's SFTP engine. The build
 * prefixes their private implementations so that only one engine is linked. */
#define TRANSFER_API(prefix) \
    int prefix##_psftp_main(CmdlineArgList *); \
    bool prefix##_sftp_recvdata(char *, size_t); \
    bool prefix##_sftp_senddata(const char *, size_t); \
    size_t prefix##_sftp_sendbuffer(void); \
    void prefix##_list_directory_from_sftp_warn_unsorted(void); \
    void prefix##_list_directory_from_sftp_print(struct fxp_name *)
TRANSFER_API(pscp);
TRANSFER_API(psftp);

#define CLIENT(fn) (selected == MYCMD_PSCP ? pscp_##fn : psftp_##fn)

int psftp_main(CmdlineArgList *args) { return CLIENT(psftp_main)(args); }
bool sftp_recvdata(char *buf, size_t len) { return CLIENT(sftp_recvdata)(buf, len); }
bool sftp_senddata(const char *buf, size_t len) { return CLIENT(sftp_senddata)(buf, len); }
size_t sftp_sendbuffer(void) { return CLIENT(sftp_sendbuffer)(); }
void list_directory_from_sftp_warn_unsorted(void)
{
    CLIENT(list_directory_from_sftp_warn_unsorted)();
}
void list_directory_from_sftp_print(struct fxp_name *name)
{
    CLIENT(list_directory_from_sftp_print)(name);
}

void mycmd_configure(enum MyCmdTool tool)
{
    selected = tool;

    share_can_be_upstream = (tool == MYCMD_PLINK);
    if (tool == MYCMD_PLINK) {
        tool_name = "plink";
        cmdline_tooltype = TOOLTYPE_HOST_ARG | TOOLTYPE_HOST_ARG_CAN_BE_SESSION |
            TOOLTYPE_HOST_ARG_PROTOCOL_PREFIX | TOOLTYPE_HOST_ARG_FROM_LAUNCHABLE_LOAD;
        return;
    }

    tool_name = (tool == MYCMD_PSCP ? "pscp" : "psftp");
    cmdline_tooltype = TOOLTYPE_FILETRANSFER;
    mycmd_select_file_backends();
    settings_set_default_protocol(PROT_SSH);
    settings_set_default_port(22);
}

#ifdef _WIN32
int mycmd_putty(enum MyCmdTool tool, wchar_t *command)
{
    mycmd_tool_command = command;
    mycmd_configure(tool);
    return tool == MYCMD_PLINK ? mycmd_plink() : mycmd_file_transfer();
}
#endif
