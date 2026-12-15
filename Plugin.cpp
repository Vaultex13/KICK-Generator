#include <juce_audio_utils/juce_audio_utils.h>
#include "Synth.h"
#include <atomic>

static const char* const ids[] = { "Note", "Chute", "Vitesse", "Tube", "Drive", "Harmoniques", "Longueur", "Attaque", "Grave", "Brillance" };
struct Range { double low, high, step; };
static const Range ranges[] = { { 24, 72, 1 }, { 0, 8, 0.1 }, { 8, 120, 1 }, { 0.7, 0.985, 0.001 }, { 1, 14, 0.1 },
                                { 0, 1, 0.01 }, { 0.12, 1.2, 0.01 }, { 0, 2, 0.01 }, { 0, 2, 0.01 }, { 2000, 16000, 100 } };
static double& field(pvc::Params& p, int i)
{
    double* f[] = { &p.note, &p.drop, &p.speed, &p.tube, &p.drive, &p.harmonics, &p.length, &p.click, &p.sub, &p.tone };
    return *f[i];
}

class Processor : public juce::AudioProcessor
{
public:
    Processor() : AudioProcessor(BusesProperties().withOutput("Sortie", juce::AudioChannelSet::stereo(), true)) { rebuild(); }

    pvc::Params params;
    std::vector<float> sound;          // lu par l'interface
    std::atomic<bool> loop { false };
    std::atomic<double> bpm { 150.0 };

    void rebuild()
    {
        sound = pvc::render(params);
        const juce::SpinLock::ScopedLockType guard(lock);
        playing = sound;
        root = params.note;
    }
    void trigger() { hit = true; }

    void prepareToPlay(double sr, int) override { rate = sr; position = -1.0; }
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& l) const override
    {
        return l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo()
            || l.getMainOutputChannelSet() == juce::AudioChannelSet::mono();
    }

    void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) override
    {
        audio.clear();
        if (auto* head = getPlayHead())
            if (auto pos = head->getPosition())
                if (auto t = pos->getBpm()) bpm = *t;
        const juce::SpinLock::ScopedTryLockType guard(lock);
        if (! guard.isLocked()) return;

        auto event = midi.begin();
        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            // Notes MIDI : C5 dans FL (60) joue le son tel quel, les autres le transposent.
            while (event != midi.end() && (*event).samplePosition <= i)
            {
                const auto m = (*event).getMessage();
                if (m.isNoteOn())
                {
                    position = 0.0;
                    speed = std::pow(2.0, (m.getNoteNumber() - 60) / 12.0);
                    volume = m.getFloatVelocity();
                }
                ++event;
            }
            if (loop && (clock += 1.0) >= rate * 60.0 / bpm) { clock = 0.0; hit = true; }
            if (hit.exchange(false)) { position = 0.0; speed = 1.0; volume = 1.0f; }

            if (position >= 0 && position < (double) playing.size() - 1)
            {
                const size_t k = (size_t) position;
                const float frac = (float) (position - (double) k);
                const float s = (playing[k] * (1 - frac) + playing[k + 1] * frac) * volume;
                for (int c = 0; c < audio.getNumChannels(); ++c) audio.setSample(c, i, s);
                position += speed * pvc::sampleRate / rate;
            }
        }
        midi.clear();
    }

    juce::File writeWav() const
    {
        const auto name = "PVC " + juce::MidiMessage::getMidiNoteName((int) params.note, true, true, 5);
        auto file = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("PVC Generator");
        file.createDirectory();
        file = file.getNonexistentChildFile(name, ".wav");   // garde sur le disque : FL le relit a chaque ouverture
        juce::AudioBuffer<float> buffer(1, (int) sound.size());
        buffer.copyFrom(0, 0, sound.data(), (int) sound.size());
        juce::WavAudioFormat format;
        if (auto* stream = file.createOutputStream().release())
        {
            std::unique_ptr<juce::AudioFormatWriter> writer(format.createWriterFor(stream, pvc::sampleRate, 1, 24, {}, 0));
            if (writer != nullptr) writer->writeFromAudioSampleBuffer(buffer, 0, buffer.getNumSamples());
            else delete stream;
        }
        return file;
    }

    void getStateInformation(juce::MemoryBlock& data) override
    {
        juce::MemoryOutputStream out(data, false);
        for (int i = 0; i < 10; ++i) out.writeDouble(field(params, i));
        out.writeDouble(params.horn);
    }
    void setStateInformation(const void* data, int size) override
    {
        if (size < 80) return;
        juce::MemoryInputStream in(data, (size_t) size, false);
        for (int i = 0; i < 10; ++i) field(params, i) = juce::jlimit(ranges[i].low, ranges[i].high, in.readDouble());
        params.horn = in.isExhausted() ? 0.0 : in.readDouble();
        rebuild();
        ++revision;
    }
    int revision = 0;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "PVC Generator"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 1.2; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

