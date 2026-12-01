#include "keyboardstate.h"

#include <algorithm>
#include <array>

// Os cabeçalhos do X11 definem macros que conflitam com o Qt; mantê-los por último.
#include <X11/XKBlib.h>
#include <X11/Xlib.h>
#include <X11/keysym.h>

namespace {

// Usa uma conexão própria com o servidor X, o que permite ler o teclado fora
// da thread da interface. No Wayland o compositor não expõe o teclado global;
// via XWayland só se veem teclas enquanto uma janela X11 está em foco.
class X11KeyboardState final : public KeyboardState
{
public:
    X11KeyboardState()
        : display_(XOpenDisplay(nullptr))
    {
        for (std::size_t i = 0; i < canonical_.size(); ++i)
            canonical_[i] = quint32(i);
        if (!display_)
            return;
        mergeKeys(XK_Control_L, XK_Control_R);
        mergeKeys(XK_Shift_L, XK_Shift_R);
        mergeKeys(XK_Alt_L, XK_Alt_R);
        mergeKeys(XK_Super_L, XK_Super_R);
    }

    ~X11KeyboardState() override
    {
        if (display_)
            XCloseDisplay(display_);
    }

    X11KeyboardState(const X11KeyboardState&) = delete;
    X11KeyboardState& operator=(const X11KeyboardState&) = delete;

    bool isAvailable() const override
    {
        return display_ && !qEnvironmentVariableIsSet("WAYLAND_DISPLAY");
    }

    void refresh() override
    {
        down_.fill(false);
        if (!display_)
            return;
        char keymap[32];
        XQueryKeymap(display_, keymap);
        for (std::size_t code = 8; code < down_.size(); ++code) {
            if (keymap[code / 8] & (1 << (code % 8)))
                down_[canonical_[code]] = true;
        }
    }

    bool isDown(quint32 key) const override { return key < down_.size() && down_[key]; }

    HotkeyCombo pressedKeys() const override
    {
        HotkeyCombo keys;
        for (std::size_t code = 8; code < down_.size(); ++code) {
            if (down_[code])
                keys.append(quint32(code));
        }
        return keys;
    }

    QString keyName(quint32 key) const override
    {
        if (display_ && key < down_.size()) {
            const KeySym symbol = XkbKeycodeToKeysym(display_, KeyCode(key), 0, 0);
            switch (symbol) {
            case XK_Control_L:
            case XK_Control_R:
                return QStringLiteral("Ctrl");
            case XK_Shift_L:
            case XK_Shift_R:
                return QStringLiteral("Shift");
            case XK_Alt_L:
            case XK_Alt_R:
                return QStringLiteral("Alt");
            case XK_Super_L:
            case XK_Super_R:
                return QStringLiteral("Super");
            case XK_Up:
                return QStringLiteral("Seta para cima");
            case XK_Down:
                return QStringLiteral("Seta para baixo");
            default:
                break;
            }
            const char* name = symbol != NoSymbol ? XKeysymToString(symbol) : nullptr;
            if (name) {
                const QString text = QString::fromLatin1(name);
                return text.size() == 1 ? text.toUpper() : text;
            }
        }
        return QStringLiteral("Tecla %1").arg(key);
    }

    HotkeySet defaultHotkeys() const override
    {
        return {comboWith(XK_F9), comboWith(XK_Up), comboWith(XK_Down)};
    }

private:
    void mergeKeys(KeySym left, KeySym right)
    {
        const KeyCode leftCode = XKeysymToKeycode(display_, left);
        const KeyCode rightCode = XKeysymToKeycode(display_, right);
        if (leftCode != 0 && rightCode != 0)
            canonical_[rightCode] = leftCode;
    }

    HotkeyCombo comboWith(KeySym key) const
    {
        HotkeyCombo combo;
        if (!display_)
            return combo;
        for (const KeySym symbol : {KeySym(XK_Control_L), KeySym(XK_Shift_L), key}) {
            const KeyCode code = XKeysymToKeycode(display_, symbol);
            if (code == 0)
                return {};
            combo.append(code);
        }
        std::sort(combo.begin(), combo.end());
        return combo;
    }

    Display* display_;
    std::array<quint32, 256> canonical_;
    std::array<bool, 256> down_{};
};

} // namespace

std::unique_ptr<KeyboardState> KeyboardState::create()
{
    return std::make_unique<X11KeyboardState>();
}
