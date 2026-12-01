#include "keyboardstate.h"

#include <windows.h>

namespace {

bool isExtendedKey(UINT key)
{
    switch (key) {
    case VK_PRIOR:
    case VK_NEXT:
    case VK_END:
    case VK_HOME:
    case VK_LEFT:
    case VK_UP:
    case VK_RIGHT:
    case VK_DOWN:
    case VK_INSERT:
    case VK_DELETE:
    case VK_DIVIDE:
    case VK_NUMLOCK:
    case VK_SNAPSHOT:
    case VK_APPS:
        return true;
    default:
        return false;
    }
}

class WindowsKeyboardState final : public KeyboardState
{
public:
    bool isAvailable() const override { return true; }
    void refresh() override {} // GetAsyncKeyState já lê o estado atual

    bool isDown(quint32 key) const override
    {
        if (key == VK_LWIN)
            return isPhysicallyDown(VK_LWIN) || isPhysicallyDown(VK_RWIN);
        return isPhysicallyDown(int(key));
    }

    HotkeyCombo pressedKeys() const override
    {
        HotkeyCombo keys;
        // Começa depois dos botões do mouse (0x01 a 0x06).
        for (quint32 key = VK_BACK; key < 0xFF; ++key) {
            // As variantes esquerda/direita já aparecem como VK_SHIFT,
            // VK_CONTROL, VK_MENU e VK_LWIN.
            const bool isVariant = (key >= VK_LSHIFT && key <= VK_RMENU) || key == VK_RWIN;
            if (!isVariant && isDown(key))
                keys.append(key);
        }
        return keys;
    }

    QString keyName(quint32 key) const override
    {
        switch (key) {
        case VK_CONTROL:
            return QStringLiteral("Ctrl");
        case VK_SHIFT:
            return QStringLiteral("Shift");
        case VK_MENU:
            return QStringLiteral("Alt");
        case VK_LWIN:
            return QStringLiteral("Win");
        case VK_PAUSE:
            return QStringLiteral("Pause");
        case VK_UP:
            return QStringLiteral("Seta para cima");
        case VK_DOWN:
            return QStringLiteral("Seta para baixo");
        default:
            break;
        }

        const UINT scanCode = MapVirtualKeyW(key, MAPVK_VK_TO_VSC);
        LONG param = LONG(scanCode << 16);
        if (isExtendedKey(key))
            param |= 1 << 24;
        wchar_t name[64];
        const int length = scanCode != 0 ? GetKeyNameTextW(param, name, 64) : 0;
        if (length > 0)
            return QString::fromWCharArray(name, length);
        return QStringLiteral("Tecla %1").arg(key);
    }

    HotkeySet defaultHotkeys() const override
    {
        return {{VK_SHIFT, VK_CONTROL, VK_F9},
                {VK_SHIFT, VK_CONTROL, VK_UP},
                {VK_SHIFT, VK_CONTROL, VK_DOWN}};
    }

private:
    static bool isPhysicallyDown(int key) { return (GetAsyncKeyState(key) & 0x8000) != 0; }
};

} // namespace

std::unique_ptr<KeyboardState> KeyboardState::create()
{
    return std::make_unique<WindowsKeyboardState>();
}
