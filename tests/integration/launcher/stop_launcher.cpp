// Test helper: sets the launcher's stop event (Local\MithnahLauncher.Stop), as the installer does. Exit 0 if the event existed.
#include <windows.h>

int main() {
    HANDLE h = OpenEventW(EVENT_MODIFY_STATE, FALSE, L"Local\\MithnahLauncher.Stop");
    if (!h) return 1;
    SetEvent(h);
    CloseHandle(h);
    return 0;
}
