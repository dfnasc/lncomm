#include "globalhotkeys.h"

#include <algorithm>

namespace {
constexpr int kPollIntervalMs = 15;
}

GlobalHotkeys::GlobalHotkeys(QObject* parent)
    : QObject(parent)
    , keyboard_(KeyboardState::create())
    , timer_(this)
{
    timer_.setTimerType(Qt::PreciseTimer);
    timer_.setInterval(kPollIntervalMs);
    connect(&timer_, &QTimer::timeout, this, &GlobalHotkeys::poll);
}

void GlobalHotkeys::start()
{
    timer_.start();
}

void GlobalHotkeys::stop()
{
    timer_.stop();
    update(false, false);
}

void GlobalHotkeys::setCombos(const HotkeyCombo& pushToTalk, const HotkeyCombo& nextChannel)
{
    update(false, false);
    pushToTalk_ = pushToTalk;
    nextChannel_ = nextChannel;
    // As teclas recém-gravadas podem ainda estar pressionadas.
    waitForRelease_ = true;
}

void GlobalHotkeys::setEnabled(bool enabled)
{
    enabled_ = enabled;
    if (enabled)
        waitForRelease_ = true;
    else
        update(false, false);
}

void GlobalHotkeys::poll()
{
    if (!enabled_)
        return;

    keyboard_->refresh();
    const bool pushToTalk = isComboDown(pushToTalk_);
    const bool nextChannel = isComboDown(nextChannel_);
    if (waitForRelease_) {
        waitForRelease_ = pushToTalk || nextChannel;
        return;
    }
    update(pushToTalk, nextChannel);
}

void GlobalHotkeys::update(bool pushToTalk, bool nextChannel)
{
    if (pushToTalk != pushToTalkDown_) {
        pushToTalkDown_ = pushToTalk;
        emit pushToTalkChanged(pushToTalk);
    }
    if (nextChannel != nextChannelDown_) {
        nextChannelDown_ = nextChannel;
        if (nextChannel)
            emit nextChannelPressed();
    }
}

bool GlobalHotkeys::isComboDown(const HotkeyCombo& combo) const
{
    return !combo.isEmpty() && std::all_of(combo.begin(), combo.end(), [this](quint32 key) {
        return keyboard_->isDown(key);
    });
}
