#include <juce_audio_utils/juce_audio_utils.h>
#include <atomic>
using namespace juce;

static const char* ids[]   = { "amount", "color", "width", "attack", "release", "output" };
static const char* names[] = { "AMOUNT", "COLOR", "WIDTH", "ATTACK", "RELEASE", "OUTPUT" };

class Processor : public AudioProcessor
{
public:
    AudioProcessorValueTreeState state { *this, nullptr, "STATE", layout() };
    std::atomic<float> level { 0.0f };

    Processor() : AudioProcessor (BusesProperties().withInput ("Input", AudioChannelSet::stereo())
                                                   .withOutput ("Output", AudioChannelSet::stereo())) {}

    static AudioProcessorValueTreeState::ParameterLayout layout()
    {
        AudioProcessorValueTreeState::ParameterLayout l;
        auto add = [&l] (int i, NormalisableRange<float> r, float def)
        { l.add (std::make_unique<AudioParameterFloat> (ParameterID { ids[i], 1 }, names[i], r, def)); };
        add (0, { 0.0f, 100.0f }, 35.0f);
        add (1, { 0.0f, 100.0f }, 48.0f);
        add (2, { 0.0f, 100.0f }, 72.0f);
        add (3, { 1.0f, 100.0f, 0.0f, 0.5f }, 12.0f);
        add (4, { 10.0f, 1000.0f, 0.0f, 0.4f }, 240.0f);
        add (5, { -24.0f, 12.0f }, 0.0f);
        return l;
    }

    float get (int i) const { return state.getRawParameterValue (ids[i])->load(); }

    void prepareToPlay (double sr, int) override
    {
        rate = sr; env = 0; low[0] = low[1] = high[0] = high[1] = 0;
        amt.reset (sr, 0.03); wid.reset (sr, 0.03); out.reset (sr, 0.03);
        amt.setCurrentAndTargetValue (get (0) / 100.0f);
        wid.setCurrentAndTargetValue (get (2) / 100.0f);
        out.setCurrentAndTargetValue (Decibels::decibelsToGain (get (5)));
    }
    void releaseResources() override {}

    bool isBusesLayoutSupported (const BusesLayout& b) const override
    {
        auto o = b.getMainOutputChannelSet();
        return o == b.getMainInputChannelSet() && (o == AudioChannelSet::mono() || o == AudioChannelSet::stereo());
    }

    void processBlock (AudioBuffer<float>& buf, MidiBuffer&) override
    {
        ScopedNoDenormals noDenormals;
        const int ch = jmin (2, buf.getNumChannels());
        const float color = get (1) / 100.0f;
        auto coef = [this] (double hz) { return (float) (1.0 - std::exp (-MathConstants<double>::twoPi * jmin (hz, rate * 0.45) / rate)); };
        const float hp = coef (500.0 * std::pow (16.0, color)), lp = coef (6000.0 * std::pow (3.0, color));
        const float att = (float) std::exp (-1.0 / (rate * get (3) * 0.001));
        const float rel = (float) std::exp (-1.0 / (rate * get (4) * 0.001));
        amt.setTargetValue (get (0) / 100.0f);
        wid.setTargetValue (get (2) / 100.0f);
        out.setTargetValue (Decibels::decibelsToGain (get (5)));

        for (int n = 0; n < buf.getNumSamples(); ++n)
        {
            float peak = 0;
            for (int c = 0; c < ch; ++c) peak = jmax (peak, std::abs (buf.getSample (c, n)));
            env = peak + (peak > env ? att : rel) * (env - peak);

            const float a = amt.getNextValue(), w = wid.getNextValue(), g = out.getNextValue();
            const float n1 = rnd.nextFloat() * 2 - 1, n2 = rnd.nextFloat() * 2 - 1;
            const float norm = std::sqrt ((1 - w) * (1 - w) + w * w);
            const float noise[2] = { n1, ((1 - w) * n1 + w * n2) / norm };

            for (int c = 0; c < ch; ++c)
            {
                high[c] += hp * (noise[c] - high[c]);
                low[c]  += lp * ((noise[c] - high[c]) - low[c]);
                buf.setSample (c, n, (buf.getSample (c, n) + low[c] * a * a * env) * g);
            }
        }
        level = jmin (1.0f, env);
    }

    AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const String getName() const override { return "Noise Cosmion"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 1.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const String getProgramName (int) override { return {}; }
    void changeProgramName (int, const String&) override {}
    void getStateInformation (MemoryBlock& d) override
    { if (auto x = state.copyState().createXml()) copyXmlToBinary (*x, d); }
    void setStateInformation (const void* d, int size) override
    { if (auto x = getXmlFromBinary (d, size)) state.replaceState (ValueTree::fromXml (*x)); }

private:
    double rate = 44100;
    float env = 0, low[2] {}, high[2] {};
    Random rnd;
    SmoothedValue<float> amt, wid, out;
};

struct Look : LookAndFeel_V4
{
    void drawRotarySlider (Graphics& g, int x, int y, int w, int h, float pos, float a0, float a1, Slider&) override
    {
        auto c = Rectangle<int> (x, y, w, h).toFloat().getCentre();
        const float r = w * 0.5f - 3, a = a0 + pos * (a1 - a0), body = r * (w > 100 ? 0.76f : 0.69f);
        auto arc = [&] (float to, Colour col)
        {
            Path p; p.addCentredArc (c.x, c.y, r, r, 0, a0, to, true);
            g.setColour (col); g.strokePath (p, PathStrokeType (2.0f, PathStrokeType::curved, PathStrokeType::rounded));
        };
        arc (a1, Colour (0xff303030)); arc (a, Colour (0xffd0d0d0));
        g.setColour (Colour (0xff171717)); g.fillEllipse (c.x - body, c.y - body, body * 2, body * 2);
        g.setColour (Colour (0xff333333)); g.drawEllipse (c.x - body, c.y - body, body * 2, body * 2, 1.0f);
        g.setColour (Colours::white);
        g.drawLine ({ c.getPointOnCircumference (body * 0.68f, a), c.getPointOnCircumference (body * 0.9f, a) }, 2.0f);
    }
};

class Editor : public AudioProcessorEditor, private Timer
{
public:
    Editor (Processor& pr) : AudioProcessorEditor (pr), p (pr)
    {
        for (int i = 0; i < 6; ++i)
        {
            auto& s = knobs[i];
            s.setSliderStyle (Slider::RotaryHorizontalVerticalDrag);
            s.setTextBoxStyle (Slider::NoTextBox, true, 0, 0);
            s.setRotaryParameters (MathConstants<float>::pi * 1.25f, MathConstants<float>::pi * 2.75f, true);
            s.setLookAndFeel (&look);
            addAndMakeVisible (s);
            links[i] = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (p.state, ids[i], s);
        }
        Random r (7);
        for (auto& d : dust)
            d = { r.nextFloat() * MathConstants<float>::twoPi,
                  (r.nextFloat() - 0.5f) * r.nextFloat() * 2.0f, r.nextFloat() };
        setSize (600, 600);
        knobs[0].setBounds (219, 204, 162, 162);
        for (int i = 1; i < 6; ++i) knobs[i].setBounds (129 + (i - 1) * 85 - 22, 523, 44, 44);
        startTimerHz (30);
    }
    ~Editor() override { for (auto& s : knobs) s.setLookAndFeel (nullptr); }

    void paint (Graphics& g) override
    {
        g.fillAll (Colours::black);
        const float amount = p.get (0) / 100.0f, width = p.get (2) / 100.0f;

        // anillo de polvo estelar: más denso con Amount, más abierto con Width
        const int count = 500 + (int) (amount * 2500);
        for (int i = 0; i < count; ++i)
        {
            auto& d = dust[(size_t) i];
            const float a = d.angle + phase * (0.3f + d.bright * 0.2f);
            const float r = 148 + std::sin (a * 3 + phase) * 4 + d.offset * (16 + width * 34 + level * 20);
            const float size = d.bright > 0.98f ? 2.2f : 0.9f;
            g.setColour (Colours::white.withAlpha (jlimit (0.05f, 1.0f, d.bright * (0.45f + level) * (1.0f - std::abs (d.offset) * 0.6f))));
            g.fillEllipse (300 + std::cos (a) * r, 300 + std::sin (a) * r, size, size);
        }

        // logo: letra C con un planeta
        Path c; c.addPieSegment (270, 27, 42, 42, MathConstants<float>::pi * 0.72f, MathConstants<float>::pi * 2.28f, 0.0f);
        g.setColour (Colours::white); g.fillPath (c);
        g.setColour (Colours::black); g.fillEllipse (296, 42, 13, 13);
        Path ring; ring.addEllipse (291, 45, 26, 6);
        ring.applyTransform (AffineTransform::rotation (-0.3f, 304, 48));
        g.strokePath (ring, PathStrokeType (1.5f));

        auto text = [&g] (const String& t, float h, float kern, int cx, int y, Colour col)
        {
            g.setColour (col);
            g.setFont (Font (FontOptions (h).withKerningFactor (kern)));
            g.drawText (t, cx - 200, y, 400, 24, Justification::centred);
        };
        text ("NOISE COSMION", 23, 0.42f, 300, 77, Colours::white);

        for (int i = 0; i < 6; ++i)
        {
            const float v = p.get (i);
            const String value = i < 3 ? String (roundToInt (v)) + " %"
                               : i < 5 ? String (roundToInt (v)) + " ms"
                                       : String (v, 1) + " dB";
            const int cx = i == 0 ? 300 : 129 + (i - 1) * 85;
            text (names[i], i == 0 ? 14.0f : 13.0f, 0.1f, cx, i == 0 ? 370 : 502, Colour (0xffdddddd));
            text (value, 11, 0, cx, i == 0 ? 385 : 558, Colour (0xff888888));
        }
    }

private:
    void timerCallback() override
    {
        level += 0.3f * (p.level.load() - level);
        phase += 0.008f + level * 0.03f;
        repaint();
    }

    struct Dust { float angle, offset, bright; };
    Processor& p;
    Look look;
    Slider knobs[6];
    std::unique_ptr<AudioProcessorValueTreeState::SliderAttachment> links[6];
    std::array<Dust, 3000> dust;
    float phase = 0, level = 0;
};

AudioProcessorEditor* Processor::createEditor() { return new Editor (*this); }
AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new Processor(); }
