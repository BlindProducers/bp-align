#include "Plugin.h"
#ifndef NOMINMAX
 #define NOMINMAX
#endif
#include <windows.h>
#include <uiautomation.h>
#include <iostream>
#include "nvdaController.h"

namespace
{
juce::StringArray speech, braille;

bool checkProvider (juce::Component& control)
{
    auto* handler = control.getAccessibilityHandler();
    if (! handler) return false;
    void* native = handler->getNativeImplementation();
    IRawElementProviderSimple* provider = nullptr;
    if (! native || FAILED (static_cast<IUnknown*> (native)->QueryInterface (IID_PPV_ARGS (&provider))))
        return false;

    VARIANT name {};
    const bool named = SUCCEEDED (provider->GetPropertyValue (UIA_NamePropertyId, &name))
                    && name.vt == VT_BSTR && juce::String (name.bstrVal) == control.getTitle();
    VariantClear (&name);
    auto pattern = UIA_InvokePatternId;
    if (dynamic_cast<juce::Slider*> (&control)) pattern = UIA_RangeValuePatternId;
    if (auto* button = dynamic_cast<juce::Button*> (&control); button && button->isToggleable())
        pattern = UIA_TogglePatternId;
    IUnknown* action = nullptr;
    const bool actionable = SUCCEEDED (provider->GetPatternProvider (pattern, &action)) && action;
    if (action) action->Release();
    provider->Release();
    return named && actionable;
}
}

// In the offline host only, capture messages at the NVDA client boundary.
// The VST3 links the actual MIDL client. The test never speaks on the user's desktop.
handle_t nvdaControllerBindingHandle = nullptr;
error_status_t __stdcall nvdaController_speakText (const wchar_t* text)
{
    speech.add (text);
    return ERROR_SUCCESS;
}
error_status_t __stdcall nvdaController_brailleMessage (const wchar_t* text)
{
    braille.add (text);
    return ERROR_SUCCESS;
}

bool checkWindowsAccessibility (juce::AudioProcessorEditor& editor)
{
    editor.addToDesktop (juce::ComponentPeer::windowIsTemporary);
    bool ok = true;
    for (auto* control : juce::KeyboardFocusTraverser().getAllComponents (&editor))
        if (! checkProvider (*control))
        {
            std::cerr << "Missing UI Automation name or action for " << control->getTitle() << std::endl;
            ok = false;
        }
    auto* align = dynamic_cast<juce::Button*> (editor.findChildWithID ("align"));
    if (align && align->isEnabled())
    {
        align->onClick();
        ok &= align->isEnabled();
        align->onClick();
        for (int i = 0; i < 500 && speech.size() < 3; ++i)
        {
            juce::Thread::sleep (10);
            juce::Timer::callPendingTimersSynchronously();
        }
    }
    editor.removeFromDesktop();
    std::cout << "NVDA speech: " << speech.joinIntoString (", ") << "\nNVDA braille: "
              << braille.joinIntoString (", ") << std::endl;
    return ok && speech == juce::StringArray { "Aligning", L"Aligning\u2026", "Vocals aligned" } && braille == speech;
}
