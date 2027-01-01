#pragma once

// Native menu command identifiers shared by the window and desktop tests.
enum Action : unsigned {
    NewTab=1, Cmd, PowerShell, Pwsh, Wsl, Right, Below, NextPane, ClosePane, CloseTab, Copy, Paste,
    SelectScreen, Ssh, Sftp, SearchBuffer, FindPrevious, FindNext, ToggleCase, DismissSearch,
    ClearHistory, OpenSettings, ReloadSettings, ToggleFullscreen, ShowMenu, ShowThemes, CopyPicture, PasteImage, CopyLine, PasteLine,
    SaveAll, RestoreAll, RegisterShell, UnregisterShell, Browse, PickPreview, BrowseHere, RetryDirectory, ReopenTab, SaveWorkspace, OpenWorkspace, Preferences, CommandPalette,
    CopyHistory, SaveHistory, RenameTab, PinTab, DuplicateTab, SwitchPane, ZoomPane, CopyDirectory, TabHere,
    RecentTabs, LaunchMenu, FavoriteFolders, WorkspaceList,
    MoveTabLeft, MoveTabRight, PreviousTab, CloseOthers, CloseToLeft, CloseToRight, ResetDividers,
    ScrollTop, ScrollBottom, TerminalMenu, ResetBrowserLayout, NextInGroup, ProfileBase=2000
};
