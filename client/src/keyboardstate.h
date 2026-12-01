#pragma once

#include <QList>
#include <QString>

#include <memory>

// Combinação de teclas: códigos nativos (virtual keys no Windows, keycodes no
// X11), normalizados e em ordem crescente.
using HotkeyCombo = QList<quint32>;

// Uma combinação vazia indica um atalho não definido.
struct HotkeySet {
    HotkeyCombo pushToTalk;
    HotkeyCombo previousChannel;
    HotkeyCombo nextChannel;
};

// Lê o estado físico do teclado, mesmo quando outro programa tem o foco.
//
// O estado é consultado periodicamente, sem interceptar o que é digitado: só
// as teclas configuradas são verificadas. Além de mais simples que um hook,
// isso evita que a transmissão fique presa se o evento de soltar a tecla se
// perder (por exemplo, ao bloquear a tela).
//
// Teclas modificadoras esquerda e direita são tratadas como a mesma tecla.
class KeyboardState
{
public:
    static std::unique_ptr<KeyboardState> create();
    virtual ~KeyboardState() = default;

    virtual bool isAvailable() const = 0;
    virtual void refresh() = 0; // chamar antes de isDown()/pressedKeys()
    virtual bool isDown(quint32 key) const = 0;
    virtual HotkeyCombo pressedKeys() const = 0;
    virtual QString keyName(quint32 key) const = 0;

    virtual HotkeySet defaultHotkeys() const = 0;
};
