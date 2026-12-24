#include "PluginProcessor.h"
#include "PluginEditor.h"

using namespace juce;

// Several Whiteout windows can be open at once. Footswitches drive one of them at a time:
// the one whose panel was last touched.
namespace
{
SpinLock focusLock;
Array<WhiteoutProcessor*> instances;
std::atomic<WhiteoutProcessor*> focused { nullptr };

bool hasFocus (WhiteoutProcessor* p)
{
    auto* f = focused.load();
    return f == nullptr || f == p;
}

thread_local bool fromDeviceNow = false;

void sendToFocused (const MidiMessage& m)
{
    const SpinLock::ScopedLockType l (focusLock);
    WhiteoutProcessor* target = nullptr;
    for (auto* p : instances) if (p->isLearning()) target = p;
    if (target == nullptr) target = focused.load();
    if (target == nullptr && ! instances.isEmpty()) target = instances.getLast();
    if (target != nullptr) target->handleDirectMidi (m);
}

double nowSeconds() { return Time::getMillisecondCounterHiRes() * 0.001; }
} // namespace

WhiteoutProcessor::WhiteoutProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", AudioChannelSet::stereo(), true)
                          .withOutput ("Output", AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "WhiteoutState", createParameterLayout())
{
    for (auto* p : getParameters())
        if (auto* rp = dynamic_cast<RangedAudioParameter*> (p))
            raw[rp->getParameterID()] = apvts.getRawParameterValue (rp->getParameterID());
    settings.load();
    settingsStamp = PedalSettings::file().getLastModificationTime();
    direct->setSink (&sendToFocused);
    direct->setWanted (settings.footDevice);
    footswitches.pairEnabled = { true, true, false };   // A+B next preset, C+D Keeper
    footswitches.holdSeconds[0] = 0.2;                  // A held is the dead stop, so it can't dawdle
    footswitches.onEvent = [this] (int sw, FootswitchLogic::Event e) { onFootEvent (sw, e); };
    {
        const SpinLock::ScopedLockType l (focusLock);
        instances.add (this);
    }
    focused.store (this);
    startTimerHz (100);
}

WhiteoutProcessor::~WhiteoutProcessor()
{
    stopTimer();
    const SpinLock::ScopedLockType l (focusLock);
    instances.removeAllInstancesOf (this);
    if (focused.load() == this) focused.store (instances.isEmpty() ? nullptr : instances.getLast());
}

void WhiteoutProcessor::prepareToPlay (double sampleRate, int)
{
    engine.prepare (sampleRate);
    keeper.prepare (sampleRate);
}

bool WhiteoutProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    const auto in = layouts.getMainInputChannelSet();
    if (out != AudioChannelSet::stereo() && out != AudioChannelSet::mono()) return false;
    return in == AudioChannelSet::stereo() || in == AudioChannelSet::mono();
}

wo::EngineParams WhiteoutProcessor::readParams()
{
    using namespace ParamIDs;
    wo::EngineParams p;
    p.input = idx (input);
    p.climb = f (climb);
    p.wallIn = on (wallIn);
    p.rise = f (rise); p.fall = f (fall);
    p.wall.gain = f (gain); p.wall.bassDb = f (bass); p.wall.trebleDb = f (treble); p.wall.lowGain = on (lowGain);
    p.wall.fuzz = f (fuzz); p.wall.tone = f (tone); p.wall.filterHz = f (filter); p.wall.voice = idx (voice); p.wall.tight = on (tight);
    p.mix = f (mix); p.width = f (width); p.split = f (split);
    p.levelDb = f (level) < 0.05f ? -100.0f : (f (level) - 6.0f) * 3.0f;
    p.wash.mode = idx (washMode); p.wash.decay = f (decay); p.wash.warmth = f (warmth); p.wash.depth = f (depth);
    p.wash.freeze = on (freeze); p.wash.twoOctaves = idx (octave) == 1;
    p.washOn = on (washOn); p.blend = f (blend); p.order = idx (order);
    p.keepClean = f (keepClean); p.liftDb = f (lift); p.gate = f (gate); p.outputDb = f (output);
    p.silence = on (silence); p.bypass = on (bypass);
    p.expSmooth = expSmoothNow.load();
    return p;
}

