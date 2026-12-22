#include "Plugin.h"
#if JUCE_WINDOWS
 #include "WindowsAnnouncements.h"
#endif

namespace
{
using namespace juce;
const Colour canvas (0xff10151e), panel (0xff1a2331), line (0xff344156), ink (0xfff0f5ff),
             soft (0xffb3c2d7), mint (0xff6be9c2), violet (0xffb2a1ff), focus (0xffffd991);
Font type (float size, bool bold = false) { return Font (FontOptions (size, bold ? Font::bold : Font::plain)); }
bool reserved (const KeyPress& key)
{
    auto m = key.getModifiers();
    return m.isCommandDown() || m.isCtrlDown() || m.isAltDown();
}

class Style final : public LookAndFeel_V4
{
public:
    Style()
    {
        setColour (Slider::textBoxTextColourId, ink);
        setColour (Slider::textBoxOutlineColourId, line);
        setColour (Slider::textBoxBackgroundColourId, canvas);
        setColour (ComboBox::backgroundColourId, panel);
        setColour (ComboBox::textColourId, ink);
        setColour (ComboBox::outlineColourId, line);
        setColour (PopupMenu::backgroundColourId, panel);
        setColour (PopupMenu::textColourId, ink);
        setColour (PopupMenu::highlightedBackgroundColourId, mint);
        setColour (PopupMenu::highlightedTextColourId, canvas);
    }
    void drawButtonBackground (Graphics& g, Button& b, const Colour&, bool over, bool down) override
    {
        auto colour = b.getComponentID() == "align" ? mint : b.getToggleState() ? violet : panel;
        auto rect = b.getLocalBounds().toFloat().reduced (1);
        g.setColour ((down ? colour.darker (.14f) : over ? colour.brighter (.10f) : colour).withMultipliedAlpha (b.isEnabled() ? 1.f : .45f));
        g.fillRoundedRectangle (rect, 10);
        if (colour == panel) { g.setColour (line); g.drawRoundedRectangle (rect, 10, 1); }
    }
    void drawButtonText (Graphics& g, TextButton& b, bool, bool) override
    {
        const auto c = b.getComponentID() == "align" || b.getToggleState() ? canvas : ink;
        g.setColour (c.withMultipliedAlpha (b.isEnabled() ? 1.f : .56f));
        g.setFont (type (16, true));
        g.drawText (b.getButtonText(), b.getLocalBounds(), Justification::centred);
    }
    void drawLinearSlider (Graphics& g, int x, int y, int w, int h, float p, float, float, Slider::SliderStyle, Slider&) override
    {
        float mid = (float) y + (float) h / 2;
        g.setColour (line);
        g.fillRoundedRectangle ((float) x, mid - 3, (float) w, 6, 3);
        g.setColour (mint);
        g.fillRoundedRectangle ((float) x, mid - 3, p - (float) x, 6, 3);
        g.setColour (ink);
        g.fillEllipse (p - 8, mid - 8, 16, 16);
        g.setColour (canvas);
        g.fillEllipse (p - 3, mid - 3, 6, 6);
    }
};

class Action final : public TextButton
{
public:
    bool keyPressed (const KeyPress& key) override
    {
        if (reserved (key)) return false;
        if (key.isKeyCode (KeyPress::spaceKey) && isEnabled())
        {
            triggerClick();
            return true;
        }
        return TextButton::keyPressed (key);
    }
};
class ClipList final : public ComboBox
{
public:
    bool keyPressed (const KeyPress& key) override
    {
        return ! reserved (key) && ComboBox::keyPressed (key);
    }
};

class ValueSlider final : public Slider
{
public:
    ValueSlider (int lo, int hi, int initial, int step, String suffix)
        : Slider (LinearHorizontal, TextBoxRight), resetValue (initial), increment (step)
    {
        setRange (lo, hi, 1);
        setDoubleClickReturnValue (true, initial);
        setTextValueSuffix (suffix);
        setTextBoxStyle (TextBoxRight, true, 80, 31);
        setWantsKeyboardFocus (true);
    }
    void lookAndFeelChanged() override
    {
        Slider::lookAndFeelChanged();
        for (auto* child : getChildren())
            if (auto* box = dynamic_cast<Label*> (child))
            {
                box->setAccessible (false);
                box->onEditorShow = [this, box]
                {
                    if (auto* field = box->getCurrentTextEditor()) field->setTitle (getTitle());
                };
                box->onEditorHide = [this, box]
                {
                    box->setAccessible (false);
                    MessageManager::callAsync ([safe = SafePointer<ValueSlider> (this)]
                    {
                        if (safe)
                        {
                            safe->setTextBoxIsEditable (false);
                            if (safe->isShowing() && safe->hasKeyboardFocus (true)) safe->grabKeyboardFocus();
                        }
                    });
                };
            }
    }
    bool keyPressed (const KeyPress& key) override
    {
        if (reserved (key)) return false;
        int code = key.getKeyCode();
        double v = getValue();
        int step = key.getModifiers().isShiftDown() ? 1 : increment;
        if (code == KeyPress::upKey || code == KeyPress::rightKey) v += step;
        else if (code == KeyPress::downKey || code == KeyPress::leftKey) v -= step;
        else if (code == KeyPress::pageUpKey) v += 5 * increment;
        else if (code == KeyPress::pageDownKey) v -= 5 * increment;
        else if (code == KeyPress::homeKey) v = getMinimum();
        else if (code == KeyPress::endKey) v = getMaximum();
        else if (code == KeyPress::backspaceKey || code == KeyPress::deleteKey) v = resetValue;
        else if (code == KeyPress::returnKey)
        {
            for (auto* c : getChildren()) if (auto* box = dynamic_cast<Label*> (c)) box->setAccessible (true);
            setTextBoxIsEditable (true);
            showTextBox();
            return true;
        }
        else return false;
        v = jlimit (getMinimum(), getMaximum(), v);
        if (exactlyEqual (v, getValue()))
        {
            if (auto* h = getAccessibilityHandler()) h->notifyAccessibilityEvent (AccessibilityEvent::valueChanged);
        }
        else setValue (v, sendNotificationSync);
        return true;
    }
private:
    int resetValue, increment;
};

class Editor final : public AudioProcessorEditor, public AudioProcessorEditorARAExtension, private Timer
{
public:
    explicit Editor (AlignProcessor& p) : AudioProcessorEditor (p), AudioProcessorEditorARAExtension (&p), owner (p)
    {
        setTitle ("BP Align");
        setFocusContainerType (FocusContainerType::keyboardFocusContainer);
        setLookAndFeel (&style);
        setOpaque (true);
        add (clips, "Item");
        clips.setVisible (false);
        add (copy, "Use as guide");
        add (amount, "Alignment strength");
        add (span, "Maximum shift");
        add (run, "Align vocals");
        add (compare, "Play original");
        add (remove, "Clear alignment");
        run.setComponentID ("align");
        compare.setClickingTogglesState (true);
        compare.setToggleState (p.auditioning, dontSendNotification);
        clips.onChange = [this] { choice = clips.getSelectedItemIndex(); refresh(); };
        copy.onClick = [this]
        {
            auto error = owner.copyGuide (choice);
            refresh();
            speak (error.isEmpty() ? "Guide copied. " + state.guide : error);
        };
        amount.setValue (p.strength, dontSendNotification);
        span.setValue (p.range, dontSendNotification);
        amount.onValueChange = span.onValueChange = [this]
        {
            owner.strength = roundToInt (amount.getValue());
            owner.range = roundToInt (span.getValue());
            owner.updateHostDisplay (AudioProcessorListener::ChangeDetails().withNonParameterStateChanged (true));
        };
        run.onClick = [this]
        {
            if (requested)
            {
                speak (state.progress);
                return;
            }
            auto error = owner.align (choice, owner.strength, owner.range);
            requested = error.isEmpty();
            refresh();
            speak (requested ? "Aligning" : error);
        };
        compare.onClick = [this]
        {
            owner.audition (compare.getToggleState());
           #if JUCE_WINDOWS
            speak (compare.getToggleState() ? "Playing original" : "Playing aligned");
           #endif
            repaint();
        };
        remove.onClick = [this] { requested = false; owner.clear (choice); refresh(); speak ("Alignment cleared"); };
        setSize (780, 478);
        refresh();
        startTimerHz (16);
    }
    ~Editor() override { stopTimer(); owner.audition (false); setLookAndFeel (nullptr); }
    void parentHierarchyChanged() override
    {
        // JUCE's VST3 wrapper is already an AXGroup on macOS. Make it the
        // keyboard container so all controls are direct children of that group.
        auto* wrapper = getHostContext() ? getParentComponent() : nullptr;
        if (wrapper)
        {
            wrapper->setTitle (getTitle());
            wrapper->setDescription (getDescription());
            wrapper->setFocusContainerType (FocusContainerType::keyboardFocusContainer);
        }
        setFocusContainerType (wrapper ? FocusContainerType::none : FocusContainerType::keyboardFocusContainer);
    }
    std::unique_ptr<AccessibilityHandler> createAccessibilityHandler() override
    {
        if (! isFocusContainer()) return createIgnoredAccessibilityHandler (*this);
        return std::make_unique<AccessibilityHandler> (*this, AccessibilityRole::group);
    }
    void resized() override
    {
        clips.setBounds (239, 20, 325, 38);
        copy.setBounds (580, 16, 172, 44);
        amount.setBounds (28, 328, 335, 40);
        span.setBounds (410, 328, 342, 40);
        run.setBounds (28, 400, 335, 50);
        compare.setBounds (410, 400, 158, 50);
        remove.setBounds (580, 400, 172, 50);
    }
    void paint (Graphics& g) override
    {
        g.fillAll (canvas);
        auto label = [&] (String s, int x, int y, int w, Colour c, float size, bool bold = false)
        {
            g.setColour (c);
            g.setFont (type (size, bold));
            g.drawText (s, x, y, w, 24, Justification::centredLeft);
        };
        for (int i = 0; i < 6; ++i)
        {
            const float length[] { 10, 22, 32, 18, 26, 12 };
            g.setColour (i < 3 ? mint : violet);
            g.fillRoundedRectangle (28.f + 6.f * (float) i, 38 - length[i] / 2, 4.f, length[i], 2.f);
        }
        label ("BP Align", 76, 26, 138, ink, 26, true);
        if (state.clips.size() == 1) label (state.clips[0], 236, 26, 326, soft, 15);
        g.setColour (panel);
        g.fillRoundedRectangle (28, 78, 724, 194, 15);
        g.setColour (line);
        g.drawHorizontalLine (175, 45, 734);
        for (int x = 170; x <= 730; x += 70)
        {
            g.setColour (line.withAlpha (.6f));
            g.drawVerticalLine (x, 93, 257);
        }
        label ("GUIDE", 48, 101, 110, mint, 14, true);
        label (state.guide.isNotEmpty() ? state.guide : state.appliedGuide, 48, 125, 112, soft, 14);
        const bool wet = state.edited && ! owner.auditioning;
        label (wet ? "ALIGNED" : "ORIGINAL", 48, 199, 110, violet, 14, true);
        label (state.vocal, 48, 222, 112, soft, 14);
        auto wave = [&] (const auto& data, float mid, Colour c)
        {
            const float peak = std::max (.001f, *std::max_element (data.begin(), data.end()));
            g.setColour (c.withMultipliedAlpha (.5f));
            g.drawHorizontalLine ((int) mid, 170, 730);
            g.setColour (c);
            for (size_t j = 0; j < data.size(); j += 3)
            {
                const auto high = *std::max_element (data.begin() + (int) j, data.begin() + (int) std::min (j + 3, data.size()));
                if (high < .00001f) continue;
                float h = 35.f * std::sqrt (high / peak);
                g.fillRoundedRectangle (170 + .8f * (float) j, mid - h, 1.8f, h * 2, .8f);
            }
        };
        wave (state.reference, 126, mint);
        if (wet) wave (state.original, 224, violet.withAlpha (.25f));
        wave (wet ? state.aligned : state.original, 224, violet);
        if (cursor >= 170)
        {
            g.setColour (ink);
            g.drawVerticalLine (cursor, 88, 262);
            g.fillEllipse ((float) cursor - 3, 87.f, 7.f, 7.f);
        }
        label (message, 30, 273, 720, state.error.isNotEmpty() ? Colour (0xffffae97) : soft, 15);
        label ("Alignment strength", 30, 301, 335, ink, 17, true);
        label ("Maximum shift", 412, 301, 340, ink, 17, true);
    }
    void paintOverChildren (Graphics& g) override
    {
        for (auto* child : getChildren()) if (child->hasKeyboardFocus (true))
        {
            g.setColour (focus);
            g.drawRoundedRectangle (child->getBounds().expanded (3).toFloat(), 12, 2);
        }
    }
    void focusOfChildComponentChanged (FocusChangeType) override { repaint(); }

private:
    void add (Component& c, const String& title)
    {
        addAndMakeVisible (c);
        c.setExplicitFocusOrder (getNumChildComponents());
        c.setWantsKeyboardFocus (true);
        c.setTitle (title);
        if (auto* b = dynamic_cast<TextButton*> (&c)) b->setButtonText (title);
    }
    void speak (const String& text)
    {
        if (text.isEmpty()) return;
       #if JUCE_WINDOWS
        const auto* messageText = text.toWideCharPointer();
        if (announcements::speakWithNvda (messageText)) return;
        auto* source = Component::getCurrentlyFocusedComponent();
        if (! source || ! isParentOf (source))
            source = isFocusContainer() ? this : getParentComponent();
        if (source)
            if (auto* handler = source->getAccessibilityHandler())
                announcements::notifyUIAutomation (handler->getNativeImplementation(), messageText);
       #else
        AccessibilityHandler::postAnnouncement (text, AccessibilityHandler::AnnouncementPriority::high);
       #endif
    }
    void refresh()
    {
        rev = owner.revision();
        state = owner.view (choice);
        if (choice > std::max (1, state.clips.size()) || (choice == 0 && state.clips.size() <= 1))
        {
            choice = 1;
            state = owner.view (choice);
        }
        if (names != state.clips)
        {
            names = state.clips;
            clips.clear (dontSendNotification);
            clips.addItem ("All items", 1);
            clips.addItemList (names, 2);
            clips.setSelectedItemIndex (choice, dontSendNotification);
            clips.setVisible (names.size() > 1);
        }
        copy.setEnabled (state.canCopy);
        copy.setTitle (state.vocal.isEmpty() ? "Use as guide" : "Use " + state.vocal + " as guide");
        // Disabling a focused JUCE button moves focus away from it.
        const bool busy = requested && state.progress.isNotEmpty() && state.completion.isEmpty();
        run.setEnabled (state.canAlign || busy);
        run.setButtonText (busy ? "Check progress" : "Align vocals");
        run.setTitle (busy ? "Check progress"
                           : state.guide.isEmpty() ? "Align vocals" : "Align vocals to " + state.guide);
        compare.setEnabled (state.edited && owner.isPlaybackRenderer());
        compare.setToggleState (owner.auditioning, dontSendNotification);
        remove.setEnabled (state.edited || state.aligning);
        message = state.progress.isNotEmpty() ? state.progress : state.error;
        StringArray details;
        if (state.vocal.isNotEmpty()) details.add (state.vocal);
        if (state.edited) details.add ("Aligned to " + state.appliedGuide);
        if (message.isNotEmpty()) details.add (message);
        setDescription (details.joinIntoString (", "));
        if (! isFocusContainer() && getParentComponent()) getParentComponent()->setDescription (getDescription());
        if (requested && (state.completion.isNotEmpty() || state.progress.isEmpty()))
        {
            requested = false;
            speak (state.completion);
        }
        repaint();
    }
    void timerCallback() override
    {
        if (rev != owner.revision()) refresh();
        const double time = owner.seconds;
        int x = time >= 0 && time >= state.start && time < state.start + state.duration
              ? 170 + roundToInt ((time - state.start) * 560 / state.duration) : -1;
        if (x != cursor)
        {
            if (cursor >= 0) repaint (cursor - 4, 86, 10, 178);
            cursor = x;
            if (x >= 0) repaint (x - 4, 86, 10, 178);
        }
    }
    AlignProcessor& owner;
    Style style;
    ClipList clips;
    Action copy, run, compare, remove;
    ValueSlider amount {0, 100, 90, 5, "%"}, span {20, 500, 150, 10, " ms"};
    StringArray names;
    View state;
    String message;
    int rev{}, choice = 1, cursor = -1;
    bool requested{};
};
}
juce::AudioProcessorEditor* AlignProcessor::createEditor() { return new Editor (*this); }
