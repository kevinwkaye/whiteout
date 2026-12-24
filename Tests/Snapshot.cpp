// Renders the panel to PNG files for checking the layout: quiet, wall, dead stop, Deep and Pedal pages.
// Not part of the release build: cmake -DWHITEOUT_BUILD_SNAPSHOT=ON, then run with an output folder.
#include "PluginProcessor.h"
#include "PluginEditor.h"

using namespace juce;

static void set (WhiteoutProcessor& p, const char* id, float plain)
{
    auto* prm = p.apvts.getParameter (id);
    prm->setValueNotifyingHost (prm->convertTo0to1 (plain));
}

static void run (WhiteoutProcessor& p, int ms, float freq = 146.8f, float level = 0.3f)
{
    AudioBuffer<float> b (2, 128);
    MidiBuffer midi;
    static double ph = 0, t = 0;
    const int blocks = ms * 48 / 128;
    for (int k = 0; k < blocks; ++k)
    {
        for (int i = 0; i < 128; ++i)
        {
            // a note every half second, so Auto has something to follow
            const float env = level * (float) std::exp (-std::fmod (t, 0.5) * 4.0);
            const float v = env * (float) (std::sin (ph) + 0.5 * std::sin (2 * ph) + 0.3 * std::sin (3 * ph));
            ph += 2.0 * MathConstants<double>::pi * freq / 48000.0; t += 1.0 / 48000.0;
            b.setSample (0, i, v); b.setSample (1, i, v);
        }
        p.processBlock (b, midi);
        if (k % 3 == 0) MessageManager::getInstance()->runDispatchLoopUntil (8);
    }
    MessageManager::getInstance()->runDispatchLoopUntil (50);
}

static void shot (Component& c, const File& f)
{
    auto img = c.createComponentSnapshot (c.getLocalBounds(), true, 1.0f);
    f.deleteFile();
    FileOutputStream out (f);
    PNGImageFormat().writeImageToStream (img, out);
    std::printf ("wrote %s\n", f.getFullPathName().toRawUTF8());
}

int main (int argc, char** argv)
{
    ScopedJuceInitialiser_GUI init;
    const File dir (argc > 1 ? String (argv[1]) : File::getCurrentWorkingDirectory().getFullPathName());
    WhiteoutProcessor p;
    p.prepareToPlay (48000.0, 128);
    std::unique_ptr<AudioProcessorEditor> ed (p.createEditor());
    ed->setVisible (true);

    auto* we = dynamic_cast<WhiteoutEditor*> (ed.get());
    int fails = 0;
    auto expect = [&] (const char* what, bool ok) { std::printf ("%s  %s\n", ok ? "ok  " : "FAIL", what); if (! ok) ++fails; };
    auto val = [&] (const char* id) { return p.apvts.getRawParameterValue (id)->load(); };
    auto tap = [&] (int sw, int ms = 60) { p.footDown (sw); run (p, ms); p.footUp (sw); run (p, 40); };

    run (p, 400);
    shot (*ed, dir.getChildFile ("1-quiet.png"));
    set (p, "climb", 0.62f); run (p, 700);
    shot (*ed, dir.getChildFile ("2-fuzz.png"));
    set (p, "washmode", 2); set (p, "climb", 1.0f); run (p, 900);
    shot (*ed, dir.getChildFile ("3-wall.png"));
    we->setView (WhiteoutEditor::View::Deep); run (p, 200);
    shot (*ed, dir.getChildFile ("4-deep.png"));
    we->setView (WhiteoutEditor::View::Pedal); run (p, 200);
    shot (*ed, dir.getChildFile ("5-pedal.png"));
    we->setView (WhiteoutEditor::View::Main); set (p, "climb", 0.0f);

    // the feet
    tap (0); expect ("A tap bypasses", val ("bypass") > 0.5f); tap (0); expect ("A tap again comes back", val ("bypass") < 0.5f);
    p.footDown (0); run (p, 320); expect ("A held is silence", val ("silence") > 0.5f && val ("bypass") < 0.5f);
    shot (*ed, dir.getChildFile ("6-dead-stop.png"));
    p.footUp (0); run (p, 60); expect ("A let go comes back, not bypassed", val ("silence") < 0.5f && val ("bypass") < 0.5f);
    tap (1); expect ("B tap latches the wall", val ("wallin") > 0.5f); tap (1); expect ("B tap drops it", val ("wallin") < 0.5f);
    p.footDown (1); run (p, 600); expect ("B held brings the wall in", val ("wallin") > 0.5f); p.footUp (1); run (p, 60); expect ("B let go takes it out", val ("wallin") < 0.5f);
    tap (2); expect ("C tap turns the wash off", val ("washon") < 0.5f); tap (2); expect ("C tap turns it on", val ("washon") > 0.5f);
    const float was = val ("washmode"); tap (2, 600); expect ("C held moves to the next wash", val ("washmode") != was && val ("washon") > 0.5f);
    tap (3); expect ("D freezes", val ("freeze") > 0.5f); tap (3); expect ("D lets go", val ("freeze") < 0.5f);
    p.footDown (0); run (p, 30); p.footDown (1); run (p, 60); p.footUp (0); p.footUp (1); run (p, 60);
    expect ("A+B is the next preset, nothing else", val ("preset") == 1.0f && val ("wallin") < 0.5f && val ("bypass") < 0.5f && val ("washmode") == 1.0f);
    set (p, "input", 1); run (p, 60); expect ("Bass keeps the lows clean", val ("split") > 99.0f && val ("split") < 101.0f);
    set (p, "preset", 7); run (p, 60); expect ("A preset sets its own low split", std::abs (val ("split") - 90.0f) < 1.0f && val ("input") == 3.0f);

    // a saved set comes back exactly, without the preset landing on top
    set (p, "gain", 0.11f); set (p, "split", 150.0f); set (p, "freeze", 1);
    MemoryBlock saved; p.getStateInformation (saved);
    WhiteoutProcessor q; q.prepareToPlay (48000.0, 128);
    q.setStateInformation (saved.getData(), (int) saved.getSize()); run (q, 200);
    auto qv = [&] (const char* id) { return q.apvts.getRawParameterValue (id)->load(); };
    expect ("A saved set comes back as it was", qv ("preset") == 7.0f && std::abs (qv ("gain") - 0.11f) < 0.001f && std::abs (qv ("split") - 150.0f) < 1.0f && qv ("freeze") < 0.5f);
    MidiBuffer m; AudioBuffer<float> b (2, 128); b.clear();
    m.addEvent (MidiMessage::controllerEvent (16, 11, 127), 0); q.processBlock (b, m); m.clear();
    run (q, 200); expect ("The expression pedal moves Climb", qv ("climb") > 0.99f && q.getEngine().ui.climb.load() > 0.99f);
    return fails;
}
