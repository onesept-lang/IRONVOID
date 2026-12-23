#include <JuceHeader.h>
#include <atomic>
#include <cmath>

class GuitarPanel final : public juce::AudioAppComponent, private juce::Timer
{
public:
    GuitarPanel()
    {
        setOpaque(true);
        addAndMakeVisible(audioSettings);
        addAndMakeVisible(audioToggle);
        addAndMakeVisible(inputLevel);
        addAndMakeVisible(outputLevel);
        addAndMakeVisible(status);
        addAndMakeVisible(meters);

        inputLevel.setSliderStyle(juce::Slider::LinearHorizontal);
        outputLevel.setSliderStyle(juce::Slider::LinearHorizontal);
        for (auto* s : { &inputLevel, &outputLevel })
        {
            s->setTextBoxStyle(juce::Slider::TextBoxRight, false, 70, 24);
            s->setRange(-48.0, 12.0, 0.5);
            s->setTextValueSuffix(" dB");
        }
        inputLevel.setValue(0);
        outputLevel.setValue(-24);
        inputLevel.onValueChange = [this] { inputGain.store(juce::Decibels::decibelsToGain(float(inputLevel.getValue()))); };
        outputLevel.onValueChange = [this] { outputGain.store(juce::Decibels::decibelsToGain(float(outputLevel.getValue()))); };
        inputLevel.onValueChange();
        outputLevel.onValueChange();

        audioSettings.setButtonText("Audio settings");
        audioToggle.setButtonText("Enable audio");
        audioSettings.onClick = [this]
        {
            active.store(false);
            audioToggle.setButtonText("Enable audio");
            juce::DialogWindow::LaunchOptions options;
            options.content.setOwned(new juce::AudioDeviceSelectorComponent(deviceManager, 1, 1, 2, 2, false, false, true, false));
            options.content->setSize(550, 520);
            options.dialogTitle = "IRONVOID - audio setup";
            options.dialogBackgroundColour = juce::Colour(0xff202124);
            options.launchAsync();
        };
        audioToggle.onClick = [this]
        {
            const bool next = !active.load();
            active.store(next);
            audioToggle.setButtonText(next ? "Mute" : "Enable audio");
        };
        status.setText("v0.1.0 bootstrap | Audio pass-through only | No NAM yet", juce::dontSendNotification);
        status.setColour(juce::Label::textColourId, juce::Colours::lightgrey);
        meters.setColour(juce::Label::textColourId, juce::Colours::lightgreen);
        setSize(780, 360);
        setAudioChannels(1, 2);
        startTimerHz(12);
    }

    ~GuitarPanel() override
    {
        stopTimer();
        shutdownAudio();
    }

    void prepareToPlay(int, double) override { previousOutput = 0.0f; }
    void releaseResources() override {}

    void getNextAudioBlock(const juce::AudioSourceChannelInfo& info) override
    {
        juce::ScopedNoDenormals noDenormals;
        auto& buffer = *info.buffer;
        const int channels = buffer.getNumChannels();
        if (channels == 0) return;
        const bool play = active.load(std::memory_order_relaxed);
        const float input = inputGain.load(std::memory_order_relaxed);
        const float output = outputGain.load(std::memory_order_relaxed);
        const float* source = buffer.getReadPointer(0, info.startSample);
        float inputMax = 0.0f, outputMax = 0.0f;

        for (int i = 0; i < info.numSamples; ++i)
        {
            const float sample = source[i] * input;
            inputMax = juce::jmax(inputMax, std::abs(sample));
            // Deliberately only a safe bootstrap pass-through, no amp or IR.
            const float target = play ? juce::jlimit(-0.95f, 0.95f, sample * output) : 0.0f;
            previousOutput += 0.025f * (target - previousOutput);
            outputMax = juce::jmax(outputMax, std::abs(previousOutput));
            for (int ch = 0; ch < channels; ++ch)
                buffer.setSample(ch, info.startSample + i, previousOutput);
        }
        inputPeak.store(inputMax, std::memory_order_relaxed);
        outputPeak.store(outputMax, std::memory_order_relaxed);
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(juce::Colour(0xff17191d));
        g.setColour(juce::Colour(0xffdba66c));
        g.setFont(juce::Font(juce::FontOptions(35.0f).withStyle("Bold")));
        g.drawText("IRONVOID", 26, 16, getWidth() - 52, 60, juce::Justification::centredLeft);
        g.setColour(juce::Colours::lightgrey);
        g.setFont(15.0f);
        g.drawText("WINDOWS AUDIO BOOTSTRAP", 28, 72, getWidth() - 56, 24, juce::Justification::centredLeft);
        g.drawText("INPUT", 26, 152, 85, 28, juce::Justification::centredLeft);
        g.drawText("OUTPUT", 26, 200, 85, 28, juce::Justification::centredLeft);
    }

    void resized() override
    {
        auto w = getWidth();
        audioSettings.setBounds(w - 320, 38, 150, 34);
        audioToggle.setBounds(w - 162, 38, 135, 34);
        inputLevel.setBounds(110, 150, w - 145, 32);
        outputLevel.setBounds(110, 198, w - 145, 32);
        meters.setBounds(26, 253, w - 52, 34);
        status.setBounds(26, 301, w - 52, 28);
    }

private:
    void timerCallback() override
    {
        const auto in = juce::Decibels::gainToDecibels(inputPeak.load(), -100.0f);
        const auto out = juce::Decibels::gainToDecibels(outputPeak.load(), -100.0f);
        meters.setText("Input: " + juce::String(in, 1) + " dBFS      Output: " + juce::String(out, 1) + " dBFS", juce::dontSendNotification);
    }
    juce::TextButton audioSettings, audioToggle;
    juce::Slider inputLevel, outputLevel;
    juce::Label status, meters;
    std::atomic<float> inputGain{1.0f}, outputGain{0.0631f}, inputPeak{0.0f}, outputPeak{0.0f};
    std::atomic<bool> active{false};
    float previousOutput = 0.0f;
};

class IronvoidApp final : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override { return "IRONVOID"; }
    const juce::String getApplicationVersion() override { return "0.1.0"; }
    void initialise(const juce::String&) override
    {
        class Window final : public juce::DocumentWindow
        {
        public:
            Window() : DocumentWindow("IRONVOID", juce::Colours::black, allButtons)
            {
                setUsingNativeTitleBar(true);
                setContentOwned(new GuitarPanel(), true);
                centreWithSize(getWidth(), getHeight());
                setVisible(true);
            }
            void closeButtonPressed() override { juce::JUCEApplication::getInstance()->systemRequestedQuit(); }
        };
        mainWindow = std::make_unique<Window>();
    }
    void shutdown() override { mainWindow.reset(); }
private:
    std::unique_ptr<juce::DocumentWindow> mainWindow;
};

START_JUCE_APPLICATION(IronvoidApp)