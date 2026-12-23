#include <JuceHeader.h>
#include <atomic>
#include <cmath>
#include <NAM/get_dsp.h>
#include <juce_dsp/juce_dsp.h>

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
        addAndMakeVisible(loadAmp);
        addAndMakeVisible(loadCab);
        addAndMakeVisible(ampBypass);
        addAndMakeVisible(cabBypass);
        loadAmp.setButtonText("Load AMP (.nam)");
        loadCab.setButtonText("Load CAB (WAV/NAM)");
        ampBypass.setButtonText("AMP bypass");
        cabBypass.setButtonText("CAB bypass");
        loadAmp.onClick = [this] { chooseFile(true); };
        loadCab.onClick = [this] { chooseFile(false); };
        ampBypass.onClick = [this] { ampOff.store(ampBypass.getToggleState()); };
        cabBypass.onClick = [this] { cabOff.store(cabBypass.getToggleState()); };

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
        status.setText("v0.2.1 bootstrap | Load a NAM profile and cabinet IR", juce::dontSendNotification);
        status.setColour(juce::Label::textColourId, juce::Colours::lightgrey);
        meters.setColour(juce::Label::textColourId, juce::Colours::lightgreen);
        setSize(780, 420);
        setAudioChannels(1, 2);
        startTimerHz(12);
    }

    ~GuitarPanel() override
    {
        stopTimer();
        shutdownAudio();
    }

    void prepareToPlay(int block, double rate) override
    {
        const juce::SpinLock::ScopedLockType guard(engineLock);
        sampleRate = rate;
        maxBlock = juce::jmax(1, block);
        work.setSize(1, maxBlock);
        processed.resize(static_cast<size_t>(maxBlock));
        modelReady = false;
        if (model)
        {
            try {
                const auto expected = model->GetExpectedSampleRate();
                if (expected <= 0 || std::abs(expected-rate)<1.0 || model->SupportsArbitrarySampleRate())
                { model->Reset(rate,maxBlock); modelReady=true; }
            } catch (...) { modelReady=false; }
        }
        cabModelReady=false;
        if(cabModel) {
            try {
                auto expected=cabModel->GetExpectedSampleRate();
                if(expected<=0 || std::abs(expected-rate)<1.0 || cabModel->SupportsArbitrarySampleRate()) {
                    cabModel->Reset(rate,maxBlock); cabModelReady=true;
                }
            } catch (...) { cabModelReady=false; }
        }
        cab.prepare({rate, static_cast<juce::uint32>(maxBlock), 1});
        previousOutput=0;
    }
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
        const juce::SpinLock::ScopedTryLockType guard(engineLock);
        if (!guard.isLocked() || info.numSamples > maxBlock || !play || (model && !modelReady && !ampOff.load()) || (cabModel && !cabModelReady && !cabOff.load()))
        { info.clearActiveBufferRegion(); return; }
        auto* mono = work.getWritePointer(0);
        const auto* source = buffer.getReadPointer(0, info.startSample);
        float inputMax=0, outputMax=0;
        for(int i=0;i<info.numSamples;++i) {
            mono[i]=source[i]*input;
            inputMax=juce::jmax(inputMax,std::abs(mono[i]));
        }
        if(model && modelReady && !ampOff.load()) {
            float* in[]={mono};
            float* out[]={processed.data()};
            model->process(in,out,info.numSamples);
            std::copy_n(processed.data(),info.numSamples,mono);
        }
        if(cabModel && cabModelReady && !cabOff.load()) {
            float* in[]={mono};
            float* out[]={processed.data()};
            cabModel->process(in,out,info.numSamples);
            std::copy_n(processed.data(),info.numSamples,mono);
        }
        if(cabLoaded && !cabOff.load()) {
            auto block=juce::dsp::AudioBlock<float>(work).getSubBlock(0,static_cast<size_t>(info.numSamples));
            juce::dsp::ProcessContextReplacing<float> ctx(block);
            cab.process(ctx);
        }
        for(int i=0;i<info.numSamples;++i) {
            const float v=mono[i]*output;
            const float y=std::isfinite(v)?juce::jlimit(-0.95f,0.95f,v):0.0f;
            outputMax=juce::jmax(outputMax,std::abs(y));
            for(int ch=0;ch<channels;++ch) buffer.setSample(ch,info.startSample+i,y);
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
        g.drawText("NAM A2 / CABINET IR", 28, 72, getWidth() - 56, 24, juce::Justification::centredLeft);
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
        status.setBounds(26, 355, w - 52, 40);
        loadAmp.setBounds(26,305,180,32);
        loadCab.setBounds(216,305,180,32);
        ampBypass.setBounds(410,305,145,32);
        cabBypass.setBounds(565,305,145,32);
    }

