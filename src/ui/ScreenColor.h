#pragma once
#include "io/WicImageIO.h"
#include <exception>

namespace aldibas {
inline constexpr UINT_PTR ScreenColorTimer=0x5343;
inline void redrawScreenColorWindows(HWND window) {
    const auto root=GetAncestor(window,GA_ROOTOWNER);
    EnumThreadWindows(GetWindowThreadProcessId(window,nullptr),[](HWND candidate,LPARAM owner)->BOOL {
        if(GetAncestor(candidate,GA_ROOTOWNER)==reinterpret_cast<HWND>(owner))
            RedrawWindow(candidate,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN);
        return TRUE;
    },reinterpret_cast<LPARAM>(root));
}
// Top-level moves do not necessarily repaint child previews. Keep each preview
// on its own monitor, and re-query assignments after OS changes/activation.
inline bool screenColorMessage(WicImageIO& io,HWND window,UINT message,WPARAM w) {
    // MainFrame passes WM_CREATE/NCDESTROY. Parent timers are dispatched even
    // while a modal dialog disables its owner, so one timer covers all previews.
    if(message==WM_CREATE)SetTimer(window,ScreenColorTimer,500,nullptr);
    if(message==WM_NCDESTROY)KillTimer(window,ScreenColorTimer);
    if(message==WM_TIMER && w==ScreenColorTimer) {
        try {if(io.pollScreenProfileChanges())redrawScreenColorWindows(window);}
        catch(const std::exception&) { /* Retain display and retry next tick. */ }
        return true;
    }
    const bool changed=message==WM_DISPLAYCHANGE || message==WM_SETTINGCHANGE || message==WM_SYSCOLORCHANGE ||
        (message==WM_ACTIVATE && LOWORD(w)!=WA_INACTIVE);
    if(changed) io.invalidateScreenProfiles();
    if(changed || message==WM_MOVE) RedrawWindow(window,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN);
    return false;
}
}