void WhiteoutProcessor::processBlock (AudioBuffer<float>& buffer, MidiBuffer& midi)
{
    ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    const int chIn = getTotalNumInputChannels(), chOut = getTotalNumOutputChannels();
    if (n == 0 || chOut == 0) return;
    for (int c = chIn; c < chOut; ++c) buffer.copyFrom (c, 0, buffer, 0, 0, n);   // mono in, stereo out

    // expression from the device, then from Ableton at its sample offsets
    {
        const auto scope = audioFifo.read (audioFifo.getNumReady());
        for (int i = 0; i < scope.blockSize1; ++i) engine.climbCc (audioMsgs[(size_t) (scope.startIndex1 + i)], 0);
        for (int i = 0; i < scope.blockSize2; ++i) engine.climbCc (audioMsgs[(size_t) (scope.startIndex2 + i)], 0);
    }
    for (const auto meta : midi) handleMidi (meta.getMessage(), false, meta.samplePosition);
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
            if (auto bpm = pos->getBpm()) hostBpm.store (*bpm);

    const auto p = readParams();
    float* L = buffer.getWritePointer (0);
    float* R = chOut > 1 ? buffer.getWritePointer (1) : L;
    keeper.pushInput (L, R, n);
    engine.process (L, R, L, R, n, p);
    keeper.pushOutput (L, R, n);
}

// =====================================================================================
// MIDI: footswitches and expression
// =====================================================================================
void WhiteoutProcessor::climbToAudio (float v)
{
    const SpinLock::ScopedLockType l (audioWriteLock);
    const auto scope = audioFifo.write (1);
    if (scope.blockSize1 > 0) audioMsgs[(size_t) scope.startIndex1] = v;
}

void WhiteoutProcessor::queue (int kind, int a, float v)
{
    if (fromDeviceNow)
    {
        const auto scope = directFifo.write (1);
        if (scope.blockSize1 > 0) directPending[(size_t) scope.startIndex1] = { kind, a, v };
        return;
    }
    const auto scope = fifo.write (1);
    if (scope.blockSize1 > 0) pending[(size_t) scope.startIndex1] = { kind, a, v };
}

void WhiteoutProcessor::handleDirectMidi (const MidiMessage& m)
{
    const SpinLock::ScopedLockType l (directWriteLock);
    fromDeviceNow = true;
    handleMidi (m, true, 0);
    fromDeviceNow = false;
}

void WhiteoutProcessor::setFootDevice (const String& device)
{
    settings.footDevice = device;
    savePedals();
    direct->setWanted (device);
}

void WhiteoutProcessor::handleMidi (const MidiMessage& m, bool fromDevice, int offset)
{
    if (! m.isController()) return;
    const int ch = m.getChannel(), cc = m.getControllerNumber(), val = m.getControllerValue();

    if (learnTarget.load() != LearnNone)
    {
        if (val > 0) queue (Learned, ch * 128 + cc, 0.0f);
        return;
    }

    // Straight from the footswitch device, any channel will do. Through Ableton, the channel must
    // match. When the device is read directly, the same messages arriving through Ableton are ignored.
    if (! fromDevice && pedalsDirect()) return;

    int foot = -1;
    for (int k = 0; k < 4 && foot < 0; ++k)
        if ((fromDevice || ch == settings.fsChannel[(size_t) k]) && cc == settings.fsCC[(size_t) k]) foot = k;
    const bool keep = foot < 0 && settings.keeperCC >= 0 && (fromDevice || ch == settings.keeperChannel) && cc == settings.keeperCC;
    const bool expression = foot < 0 && ! keep && (fromDevice || ch == settings.expChannel) && cc == settings.expCC;
    if (foot < 0 && ! keep && ! expression) return;

    if (! fromDevice)
    {
        // the copy Ableton sends footswitch MIDI to takes charge, unless the copy in charge is fed too
        hostFeedsPedals.store (true);
        const SpinLock::ScopedLockType l (focusLock);
        auto* fc = focused.load();
        if (fc != this && (fc == nullptr || ! fc->hostFeedsPedals.load())) focused.store (this);
        if (focused.load() != this) return;
    }

    if (foot >= 0) queue (val >= 64 ? FootPress : FootRelease, foot, 0.0f);
    else if (keep) { if (val >= 64) queue (KeepCC, 0, 0.0f); }
    else
    {
        // Climb moves on the audio thread, gliding between MIDI steps. The parameter follows from the
        // message thread, so the panel, the phone and a saved set all agree
        if (! calibrating)
        {
            const float v = settings.expressionValue (val);
            uiExp.store (v);
            if (fromDevice) climbToAudio (v);
            else engine.climbCc (v, offset);
        }
        queue (Expression, val, 0.0f);
    }
}

void WhiteoutProcessor::setNorm (const String& id, float v01)
{
    if (auto* p = apvts.getParameter (id))
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost (jlimit (0.0f, 1.0f, v01));
        p->endChangeGesture();
    }
}

