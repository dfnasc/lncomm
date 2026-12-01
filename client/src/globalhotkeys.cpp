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
    update(false, false, false);
}

void GlobalHotkeys::setHotkeys(const HotkeySet& hotkeys)
{
    update(false, false, false);
    hotkeys_ = hotkeys;
    // As teclas recém-gravadas podem ainda estar pressionadas.
    waitForRelease_ = true;
}

void GlobalHotkeys::setEnabled(bool enabled)
{
    enabled_ = enabled;
    if (enabled)
        waitForRelease_ = true;
    else
        update(false, false, false);
}

void GlobalHotkeys::poll()
{
    if (!enabled_)
        return;

    keyboard_->refresh();
    const bool pushToTalk = isComboDown(hotkeys_.pushToTalk);
    const bool previousChannel = isComboDown(hotkeys_.previousChannel);
    const bool nextChannel = isComboDown(hotkeys_.nextChannel);
    if (waitForRelease_) {
        waitForRelease_ = pushToTalk || previousChannel || nextChannel;
        return;
    }
    update(pushToTalk, previousChannel, nextChannel);
}

void GlobalHotkeys::update(bool pushToTalk, bool previousChannel, bool nextChannel)
{
    if (pushToTalk != pushToTalkDown_) {
        pushToTalkDown_ = pushToTalk;
        emit pushToTalkChanged(pushToTalk);
    }
    if (previousChannel != previousChannelDown_) {
        previousChannelDown_ = previousChannel;
        if (previousChannel)
            emit channelStepPressed(-1);
    }
    if (nextChannel != nextChannelDown_) {
        nextChannelDown_ = nextChannel;
        if (nextChannel)
            emit channelStepPressed(1);
    }
}

bool GlobalHotkeys::isComboDown(const HotkeyCombo& combo) const
{
    return !combo.isEmpty() && std::all_of(combo.begin(), combo.end(), [this](quint32 key) {
        return keyboard_->isDown(key);
    });
}
