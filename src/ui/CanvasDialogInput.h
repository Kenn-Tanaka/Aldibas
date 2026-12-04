#pragma once
#include <windows.h>
#include <commctrl.h>

namespace aldibas {
// A non-activating input surface for a canvas whose parent is disabled by a dialog.
class CanvasDialogInput {
public:
    CanvasDialogInput()=default;
    ~CanvasDialogInput();
    CanvasDialogInput(const CanvasDialogInput&)=delete;
    CanvasDialogInput& operator=(const CanvasDialogInput&)=delete;
    bool open(HWND dialog,HWND canvas,SUBCLASSPROC procedure,DWORD_PTR data);
    void close();
    void sync();
    void suppress(bool suppressed);
    bool unavailable() const { return unavailable_; }
private:
    HWND dialog_{},canvas_{},window_{};
    SUBCLASSPROC procedure_{};
    RECT client_{},dialogRect_{};
    bool geometryValid_{},suppressed_{},unavailable_{};
};
}