void WhiteoutProcessor::setPlain (const String& id, float plain)
{
    if (auto* p = apvts.getParameter (id))
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->convertTo0to1 (plain));
        p->endChangeGesture();
    }
}

void WhiteoutProcessor::toggle (const char* id) { setPlain (id, on (id) ? 0.0f : 1.0f); }

void WhiteoutProcessor::say (const String& s)
{
    uiMessage = s;
    uiMessageAt = nowSeconds();
}

void WhiteoutProcessor::savePedals()
{
    settings.save();
    settingsStamp = PedalSettings::file().getLastModificationTime();
}

void WhiteoutProcessor::timerCallback()
{
    const double now = nowSeconds();
    if (now >= nextSettingsCheck)
    {
        // another Flip Fella plugin changed the shared pedal setup: pick it up
        nextSettingsCheck = now + 1.0;
        const auto stamp = PedalSettings::file().getLastModificationTime();
        if (stamp != settingsStamp && learnTarget.load() == LearnNone && ! calibrating)
        {
            settingsStamp = stamp;
            settings.load();
            direct->setWanted (settings.footDevice);
        }
        const bool d = pedalsDirect();
        if (d != wasDirect)
        {
            wasDirect = d;
            if (d && hasFocus (this)) say ("FOOTSWITCHES READY");
        }
    }
    if (const int n = idx (ParamIDs::preset); n != lastPreset.load()) applyPreset (n);
    if (const int n = idx (ParamIDs::input); n != lastInput.exchange (n))
        setPlain (ParamIDs::split, n == wo::InBass || n == wo::InDrums ? 100.0f : wo::kSplitOff);   // keep the low end clean, or don't
    expSmoothNow.store (settings.expSmooth);

    auto apply = [&] (const std::array<Pending, 512>& from, int start, int size)
    {
        for (int i = start; i < start + size; ++i)
        {
            const auto& q = from[(size_t) i];
            switch (q.kind)
            {
                case FootPress: footswitches.press (q.a, now); break;
                case FootRelease: footswitches.release (q.a, now); break;
                case KeepCC: keepNow(); break;
                case Expression:
                {
                    const int cc = q.a;
                    expMovedAt = now;
                    if (calibrating)
                    {
                        if (calFirst < 0) calFirst = cc;
                        calLo = jmin (calLo, cc);
                        calHi = jmax (calHi, cc);
                        uiExp.store ((float) cc / 127.0f);
                        break;
                    }
                    const float v = settings.expressionValue (cc);
                    uiExp.store (v);
                    setNorm (ParamIDs::climb, v);
                    break;
                }
                case Learned:
                {
                    const int ch = q.a / 128, cc = q.a % 128;
                    const int what = learnTarget.exchange (LearnNone);
                    if (what >= 0 && what < 4)
                    {
                        settings.fsChannel[(size_t) what] = ch;
                        settings.fsCC[(size_t) what] = cc;
                        say ("FOOTSWITCH " + String::charToString ((juce_wchar) ('A' + what)) + " IS CC " + String (cc));
                    }
                    else if (what == LearnKeeper) { settings.keeperChannel = ch; settings.keeperCC = cc; say ("KEEPER IS CC " + String (cc)); }
                    else if (what == LearnExpression) { settings.expChannel = ch; settings.expCC = cc; say ("EXPRESSION IS CC " + String (cc)); }
                    savePedals();
                    break;
                }
                default: break;
            }
        }
    };
    {
        const auto scope = fifo.read (fifo.getNumReady());
        apply (pending, scope.startIndex1, scope.blockSize1);
        apply (pending, scope.startIndex2, scope.blockSize2);
    }
    {
        const auto scope = directFifo.read (directFifo.getNumReady());
        apply (directPending, scope.startIndex1, scope.blockSize1);
        apply (directPending, scope.startIndex2, scope.blockSize2);
    }

    if (on (ParamIDs::keeper)) { setPlain (ParamIDs::keeper, 0.0f); keepNow(); }

    footswitches.tick (now);
    int mask = 0;
    for (int k = 0; k < 4; ++k) if (footswitches.isDown (k)) mask |= 1 << k;
    uiFootDown.store (mask);

    if (calibrating && now > calibrateUntil)
    {
        calibrating = false;
        if (calHi - calLo > 20)
        {
            const bool startedLow = std::abs (calFirst - calLo) < std::abs (calFirst - calHi);
            settings.heel = startedLow ? calLo : calHi;
            settings.toe = startedLow ? calHi : calLo;
            savePedals();
            say ("EXPRESSION CALIBRATED");
        }
        else say ("NO MOVEMENT, TRY AGAIN");
    }
}

