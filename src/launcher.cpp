#include "launcher.hpp"
#include <shellapi.h>
#include <utility>

std::wstring systemExe(const wchar_t* name) {
    wchar_t dir[MAX_PATH]{};
    GetSystemDirectoryW(dir,MAX_PATH);
    return L"\"" + std::wstring(dir) + L"\\" + name + L"\"";
}
std::wstring defaultCmd() {
    return systemExe(L"cmd.exe")+LR"( /D /K start "" /B /WAIT "%MY_CMD_EXE%" --init-cmd)";
}
std::wstring powerShell(bool modern,std::wstring exe,bool noProfile) {
    // FileSystem provider locations in PowerShell do not normally update the Win32 working directory.
    if (exe.empty()) exe=modern?L"pwsh.exe":systemExe(L"WindowsPowerShell\\v1.0\\powershell.exe");
    if (noProfile) exe+=L" -NoProfile";
    return exe+LR"ps( -NoLogo -NoExit -Command "$global:MyCmdPrompt = $function:prompt; function global:prompt { if ($PWD.Provider.Name -eq 'FileSystem') { [Environment]::CurrentDirectory = $PWD.ProviderPath }; & $global:MyCmdPrompt }")ps";
}
static std::wstring interactiveShell(const std::wstring& command) {
    int count=0;
    auto args=CommandLineToArgvW(command.c_str(),&count);
    if (!args) return command;
    struct Args { LPWSTR* data; ~Args() { LocalFree(data); } } cleanup{args};
    if (!count) return command;
    std::filesystem::path path(args[0]);
    auto kind=shellKind(path.stem().wstring());
    if ((kind!=ShellKind::powershell && kind!=ShellKind::pwsh) ||
        (path.has_extension() && _wcsicmp(path.extension().c_str(),L".exe"))) return command;
    bool clean=false;
    for (int i=1;i<count;++i) {
        if (!_wcsicmp(args[i],L"-NoProfile")) clean=true;
        else if (_wcsicmp(args[i],L"-NoLogo") && _wcsicmp(args[i],L"-NoExit")) return command;
    }
    // Only interactive switches are eligible. Never rewrite scripts or -Command.
    return powerShell(kind==ShellKind::pwsh,path.has_parent_path()?L"\""+path.wstring()+L"\"":L"",clean);
}

Tree PaneLauncher::create(std::wstring command,std::filesystem::path start) const {
    if (start.empty()) start=std::filesystem::current_path();
    if (command.empty()) command=settings.shell;
    if (command.empty()) command=defaultCmd();
    command=interactiveShell(command);
    auto pane=std::make_unique<Pane>(owner,++counter,command,width,height,settings.history,start);
    return std::make_unique<Node>(std::move(pane));
}
Tree PaneLauncher::rebuild(const std::vector<SavedNode>& nodes,size_t& i,Pane*& selected,bool& fallback) const {
    const auto& item=nodes.at(i++);
    if (item.split) {
        auto first=rebuild(nodes,i,selected,fallback);
        auto second=rebuild(nodes,i,selected,fallback);
        auto root=std::make_unique<Node>(std::move(first),std::move(second),item.split==2);
        root->ratio=item.ratio;
        return root;
    }
    auto directory=item.directory;
    std::error_code ec;
    if (directory.native().find(L'\0')!=std::wstring::npos || !directory.is_absolute() || !std::filesystem::is_directory(directory,ec)) {
        directory=std::filesystem::current_path();
        fallback=true;
    }
    std::wstring command=defaultCmd();
    if (item.shell==ShellKind::powershell) command=powerShell(false);
    else if (item.shell==ShellKind::pwsh) command=powerShell(true);
    else if (item.shell==ShellKind::wsl) command=systemExe(L"wsl.exe");
    else if (item.shell==ShellKind::remote || item.shell==ShellKind::fallback) fallback=true;
    Tree tree;
    try { tree=create(command,directory); }
    catch (const std::exception&) {
        fallback=true;
        try { tree=create(defaultCmd(),directory); }
        catch (const std::exception&) { tree=create(defaultCmd()); }
    }
    if (tree->pane->directory!=item.directory && item.directory.is_absolute() &&
        item.directory.native().find(L'\0')==std::wstring::npos)
        tree->pane->pendingDirectory=item.directory;
    if (item.focused || !selected) selected=tree->pane.get();
    return tree;
}
Tab PaneLauncher::restore(const SavedTab& saved,bool& fallback) const {
    size_t pos=0;
    Pane* selected=nullptr;
    auto tree=rebuild(saved.nodes,pos,selected,fallback);
    return {std::move(tree),selected,saved.options};
}