private:
    juce::SpinLock lock;
    std::vector<float> playing;
    std::atomic<bool> hit { false };
    double rate = 44100.0, position = -1.0, speed = 1.0, clock = 1.0e9, root = 43;
    float volume = 1.0f;
};

static const juce::Colour ink(0xff0b0b16), card(0xff14162c), violet(0xff8b5cff), cyan(0xff6fd6ff), paper(0xffe9eaf6);

struct Skin : juce::LookAndFeel_V4
{
    Skin()
    {
        setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        setColour(juce::Slider::textBoxTextColourId, paper);
        setColour(juce::TextButton::buttonColourId, juce::Colour(0xff25283f));
        setColour(juce::TextButton::buttonOnColourId, violet);
        setColour(juce::TextButton::textColourOffId, paper);
    }
    void drawRotarySlider(juce::Graphics& g, int x, int y, int w, int h, float pos, float from, float to, juce::Slider&) override
    {
        const auto a = juce::Rectangle<int>(x, y, w, h).toFloat().reduced(4.0f);
        const float r = juce::jmin(a.getWidth(), a.getHeight()) * 0.5f, angle = from + pos * (to - from);
        const auto c = a.getCentre();
        juce::Path track, value;
        track.addCentredArc(c.x, c.y, r, r, 0, from, to, true);
        value.addCentredArc(c.x, c.y, r, r, 0, from, angle, true);
        g.setColour(paper.withAlpha(0.13f));
        g.strokePath(track, juce::PathStrokeType(3.5f));
        g.setColour(violet.withAlpha(0.3f));
        g.strokePath(value, juce::PathStrokeType(9.0f));
        g.setColour(cyan);
        g.strokePath(value, juce::PathStrokeType(3.5f));
        const float cap = r - 7.0f;
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff4a4e66), c.x, c.y - cap, juce::Colour(0xff15161f), c.x, c.y + cap, false));
        g.fillEllipse(c.x - cap, c.y - cap, cap * 2, cap * 2);
        g.setColour(juce::Colours::white);
        g.drawLine({ c.getPointOnCircumference(cap * 0.4f, angle), c.getPointOnCircumference(cap - 2.0f, angle) }, 2.5f);
    }
};

struct DragZone : juce::Component
{
    std::function<void()> onDrag;
    bool started = false;
    void paint(juce::Graphics& g) override
    {
        g.setColour(violet);
        g.fillRoundedRectangle(getLocalBounds().toFloat(), 8.0f);
        g.setColour(juce::Colours::white);
        g.setFont(juce::Font(juce::FontOptions(15.0f, juce::Font::bold)));
        g.drawText("GLISSER LE WAV VERS FL STUDIO", getLocalBounds(), juce::Justification::centred);
    }
    void mouseDown(const juce::MouseEvent&) override { started = false; }
    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (! started && e.getDistanceFromDragStart() > 6 && onDrag) { started = true; onDrag(); }
    }
};

class Editor : public juce::AudioProcessorEditor, public juce::DragAndDropContainer, private juce::Timer
{
public:
    explicit Editor(Processor& owner) : AudioProcessorEditor(owner), proc(owner)
    {
        setLookAndFeel(&skin);
        for (int i = 0; i < 10; ++i)
        {
            auto& k = knobs[i];
            addAndMakeVisible(k);
            k.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
            k.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 74, 18);
            k.setRange(ranges[i].low, ranges[i].high, ranges[i].step);
            if (i == 0) k.textFromValueFunction = [](double v) { return juce::MidiMessage::getMidiNoteName((int) v, true, true, 5); };
            k.onValueChange = [this, i] { field(proc.params, i) = knobs[i].getValue(); dirty = true; };
        }
        const char* names[] = { "ROND", "CLAQUANT", "SALE", "CORNE", "AL\xc3\x89" "ATOIRE", "JOUER", "BOUCLE" };
        for (int i = 0; i < 7; ++i)
        {
            buttons[i].setButtonText(juce::String::fromUTF8(names[i]));
            addAndMakeVisible(buttons[i]);
        }
        for (int i = 0; i < 4; ++i) buttons[i].onClick = [this, i] { use(pvc::preset(i)); };
        buttons[4].onClick = [this] { randomise(); };
        buttons[5].onClick = [this] { proc.trigger(); };
        buttons[6].setClickingTogglesState(true);
        buttons[6].setToggleState(proc.loop, juce::dontSendNotification);
        buttons[6].onClick = [this] { proc.loop = buttons[6].getToggleState(); };