// =====================================================================================
// Presets
// =====================================================================================
void WhiteoutProcessor::applyPreset (int number)
{
    const auto& all = presets::all();
    number = jlimit (0, (int) all.size() - 1, number);
    lastPreset.store (number);
    const auto& chosen = all[(size_t) number].sets;
    for (const char* id : { ParamIDs::input, ParamIDs::gain, ParamIDs::bass, ParamIDs::treble, ParamIDs::lowGain, ParamIDs::fuzz, ParamIDs::tone, ParamIDs::filter,
                            ParamIDs::voice, ParamIDs::tight, ParamIDs::mix, ParamIDs::level, ParamIDs::width, ParamIDs::split, ParamIDs::washMode, ParamIDs::blend,
                            ParamIDs::decay, ParamIDs::warmth, ParamIDs::depth, ParamIDs::order, ParamIDs::rise, ParamIDs::fall, ParamIDs::gate,
                            ParamIDs::keepClean, ParamIDs::lift, ParamIDs::octave, ParamIDs::output })
    {
        auto* prm = apvts.getParameter (id);
        float v = prm->convertFrom0to1 (prm->getDefaultValue());
        for (const auto& s : chosen) if (String (s.id) == id) v = s.v;
        if (String (id) == ParamIDs::input) lastInput.store ((int) v);   // the preset brings its own low split
        setPlain (id, v);
    }
    say (String (all[(size_t) number].name).toUpperCase());
}

void WhiteoutProcessor::nextPreset (int by)
{
    const int n = (int) presets::all().size();
    const int to = ((idx (ParamIDs::preset) + by) % n + n) % n;
    setPlain (ParamIDs::preset, (float) to);
    applyPreset (to);
}

// =====================================================================================
// Footswitches
//   A tap on or off, held silence    B the wall: tap in, tap out, or held just while it's down
//   C tap wash on or off, held next  D freeze the wash, tap to let go
//   A+B next preset   C+D held 1 s Keeper
//   B and D act on the press. If the press turns out to be half of a pair, it's taken back.
// =====================================================================================
void WhiteoutProcessor::onFootEvent (int sw, FootswitchLogic::Event e)
{
    using E = FootswitchLogic;
    if (e == E::Down || e == E::ComboAB || e == E::ComboCD) uiFootPulse.fetch_add (1);

    if (e == E::ComboAB || e == E::ComboCD)
    {
        if (undo) undo();
        undo = nullptr; undoSw = -1; wallFromThisPress = false;
        if (e == E::ComboAB) nextPreset(); else say ("HOLD FOR KEEPER");
        return;
    }
    if (e == E::ComboHoldCD) { focused.store (this); keepNow(); return; }

    if (sw == 0)
    {
        if (e == E::Tap) { toggle (ParamIDs::bypass); say (on (ParamIDs::bypass) ? "BYPASSED" : "ON"); }
        else if (e == E::HoldStart) setPlain (ParamIDs::silence, 1.0f);
        else if (e == E::HoldEnd) setPlain (ParamIDs::silence, 0.0f);
    }
    else if (sw == 1)
    {
        if (e == E::Down)
        {
            wallFromThisPress = ! on (ParamIDs::wallIn);
            toggle (ParamIDs::wallIn);
            say (wallFromThisPress ? "HERE IT COMES" : "AND DOWN");
            undoSw = 1; undo = [this] { toggle (ParamIDs::wallIn); };
        }
        else if (e == E::HoldEnd && wallFromThisPress) setPlain (ParamIDs::wallIn, 0.0f);
    }
    else if (sw == 2)
    {
        static const char* names[3] = { "FOCUS", "REVERSE", "HALL" };
        if (e == E::Down) { undoSw = -1; undo = nullptr; }
        else if (e == E::Tap) { toggle (ParamIDs::washOn); say (on (ParamIDs::washOn) ? "WASH ON" : "WASH OFF"); }
        else if (e == E::HoldStart) { const int n = (idx (ParamIDs::washMode) + 1) % 3; setPlain (ParamIDs::washMode, (float) n); say (names[n]); }
    }
    else if (sw == 3 && e == E::Down)
    {
        toggle (ParamIDs::freeze);
        say (on (ParamIDs::freeze) ? (on (ParamIDs::washOn) ? "FROZEN" : "WASH IS OFF, TAP C") : "LET GO");
        undoSw = 3; undo = [this] { toggle (ParamIDs::freeze); };
    }
}

void WhiteoutProcessor::footDown (int sw)
{
    focused.store (this);
    footswitches.press (sw, nowSeconds());
}

