#include "hotkeyedit.h"

#include <QEvent>
#include <QKeyEvent>
#include <QStringList>

#include <algorithm>

HotkeyEdit::HotkeyEdit(QWidget* parent)
    : QPushButton(parent)
    , keyboard_(KeyboardState::create())
    , timer_(this)
{
    setToolTip(tr("Clique e pressione a nova combinação (Esc cancela)"));
    timer_.setInterval(15);
    connect(&timer_, &QTimer::timeout, this, &HotkeyEdit::poll);
    connect(this, &QPushButton::clicked, this, [this] {
        if (recording_)
            stopRecording();
        else
            startRecording();
    });
    updateText();
}

void HotkeyEdit::setCombo(const HotkeyCombo& combo)
{
    combo_ = combo;
    updateText();
}

bool HotkeyEdit::event(QEvent* event)
{
    if (recording_) {
        // Impede que as teclas acionem o botão, mudem o foco etc.
        switch (event->type()) {
        case QEvent::KeyPress:
            if (static_cast<QKeyEvent*>(event)->key() == Qt::Key_Escape)
                stopRecording();
            [[fallthrough]];
        case QEvent::KeyRelease:
        case QEvent::ShortcutOverride:
            event->accept();
            return true;
        default:
            break;
        }
    }
    return QPushButton::event(event);
}

void HotkeyEdit::focusOutEvent(QFocusEvent* event)
{
    stopRecording();
    QPushButton::focusOutEvent(event);
}

void HotkeyEdit::hideEvent(QHideEvent* event)
{
    stopRecording();
    QPushButton::hideEvent(event);
}

void HotkeyEdit::startRecording()
{
    setFocus();
    recording_ = true;
    waitForRelease_ = true; // o botão pode ter sido acionado pelo teclado
    recorded_.clear();
    timer_.start();
    updateText();
    emit recordingChanged(true);
}

void HotkeyEdit::stopRecording()
{
    if (!recording_)
        return;
    recording_ = false;
    timer_.stop();
    updateText();
    emit recordingChanged(false);
}

void HotkeyEdit::poll()
{
    keyboard_->refresh();
    const HotkeyCombo pressed = keyboard_->pressedKeys();
    if (waitForRelease_) {
        waitForRelease_ = !pressed.isEmpty();
        return;
    }

    const bool released =
        std::any_of(recorded_.begin(), recorded_.end(),
                    [&](quint32 key) { return !pressed.contains(key); });
    if (released) {
        const HotkeyCombo result = recorded_;
        stopRecording();
        emit comboRecorded(result);
        return;
    }
    if (pressed != recorded_) {
        recorded_ = pressed;
        updateText();
    }
}

void HotkeyEdit::updateText()
{
    if (!recording_)
        setText(combo_.isEmpty() ? tr("Não definido") : describe(combo_));
    else
        setText(recorded_.isEmpty() ? tr("Pressione as teclas…") : describe(recorded_));
}

QString HotkeyEdit::describe(const HotkeyCombo& combo) const
{
    // Modificadores primeiro, como é convencional: "Ctrl + Shift + F9".
    const QStringList modifiers = {QStringLiteral("Ctrl"), QStringLiteral("Shift"),
                                   QStringLiteral("Alt"), QStringLiteral("Win"),
                                   QStringLiteral("Super")};
    QStringList names;
    for (const quint32 key : combo)
        names.append(keyboard_->keyName(key));
    const auto rank = [&](const QString& name) {
        const qsizetype index = modifiers.indexOf(name);
        return index < 0 ? modifiers.size() : index;
    };
    std::stable_sort(names.begin(), names.end(), [&](const QString& a, const QString& b) {
        return rank(a) < rank(b);
    });
    QString text = names.join(QStringLiteral(" + "));
    // "&" indicaria uma tecla mnemônica no texto do botão.
    return text.replace(QLatin1Char('&'), QStringLiteral("&&"));
}