        addAndMakeVisible(drag);
        drag.onDrag = [this]
        {
            apply();
            const auto file = proc.writeWav();
            performExternalDragDropOfFiles({ file.getFullPathName() }, false, this);
        };
        sync();
        setSize(760, 520);
        startTimerHz(30);
    }
    ~Editor() override { setLookAndFeel(nullptr); }

    void resized() override
    {
        for (int i = 0; i < 5; ++i) buttons[i].setBounds(260 + i * 99, 14, 93, 32);
        for (int i = 0; i < 10; ++i) knobs[i].setBounds(12 + (i % 5) * 148, 232 + (i / 5) * 108, 144, 86);
        buttons[5].setBounds(12, 458, 100, 48);
        buttons[6].setBounds(120, 458, 100, 48);
        drag.setBounds(232, 458, 516, 48);
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(ink);
        g.setColour(paper);
        g.setFont(juce::Font(juce::FontOptions(22.0f, juce::Font::bold)));
        g.drawText("PVC GENERATOR", 16, 14, 240, 32, juce::Justification::centredLeft);

        const juce::Rectangle<float> screen(12, 58, 736, 162);
        g.setColour(juce::Colour(0xff070812));
        g.fillRoundedRectangle(screen, 8.0f);
        g.setColour(card);
        g.fillRoundedRectangle(12, 228, 736, 220, 8.0f);
        const auto& s = proc.sound;
        const int width = (int) screen.getWidth() - 8;
        for (int x = 0; x < width; ++x)   // forme d'onde
        {
            const size_t a = (size_t) x * s.size() / (size_t) width, b = (size_t) (x + 1) * s.size() / (size_t) width;
            float low = 0, high = 0;
            for (size_t i = a; i < b; ++i) { low = std::min(low, s[i]); high = std::max(high, s[i]); }
            g.setColour(violet.interpolatedWith(cyan, (float) x / (float) width));
            g.fillRect(16.0f + (float) x, screen.getCentreY() - high * 74.0f, 1.0f, juce::jmax(1.0f, (high - low) * 74.0f));
        }
        g.setColour(paper.withAlpha(0.65f));
        g.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
        for (int i = 0; i < 10; ++i)
            g.drawText(juce::String(ids[i]).toUpperCase(), 12 + (i % 5) * 148, 318 + (i / 5) * 108, 144, 16, juce::Justification::centred);
    }

private:
    void sync()
    {
        for (int i = 0; i < 10; ++i) { knobs[i].setValue(field(proc.params, i), juce::dontSendNotification); knobs[i].updateText(); }
        seen = proc.revision;
    }
    void apply() { if (dirty) { dirty = false; proc.rebuild(); repaint(); } }
    void use(const pvc::Params& p)
    {
        proc.params = p;
        dirty = true;
        apply();
        sync();
        proc.trigger();
    }
    void randomise()
    {
        auto& r = juce::Random::getSystemRandom();
        auto between = [&r](double a, double b) { return a + (b - a) * r.nextDouble(); };
        auto p = proc.params;                     // on garde la note
        p.drop = between(1.0, 5.5); p.speed = between(22, 70); p.tube = between(0.9, 0.983);
        p.drive = between(2.5, 11); p.harmonics = between(0.15, 0.85); p.length = between(0.25, 0.55);
        p.click = between(0.5, 1.4); p.sub = between(0.4, 1.2); p.tone = 100.0 * r.nextInt({ 60, 140 });
        use(p);
    }
    void timerCallback() override
    {
        if (seen != proc.revision) { sync(); repaint(); }
        if (dirty && ! juce::ModifierKeys::getCurrentModifiers().isAnyMouseButtonDown()) { apply(); proc.trigger(); }
    }

    Processor& proc;
    Skin skin;
    juce::Slider knobs[10];
    juce::TextButton buttons[7];
    DragZone drag;
    bool dirty = false;
    int seen = 0;
};

juce::AudioProcessorEditor* Processor::createEditor() { return new Editor(*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new Processor(); }
