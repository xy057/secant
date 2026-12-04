// MainComponent's preset editing with an instrument selected, no plugin needed. The table reads its rows
// against the selected instrument's articulations, synchronously inside every updateContent(): an action
// that changes one before the other read out of bounds (opening a preset, New and "+ instrument" crashed).
// Built with libc++'s bounds checks where available, so an out-of-range index aborts instead of passing.
#include "../Source/MainComponent.h"
#include <cstdio>
#include <cstdlib>

struct MainComponentTest
{
    MainComponent& mc;

    // rows and the selected instrument's articulations always agree
    bool consistent() const
    {
        if (mc.instrumentIndex < 0)
            return mc.rows.empty();
        if (mc.instrumentIndex >= (int) mc.collection.instruments.size())
            return false;
        return mc.rows.size() == mc.collection.instruments[(size_t) mc.instrumentIndex].articulations.size();
    }

    // what the screen does next: refresh the cell components, paint every visible cell
    void refreshAndPaint()
    {
        mc.table.updateContent();
        juce::ignoreUnused (mc.table.createComponentSnapshot (mc.table.getLocalBounds()));
    }

    // every action starts from: preset open, its first instrument selected (rows shown in the table)
    static void runAll (const juce::File& preset);
};

namespace
{
int failures = 0;

void expect (bool ok, const juce::String& what)
{
    std::printf ("  %-60s %s\n", what.toRawUTF8(), ok ? "ok" : "FAIL");
    if (! ok)
        ++failures;
}

void setEnv (const char* name, const juce::String& value)
{
   #if JUCE_WINDOWS
    _putenv_s (name, value.toRawUTF8());
   #else
    setenv (name, value.toRawUTF8(), 1);
   #endif
}
} // namespace

