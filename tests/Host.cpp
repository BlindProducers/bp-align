#include "Plugin.h"
#include <fstream>
#include <iostream>

#if JUCE_WINDOWS
bool checkWindowsAccessibility (juce::AudioProcessorEditor&);
#endif

using namespace ARA;
using namespace juce;
extern const ARAFactory* JUCE_CALLTYPE createARAFactory();
namespace
{
void expect (bool pass, const char* message)
{
    if (! pass) { std::cerr << message << std::endl; std::exit (1); }
}
std::vector<ARAByte> archive;
const ARAAudioAccessControllerInterface accessAPI {
    ARA_IMPLEMENTED_STRUCT_SIZE (ARAAudioAccessControllerInterface, destroyAudioReader),
    [] (ARAAudioAccessControllerHostRef, ARAAudioSourceHostRef ref, ARABool) { return reinterpret_cast<ARAAudioReaderHostRef> (ref); },
    [] (ARAAudioAccessControllerHostRef, ARAAudioReaderHostRef ref, ARASamplePosition pos, ARASampleCount n, void* const buf[]) -> ARABool
    {
        std::memcpy (buf[0], reinterpret_cast<float*> (ref) + pos, sizeof (float) * (size_t) n);
        return kARATrue;
    },
    [] (ARAAudioAccessControllerHostRef, ARAAudioReaderHostRef) {}
};
const ARAArchivingControllerInterface storageAPI {
    ARA_IMPLEMENTED_STRUCT_SIZE (ARAArchivingControllerInterface, getDocumentArchiveID),
    [] (ARAArchivingControllerHostRef, ARAArchiveReaderHostRef) -> ARASize { return archive.size(); },
    [] (ARAArchivingControllerHostRef, ARAArchiveReaderHostRef, ARASize p, ARASize n, ARAByte* b) -> ARABool
    {
        if (p + n > archive.size()) return kARAFalse;
        std::memcpy (b, archive.data() + p, n);
        return kARATrue;
    },
    [] (ARAArchivingControllerHostRef, ARAArchiveWriterHostRef, ARASize p, ARASize n, const ARAByte* b) -> ARABool
    {
        archive.resize (std::max (archive.size(), (size_t) (p + n)));
        std::memcpy (archive.data() + p, b, n);
        return kARATrue;
    },
    [] (ARAArchivingControllerHostRef, float) {}, [] (ARAArchivingControllerHostRef, float) {},
    [] (ARAArchivingControllerHostRef, ARAArchiveReaderHostRef) { return createARAFactory()->documentArchiveID; }
};
constexpr double rate = 44100;
struct Instance
{
    std::vector<float> input;
    std::unique_ptr<AlignProcessor> processor = std::make_unique<AlignProcessor>();
    const ARADocumentControllerInterface* api;
    ARADocumentControllerRef doc;
    const ARAPlugInExtensionInstance* ext;
    ARAMusicalContextRef context;
    ARARegionSequenceRef sequence;
    ARAAudioSourceRef source;
    ARAAudioModificationRef modification;
    ARAPlaybackRegionRef region;
    Instance (const char* name, const char* path, double start, int delay)
    {
        if (path)
        {
            std::ifstream file (path, std::ios::binary | std::ios::ate);
            expect (file.good(), "Cannot open input");
            input.resize ((size_t) file.tellg() / 4);
            file.seekg (0);
            file.read ((char*) input.data(), (std::streamsize) input.size() * 4);
        }
        else
        {
            input.resize (44100 * 4);
            for (int j = 0; j < 5; ++j)
                for (int i = 0; i < 12000; ++i)
                    input[(size_t) (12000 + j * 30000 + delay + i)] = (float) (std::sin (i * .03) * std::exp (-i * .0002));
        }
        ARADocumentControllerHostInstance host { sizeof (host), reinterpret_cast<ARAAudioAccessControllerHostRef> (this),
            &accessAPI, reinterpret_cast<ARAArchivingControllerHostRef> (this), &storageAPI, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr };
        ARADocumentProperties props { sizeof (props), name };
        auto* instance = createARAFactory()->createDocumentControllerWithDocument (&host, &props);
        api = instance->documentControllerInterface;
        doc = instance->documentControllerRef;
        api->beginEditing (doc);
        ARAMusicalContextProperties mc {sizeof (mc), name, 0, nullptr};
        context = api->createMusicalContext (doc, reinterpret_cast<ARAMusicalContextHostRef> (this), &mc);
        ARARegionSequenceProperties seq {sizeof (seq), name, 0, context, nullptr};
        sequence = api->createRegionSequence (doc, reinterpret_cast<ARARegionSequenceHostRef> (this), &seq);
        ARAAudioSourceProperties src {sizeof (src), name, "source", (ARASampleCount) input.size(), rate, 1, kARAFalse, kARAChannelArrangementUndefined, nullptr};
        source = api->createAudioSource (doc, reinterpret_cast<ARAAudioSourceHostRef> (input.data()), &src);
        ARAAudioModificationProperties m {sizeof (m), name, "take"};
        modification = api->createAudioModification (doc, source, reinterpret_cast<ARAAudioModificationHostRef> (this), &m);
        double length = (double) input.size() / rate;
        ARAPlaybackRegionProperties r {sizeof (r), kARAPlaybackTransformationNoChanges, 0., length, start, length, nullptr, sequence, name, nullptr};
        region = api->createPlaybackRegion (doc, modification, reinterpret_cast<ARAPlaybackRegionHostRef> (this), &r);
        api->endEditing (doc);
        api->enableAudioSourceSamplesAccess (doc, source, kARATrue);
        ext = processor->bindToARA (doc, kARAPlaybackRendererRole | kARAEditorRendererRole | kARAEditorViewRole, kARAPlaybackRendererRole | kARAEditorViewRole);
        ext->playbackRendererInterface->addPlaybackRegion (ext->playbackRendererRef, region);
        processor->prepareToPlay (rate, 512);
    }
    View wait (int choice = 0)
    {
        for (int i = 0; i < 3000; ++i)
        {
            Thread::sleep (10);
            Timer::callPendingTimersSynchronously();
            auto state = processor->view (choice);
            if (state.canCopy) return state;
            expect (state.error.isEmpty(), state.error.toRawUTF8());
        }
        expect (false, "Timed out");
        return {};
    }
    void checkItems()
    {
        auto& p = *processor;
        p.releaseResources();
        api->beginEditing (doc);
        ARARegionSequenceProperties seq {sizeof (seq), "Other", 1, context, nullptr};
        auto other = api->createRegionSequence (doc, reinterpret_cast<ARARegionSequenceHostRef> (&seq), &seq);
        ARAAudioModificationProperties m {sizeof (m), "Earlier", "earlier"};
        auto take = api->createAudioModification (doc, source, reinterpret_cast<ARAAudioModificationHostRef> (&m), &m);
        ARAPlaybackRegionProperties r {sizeof (r), kARAPlaybackTransformationNoChanges, 0., 1., -2., 1.,
                                       nullptr, other, "Earlier", nullptr};
        auto item = api->createPlaybackRegion (doc, take, reinterpret_cast<ARAPlaybackRegionHostRef> (&r), &r);
        api->endEditing (doc);
        ext->playbackRendererInterface->addPlaybackRegion (ext->playbackRendererRef, item);
        expect (p.view (1).vocal == "Earlier", "Items are out of time order");
        p.updateTrackProperties ({{"Double"}, {}});
        {
            std::unique_ptr<AudioProcessorEditor> editor (p.createEditorAndMakeActive());
            expect (editor != nullptr, "Could not reopen editor");
            ComboBox* menu = nullptr;
            for (auto* child : editor->getChildren())
                if (auto* list = dynamic_cast<ComboBox*> (child)) menu = list;
            expect (menu && menu->isVisible() && menu->getText().startsWith ("Double"), "Wrong default item");
            expect (menu->getItemText (0) == "All items", "All items missing");
            struct Context final : AudioProcessorEditorHostContext
            {
                std::unique_ptr<HostProvidedContextMenu> getContextMenuForParameter (const AudioProcessorParameter*) const override
                {
                    return {};
                }
            } hostContext;
            Component wrapper;
            editor->setHostContext (&hostContext);
            wrapper.addAndMakeVisible (*editor);
            expect (wrapper.getTitle() == "BP Align" && wrapper.isKeyboardFocusContainer()
                    && editor->createAccessibilityHandler()->isIgnored() && menu->findFocusContainer() == &wrapper,
                    "Nested editor group");
            wrapper.removeChildComponent (editor.get());
            editor->setHostContext (nullptr);
            p.editorBeingDeleted (editor.get());
        }
        expect (p.align (0, 90, 150).isEmpty(), "Could not start multi-item alignment");
        auto mixed = wait (2);
        expect (! mixed.edited && mixed.error.isEmpty() && mixed.completion == "Vocals aligned. Some items had no match.",
                "One unmatched item masked the result");
        expect (p.view (1).edited && p.view (0).error.isEmpty(), "Missing successful alignment");
        expect (p.align (2, 90, 150).isEmpty() && wait (2).error == "No matching vocals.", "Missing no-match result");
        expect (p.align (1, 90, 150).isEmpty() && wait (0).completion == "Vocals aligned" && p.view (0).error.isEmpty(),
                "Previous no-match leaked into later request");
        expect (p.copyGuide (2).isEmpty() && p.align (1, 90, 150).isEmpty(), "Could not retry with another guide");
        const auto retry = wait (1);
        expect (retry.edited && retry.completion == "No new match. Previous alignment kept.", "Existing edit misreported");
        ext->playbackRendererInterface->removePlaybackRegion (ext->playbackRendererRef, item);
        api->beginEditing (doc);
        api->destroyPlaybackRegion (doc, item);
        api->destroyAudioModification (doc, take);
        api->destroyRegionSequence (doc, other);
        api->endEditing (doc);
        p.prepareToPlay (rate, 512);
    }
    std::vector<float> play (double start)
    {
        std::vector<float> data (input.size());
        AudioPlayHead::PositionInfo pos;
        pos.setIsPlaying (true);
        AudioBuffer<float> buffer (2, 512);
        for (int i = 0; i < (int) input.size(); i += 512)
        {
            pos.setTimeInSamples (std::llround (start * rate) + i);
            processor->getPlaybackRenderer()->processBlock (buffer, AudioProcessor::Realtime::no, pos);
            std::copy_n (buffer.getReadPointer (0), std::min (512, (int) data.size() - i), data.begin() + i);
        }
        return data;
    }
    ~Instance()
    {
        processor->releaseResources();
        ext->playbackRendererInterface->removePlaybackRegion (ext->playbackRendererRef, region);
        processor.reset();
        api->enableAudioSourceSamplesAccess (doc, source, kARAFalse);
        api->beginEditing (doc);
        api->destroyPlaybackRegion (doc, region);
        api->destroyAudioModification (doc, modification);
        api->destroyAudioSource (doc, source);
        api->destroyRegionSequence (doc, sequence);
        api->destroyMusicalContext (doc, context);
        api->endEditing (doc);
        api->destroyDocumentController (doc);
    }
};
}
int main (int argc, char** argv)
{
    ScopedJuceInitialiser_GUI gui;
    auto* factory = createARAFactory();
    ARAInterfaceConfiguration config {sizeof (config), factory->highestSupportedApiGeneration, nullptr};
    factory->initializeARAWithConfiguration (&config);
    {
        double offset = argc >= 5 ? std::atof (argv[4]) : 0;
        Instance lead ("Main vocal", argc >= 4 ? argv[1] : nullptr, 0, 0);
        Instance dub ("Double", argc >= 4 ? argv[2] : nullptr, offset, 2205);
        expect (lead.wait().error.isEmpty() && dub.wait().error.isEmpty(), "Could not read vocals");
        expect (lead.processor->copyGuide (0).isEmpty(), "Guide failed");
        auto& p = *dub.processor;
        expect (p.align (0, 90, 150).isEmpty(), "Match failed");
        const auto initial = dub.wait();
        expect (initial.edited && initial.error.isEmpty() && initial.completion == "Vocals aligned", "No edit");
        auto result = dub.play (offset);
        expect (result != dub.input, "No timing changes");
        if (argc >= 4) std::ofstream (argv[3], std::ios::binary).write ((char*) result.data(), (std::streamsize) result.size() * 4);
        {
            std::unique_ptr<AudioProcessorEditor> editor (p.createEditorAndMakeActive());
            expect (editor != nullptr, "Could not open editor");
            auto root = editor->createAccessibilityHandler();
            expect (root->getRole() == AccessibilityRole::group && editor->getTitle() == "BP Align", "Editor group missing");
            const auto stops = KeyboardFocusTraverser().getAllComponents (editor.get());
            expect (stops.size() == 6, "Unexpected number of Tab stops");
            int order = 0;
            for (const auto* c : stops)
            {
                expect (c->getExplicitFocusOrder() > order, "Incorrect Tab order");
                order = c->getExplicitFocusOrder();
            }
            int sliders = 0, buttons = 0;
            for (auto* c : editor->getChildren()) if (c->isVisible())
            {
                auto handler = c->createAccessibilityHandler();
                expect (handler && c->getTitle().isNotEmpty() && c->getWantsKeyboardFocus(), "Unnamed control");
                if (auto* s = dynamic_cast<Slider*> (c))
                {
                    ++sliders;
                    expect (handler->getValueInterface() && handler->getValueInterface()->getCurrentValueAsString().isNotEmpty(), "Missing value");
                    const auto value = s->getValue();
                    s->keyPressed (KeyPress (KeyPress::leftKey, ModifierKeys::shiftModifier, 0));
                    expect (exactlyEqual (s->getValue(), value - 1), "Fine step");
                    s->keyPressed (KeyPress (KeyPress::deleteKey));
                    expect (exactlyEqual (s->getValue(), value), "Reset");
                    expect (! s->keyPressed (KeyPress (KeyPress::upKey, ModifierKeys::altModifier, 0)), "Host shortcut intercepted");
                    expect (exactlyEqual (s->getValue(), value), "Host shortcut changed slider");
                }
                else if (dynamic_cast<Button*> (c)) ++buttons;
            }
            expect (sliders == 2 && buttons == 4, "Unexpected controls");
           #if JUCE_WINDOWS
            if (argc == 1) expect (checkWindowsAccessibility (*editor), "Windows UI Automation or NVDA feedback failed");
           #endif
            if (argc >= 4)
            {
                File png = File::getCurrentWorkingDirectory().getChildFile ("editor.png");
                png.deleteFile();
                FileOutputStream out (png);
                PNGImageFormat().writeImageToStream (editor->createComponentSnapshot (editor->getLocalBounds()), out);
            }
            p.editorBeingDeleted (editor.get());
        }
        p.audition (true);
        expect (dub.play (offset) == dub.input, "Original differs");
        p.audition (false);
        expect (dub.api->storeObjectsToArchive (dub.doc, reinterpret_cast<ARAArchiveWriterHostRef> (&dub), nullptr), "Could not store");
        p.clear (0);
        expect (dub.play (offset) == dub.input, "Clear failed");
        dub.api->beginEditing (dub.doc);
        expect (dub.api->restoreObjectsFromArchive (dub.doc, reinterpret_cast<ARAArchiveReaderHostRef> (&dub), nullptr), "Could not restore");
        dub.api->endEditing (dub.doc);
        expect (dub.play (offset) == result, "Recalled render differs");
        p.releaseResources();
        p.prepareToPlay (48000, 512);
        AudioBuffer<float> block (2, 512);
        AudioPlayHead::PositionInfo pos;
        pos.setIsPlaying (true);
        double error = 0, energy = 0;
        for (int i = 0; i + 512 < (int) result.size(); i += 512)
        {
            pos.setTimeInSamples (std::llround (offset * 48000) + i);
            p.getPlaybackRenderer()->processBlock (block, AudioProcessor::Realtime::yes, pos);
            for (int j = 0; j < 512; ++j)
            {
                const double t = (double) (*pos.getTimeInSamples() + j) / 48000 - offset;
                const int k = (int) std::round (t * rate);
                if (std::abs (t * rate - k) > .00001 || k < 0) continue;
                float sample = block.getSample (0, j);
                error += std::abs (sample - result[(size_t) k]);
                energy += sample * sample;
            }
        }
        expect (energy > 0 && error < 0.001, "48 kHz resampling");
        if (argc == 1) dub.checkItems();
        std::cout << "ARA playback, editor controls, original, clear and archive recall passed\n";
    }
    factory->uninitializeARA();
}
