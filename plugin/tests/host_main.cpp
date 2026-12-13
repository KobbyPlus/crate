// A tiny plugin host that does what a DAW does when you close a project: load Crate's VST3,
// open and draw its window, close it, delete the plugin, then unload Crate's DLL.
// Every step is timed; a watchdog fails the run if anything hangs (the "FL is not responding" bug).
//
//   CrateHostTest <path to Crate.vst3> [--offscreen]   (--offscreen: draw without showing a window)

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <atomic>
#include <cstdio>
#include <iostream>
#include <thread>

namespace
{
std::atomic<const char*> phase { "starting" };

void watchdog (int seconds)
{
    std::thread ([seconds]
    {
        std::this_thread::sleep_for (std::chrono::seconds (seconds));
        std::printf ("HANG: stuck at \"%s\" for over %d s\n", phase.load(), seconds);
        std::fflush (stdout);
        std::_Exit (3);
    }).detach();
}

double now() { return juce::Time::getMillisecondCounterHiRes(); }
}

int main (int argc, char** argv)
{
    if (argc < 2)
    {
        std::cout << "usage: CrateHostTest <Crate.vst3>\n";
        return 1;
    }
    watchdog (90);
    const bool offscreen = argc > 2 && juce::String (argv[2]) == "--offscreen";
    const juce::File plugin (juce::File::getCurrentWorkingDirectory().getChildFile (argv[1]));
    double unloadMs = 0.0;
    {
        juce::ScopedJuceInitialiser_GUI gui;

        phase = "loading the VST3";
        juce::VST3PluginFormat format;
        juce::OwnedArray<juce::PluginDescription> types;
        format.findAllTypesForFile (types, plugin.getFullPathName());
        if (types.isEmpty())
        {
            std::cout << "couldn't find a plugin in " << plugin.getFullPathName() << "\n";
            return 1;
        }
        juce::String error;
        auto instance = format.createInstanceFromDescription (*types[0], 44100.0, 512, error);
        if (instance == nullptr)
        {
            std::cout << "couldn't create Crate: " << error << "\n";
            return 1;
        }
        std::cout << "loaded " << types[0]->name << " " << types[0]->version << "\n";

        phase = "processing audio";
        instance->prepareToPlay (44100.0, 512);
        juce::AudioBuffer<float> buffer (2, 512);
        juce::MidiBuffer midi;
        for (int i = 0; i < 50; ++i) instance->processBlock (buffer, midi);

        phase = "opening and drawing the window";
        {
            juce::DocumentWindow window ("Crate", juce::Colours::black, juce::DocumentWindow::allButtons);
            auto* editor = instance->createEditorIfNeeded();
            if (! offscreen)
            {
                window.setContentNonOwned (editor, true);
                window.setVisible (true);
            }
            juce::MessageManager::getInstance()->runDispatchLoopUntil (1500);   // let it paint (and run its timers)
            auto shot = editor->createComponentSnapshot (editor->getLocalBounds());
            std::cout << "drew the window: " << shot.getWidth() << " x " << shot.getHeight() << "\n";

            phase = "closing the window";
            const double t = now();
            window.clearContentComponent();
            delete editor;
            std::cout << "closed the window in " << (int) (now() - t) << " ms\n";
        }

        phase = "deleting the plugin";
        double t = now();
        instance->releaseResources();
        instance.reset();
        std::cout << "deleted the plugin in " << (int) (now() - t) << " ms\n";

        phase = "unloading Crate's DLL";
        t = now();
        juce::DeletedAtShutdown::deleteAll();   // the host's module cache goes too: this unloads the DLL
        unloadMs = now() - t;
    }
    std::cout << "unloaded Crate's DLL in " << (int) unloadMs << " ms\n";
    std::cout << "PASS: closing Crate didn't hang\n";
    return 0;
}
