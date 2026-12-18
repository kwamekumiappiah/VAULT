#include "ui/caps_lock.h"

#include <QtGlobal>  // defines Q_OS_WIN

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace vault::ui {

bool capsLockOn() {
#ifdef Q_OS_WIN
    return (GetKeyState(VK_CAPITAL) & 0x0001) != 0;  // the low bit is the key's on/off state
#else
    return false;
#endif
}

}  // namespace vault::ui