void MainComponentTest::runAll (const juce::File& preset)
{
    {
        // the platform's VST3 folders, vendor subfolders included (informational: CI machines have none)
        MainComponent mc;
        std::printf ("  (VST3 plugins found: %d)\n", mc.pluginFiles.size());
    }
    const std::pair<const char*, std::function<void (MainComponent&)>> actions[] {
        { "open a preset again", [&] (MainComponent& m) { m.loadPreset (preset); } },
        { "New preset", [] (MainComponent& m) { m.newPreset(); } },
        { "+ instrument", [] (MainComponent& m) { m.addInstrument(); } },
        { "- instrument", [] (MainComponent& m) { m.removeInstrument(); } },
        { "choose another instrument", [] (MainComponent& m) { m.selectInstrument (1); } },
        { "+ articulation", [] (MainComponent& m) { m.addArticulation(); } },
        { "- articulation", [] (MainComponent& m) { m.table.selectRow (0); m.removeArticulations(); } },
    };
    for (auto& [name, action] : actions)
    {
        MainComponent mc;
        MainComponentTest t { mc };
        mc.loadPreset (preset);
        mc.selectInstrument (0);
        const bool before = ! mc.rows.empty() && t.consistent();
        action (mc);
        t.refreshAndPaint();
        expect (before && t.consistent(), juce::String (name) + ": rows match the instrument");
    }
    {
        // Notes box: Lite replaces the note step
        MainComponent mc;
        auto select = [&] (const juce::String& prefix) {
            for (int i = 0; i < mc.stepBox.getNumItems(); ++i)
                if (mc.stepBox.getItemText (i).startsWith (prefix))
                    mc.stepBox.setSelectedItemIndex (i, juce::dontSendNotification);
            return mc.collectSettings();
        };
        const auto lite = select ("Lite");
        expect (lite.liteNotesPerOctave == 2 && lite.noteStep == 1, "Notes box: Lite = 2 notes per octave");
        expect (lite.liteLayers == 1 && lite.liteLegatoIntervals == 3, "Notes box: Lite = 1 layer, 3 legato intervals");
        expect (lite.legatoGapsMs == std::vector<double> { 250.0, 1000.0 }, "Notes box: Lite = every other legato spacing");
        const auto third = select ("Every 3rd");
        expect (third.liteNotesPerOctave == 0 && third.noteStep == 3, "Notes box: every 3rd note, no Lite");
        expect (third.liteLayers == 0 && third.liteLegatoIntervals == 0 && third.legatoGapsMs.size() == 4,
                "Notes box: no Lite = every layer, interval and spacing");
    }
    {
        // Summary: latest offset per instrument + articulation, legato = its transition median
        using Row = MainComponent::SummaryRow;
        auto row = [] (const char* inst, int index, const char* art, double ms, bool legato = false) {
            Row r;
            r.collection = "Lib";
            r.instrument = inst;
            r.index = index;
            r.articulation = art;
            r.offsetMs = ms;
            r.legato = legato;
            return r;
        };
        const double none = std::numeric_limits<double>::quiet_NaN();
        std::vector<Row> rows;
        MainComponent::mergeSummary (rows, { row ("Violins", 1, "Legato", -120.04, true), row ("Violins", 2, "Spiccato", -42.25),
                                             row ("Violins", 3, "Pizzicato", none) });
        // a later run: Spiccato again, Legato measured nothing this time, a new instrument
        MainComponent::mergeSummary (rows, { row ("Violins", 2, "Spiccato", -40.0), row ("Violins", 1, "Legato", none, true),
                                             row ("Violas", 1, "Legato", -0.04, true) });
        expect (rows.size() == 4, "Summary: one row per instrument + articulation");
        expect (juce::approximatelyEqual (rows[0].offsetMs, -120.04) && juce::approximatelyEqual (rows[1].offsetMs, -40.0),
                "Summary: a later result replaces, a missing one doesn't");
        expect (rows[3].instrument == "Violas", "Summary: a new instrument is added at the end");
        expect (MainComponent::offsetText (-120.04) == "-120.0" && MainComponent::offsetText (-0.04) == "0.0"
                    && MainComponent::offsetText (none).isEmpty(), "Summary: offsets to 0.1 ms, never -0.0");

        MainComponent mc;
        mc.earlierSummary = rows;
        expect (mc.summaryMarkdown() == "| Instrument | Articulation | Offset (ms) |\n| --- | --- | ---: |\n"
                                        "| Violins | Legato | -120.0 |\n| Violins | Spiccato | -40.0 |\n"
                                        "| Violins | Pizzicato |  |\n| Violas | Legato | 0.0 |\n",
                "Summary: Markdown copy");
        mc.setSize (1240, 880);
        mc.showSummary (true);
        expect (mc.summaryList.isVisible() && ! mc.table.isVisible() && mc.copyButton.isVisible() && mc.clearButton.isVisible()
                    && ! mc.allButton.isVisible() && mc.summaryList.getNumRows() == 4,
                "Summary view: replaces the table, shows every row");
        juce::ignoreUnused (mc.createComponentSnapshot (mc.getLocalBounds()));

        // clearing: one instrument, then everything; a finished run's own rows go too, a running one's stay
        mc.runCollection = "Lib";
        mc.runInstrument = "Violas";
        mc.running = true;
        mc.clearSummary (false, "Lib", "Violins");
        expect (mc.summaryList.getNumRows() == 1 && mc.shownSummary[0].instrument == "Violas" && mc.currentRunInSummary,
                "Summary: Clear Violins leaves Violas");
        mc.clearSummary (false, "Lib", "Violas");
        expect (mc.summaryList.getNumRows() == 0 && mc.currentRunInSummary, "Summary: clearing the running instrument keeps its run");
        mc.running = false;
        mc.earlierSummary = rows;
        mc.clearSummary (false, "Lib", "Violas");
        expect (mc.summaryList.getNumRows() == 3 && ! mc.currentRunInSummary, "Summary: clearing a finished run's instrument hides it");
        mc.currentRunInSummary = true;
        mc.runInstrument = "Cellos";
        mc.clearSummary (true);
        expect (mc.summaryList.getNumRows() == 0 && mc.earlierSummary.empty() && ! mc.currentRunInSummary, "Summary: Clear All");

        mc.showSummary (false);
        expect (mc.table.isVisible() && ! mc.summaryList.isVisible() && ! mc.clearButton.isVisible() && mc.allButton.isVisible(),
                "Summary view: back to the table");
    }
}

int main()
{
    // logs and results go to a scratch folder, never to the user's ~/Documents/Secant
    const auto dataDir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("SecantUiStateTest");
    setEnv ("SECANT_DATA_DIR", dataDir.getFullPathName());

    juce::ScopedJuceInitialiser_GUI gui;
    const juce::File preset (juce::String (SECANT_SOURCE_DIR) + "/presets/berlin/berlin_brass.json");
    if (! preset.existsAsFile())
    {
        std::printf ("missing %s\n", preset.getFullPathName().toRawUTF8());
        return 1;
    }

    MainComponentTest::runAll (preset);

    dataDir.deleteRecursively();
    std::printf ("\n%s (%d failures)\n", failures == 0 ? "ALL PASSED" : "FAILED", failures);
    return failures == 0 ? 0 : 1;
}