private:
    void chooseFile(bool amp)
    {
        active.store(false);
        audioToggle.setButtonText("Enable audio");
        chooser=std::make_unique<juce::FileChooser>(amp?"Choose NAM model":"Choose cabinet IR",juce::File{},amp?"*.nam":"*.wav;*.nam");
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
          [safe=juce::Component::SafePointer<GuitarPanel>(this),amp](const juce::FileChooser& fc) {
            if(!safe) return;
            auto file=fc.getResult();
            if(!file.existsAsFile()) return;
            safe->loadFile(file,amp);
          });
    }
    void loadFile(const juce::File& file,bool amp)
    {
        try {
            if(amp || file.hasFileExtension("nam")) {
                auto next=nam::get_dsp(std::filesystem::path(file.getFullPathName().toWideCharPointer()),nam::DspLoadOptions{false});
                if(!next || next->NumInputChannels()!=1 || next->NumOutputChannels()!=1)
                    throw std::runtime_error("Mono NAM models only");
                const juce::SpinLock::ScopedLockType guard(engineLock);
                const auto expected=next->GetExpectedSampleRate();
                if(sampleRate<=0 || (expected>0 && std::abs(expected-sampleRate)>1.0 && !next->SupportsArbitrarySampleRate()))
                    throw std::runtime_error("Set audio sample rate to match model");
                next->SetPrewarmOnReset(true);
                next->Reset(sampleRate,maxBlock);
                if(amp) { model=std::move(next); modelReady=true; }
                else { cabModel=std::move(next); cabModelReady=true; cabLoaded=false; }
            } else {
                juce::AudioFormatManager formats; formats.registerBasicFormats();
                std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
                if(!reader) throw std::runtime_error("Cannot decode WAV. Extract the archive first.");
                if(reader->sampleRate<=0 || reader->lengthInSamples<=0 || reader->lengthInSamples>reader->sampleRate*10 || reader->lengthInSamples>2000000)
                    throw std::runtime_error("Invalid IR length or sample rate");
                if(reader->numChannels<1 || reader->numChannels>2) throw std::runtime_error("WAV must be mono or stereo");
                int n=static_cast<int>(reader->lengthInSamples);
                juce::AudioBuffer<float> data(static_cast<int>(reader->numChannels),n);
                if(!reader->read(&data,0,n,0,true,true)) throw std::runtime_error("WAV read failed");
                juce::AudioBuffer<float> monoIR(1,n);
                monoIR.copyFrom(0,0,data,0,0,n);
                if(data.getNumChannels()==2) { monoIR.addFrom(0,0,data,1,0,n); monoIR.applyGain(0.5f); }
                if(monoIR.getMagnitude(0,n)<=0.0f) throw std::runtime_error("IR is silent");
                const juce::SpinLock::ScopedLockType guard(engineLock);
                cab.loadImpulseResponse(std::move(monoIR),reader->sampleRate,juce::dsp::Convolution::Stereo::no,juce::dsp::Convolution::Trim::no,juce::dsp::Convolution::Normalise::yes);
                if(sampleRate>0 && maxBlock>0) cab.prepare({sampleRate,static_cast<juce::uint32>(maxBlock),1});
                cabModel.reset(); cabModelReady=false; cabLoaded=true;
            }
            status.setText((amp?"AMP: ":"CAB: ")+file.getFileName(),juce::dontSendNotification);
        } catch(const std::exception& e) { status.setText(juce::String("Load error: ")+e.what(),juce::dontSendNotification); juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,"Load error",file.getFileName()+"\n"+juce::String(e.what())); }
    }
    juce::TextButton loadAmp,loadCab;
    juce::ToggleButton ampBypass,cabBypass;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::SpinLock engineLock;
    std::unique_ptr<nam::DSP> model, cabModel;
    bool cabModelReady=false;
    juce::dsp::Convolution cab;
    juce::AudioBuffer<float> work;
    std::vector<float> processed;
    double sampleRate=0;
    int maxBlock=0;
    bool modelReady=false,cabLoaded=false;
    std::atomic<bool> ampOff{false},cabOff{false};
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
    const juce::String getApplicationVersion() override { return "0.2.1"; }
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