void WhiteoutProcessor::footUp (int sw) { footswitches.release (sw, nowSeconds()); }

void WhiteoutProcessor::learnFootswitch (int sw) { learnTarget.store (sw); say ("PRESS FOOTSWITCH " + String::charToString ((juce_wchar) ('A' + sw))); }
void WhiteoutProcessor::learnExpression() { learnTarget.store (LearnExpression); say ("MOVE THE EXPRESSION PEDAL"); }

void WhiteoutProcessor::calibrateExpression()
{
    calibrating = true;
    calibrateUntil = nowSeconds() + 6.0;
    calLo = 127; calHi = 0; calFirst = -1;
    say ("HEEL DOWN, THEN ROCK TO TOE");
}

void WhiteoutProcessor::resetFootswitches()
{
    settings.resetFootswitches();
    savePedals();
    say ("FOOTSWITCH DEFAULTS RESTORED");
}

// =====================================================================================
// Keeper
// =====================================================================================
void WhiteoutProcessor::keepNow()
{
    DynamicObject::Ptr e = new DynamicObject();
    e->setProperty ("plugin", "Whiteout");
   #ifdef JucePlugin_VersionString
    e->setProperty ("version", JucePlugin_VersionString);
   #endif
    e->setProperty ("recreates", "Reuss RF-01 Plasmatron (Fab Tone and Big Muff circuits) and Keeley Loomer (fuzz voices and Focus, Reverse and Hall reverbs)");
    e->setProperty ("time", Time::getCurrentTime().toISO8601 (true));
    e->setProperty ("context", settings.keeperLive ? "Live" : "Studio");
    e->setProperty ("tempo", hostBpm.load());
    e->setProperty ("preset", presetName());
    e->setProperty ("climb", engine.ui.climb.load());
    e->setProperty ("playingLevelDb", engine.ui.refDb.load());

    DynamicObject::Ptr exp = new DynamicObject();
    exp->setProperty ("moves", "Climb");
    exp->setProperty ("position", uiExp.load());
    exp->setProperty ("movedSecondsAgo", nowSeconds() - expMovedAt);
    e->setProperty ("expression", var (exp.get()));

    DynamicObject::Ptr params = new DynamicObject();
    for (auto* prm : getParameters())
        if (auto* rp = dynamic_cast<RangedAudioParameter*> (prm))
        {
            if (rp->getParameterID() == ParamIDs::keeper) continue;
            DynamicObject::Ptr pv = new DynamicObject();
            pv->setProperty ("value", rp->convertFrom0to1 (rp->getValue()));
            pv->setProperty ("shown", rp->getCurrentValueAsText());
            params->setProperty (rp->getParameterID(), var (pv.get()));
        }
    e->setProperty ("parameters", var (params.get()));

    keeper.keep (e);
    uiKeepPulse.fetch_add (1);
    say ("KEPT");
}

File WhiteoutProcessor::exportKeepers()
{
    const auto file = keeper.exportZip();
    if (file.existsAsFile()) { say ("EXPORTED TO DOCUMENTS"); file.revealToUser(); }
    else say ("NOTHING KEPT YET");
    return file;
}

void WhiteoutProcessor::openKeepersFolder()
{
    Keeper::folder().createDirectory();
    Keeper::folder().startAsProcess();
}

void WhiteoutProcessor::learnKeeper() { learnTarget.store (LearnKeeper); say ("PRESS YOUR KEEPER SWITCH"); }
void WhiteoutProcessor::setKeeperLive (bool live) { settings.keeperLive = live; savePedals(); }

// =====================================================================================
// State
// =====================================================================================
void WhiteoutProcessor::getStateInformation (MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml()) copyXmlToBinary (*xml, destData);
}

void WhiteoutProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
        {
            // a saved set brings its own values, so neither the preset nor the input re-applies on top
            for (auto* c : xml->getChildIterator())
            {
                if (c->getStringAttribute ("id") == ParamIDs::preset) lastPreset.store (roundToInt (c->getDoubleAttribute ("value")));
                if (c->getStringAttribute ("id") == ParamIDs::input) lastInput.store (roundToInt (c->getDoubleAttribute ("value")));
            }
            apvts.replaceState (ValueTree::fromXml (*xml));
            // nothing that only makes sense with a foot on it comes back pressed, and a frozen wash would be an empty one
            setPlain (ParamIDs::silence, 0.0f);
            setPlain (ParamIDs::freeze, 0.0f);
        }
}

AudioProcessorEditor* WhiteoutProcessor::createEditor() { return new WhiteoutEditor (*this); }

AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new WhiteoutProcessor(); }
