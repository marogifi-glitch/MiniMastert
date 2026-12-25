#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>

using APVTS = juce::AudioProcessorValueTreeState;

class MiniMaster : public juce::AudioProcessor
{
public:
    MiniMaster() : AudioProcessor (BusesProperties()
            .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
            .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
        params (*this, nullptr, "params", layout()) {}

    static APVTS::ParameterLayout layout()
    {
        APVTS::ParameterLayout l;
        auto add = [&l] (const char* id, const char* name, float lo, float hi, float def)
        {
            l.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { id, 1 }, name,
                   juce::NormalisableRange<float> (lo, hi, 0.1f), def));
        };
        add ("low",     "Graves (dB)",           -6.0f,  6.0f,   0.0f);
        add ("high",    "Aigus (dB)",            -6.0f,  6.0f,   0.0f);
        add ("thresh",  "Seuil compresseur (dB)", -30.0f, 0.0f, -12.0f);
        add ("ratio",   "Ratio",                  1.0f,  6.0f,   2.0f);
        add ("gain",    "Volume (dB)",            0.0f, 18.0f,   3.0f);
        add ("ceiling", "Plafond (dB)",          -6.0f,  0.0f,  -1.0f);
        return l;
    }

    void prepareToPlay (double sr, int block) override
    {
        rate = sr;
        juce::dsp::ProcessSpec spec { sr, (juce::uint32) block, 2 };
        low.prepare (spec);
        high.prepare (spec);
        comp.prepare (spec);
        comp.setAttack (20.0f);
        comp.setRelease (150.0f);
        release = (float) std::exp (-1.0 / (0.08 * sr));
        env = 1.0f;
    }

    void releaseResources() override {}

    bool isBusesLayoutSupported (const BusesLayout& b) const override
    {
        return b.getMainInputChannelSet()  == juce::AudioChannelSet::stereo()
            && b.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
    }

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        juce::ScopedNoDenormals noDenormals;
        auto value = [this] (const char* id) { return params.getRawParameterValue (id)->load(); };
        auto db = [] (float x) { return juce::Decibels::decibelsToGain (x); };
        using Coefs = juce::dsp::IIR::ArrayCoefficients<float>;

        *low.state  = Coefs::makeLowShelf  (rate, 120.0f,  0.707f, db (value ("low")));
        *high.state = Coefs::makeHighShelf (rate, 8000.0f, 0.707f, db (value ("high")));
        comp.setThreshold (value ("thresh"));
        comp.setRatio (value ("ratio"));

        juce::dsp::AudioBlock<float> block (buffer);
        juce::dsp::ProcessContextReplacing<float> context (block);
        low.process (context);
        high.process (context);
        comp.process (context);
        buffer.applyGain (db (value ("gain")));

        // Limiteur : attaque instantanee, liee en stereo
        const float ceiling = db (value ("ceiling"));
        auto* left  = buffer.getWritePointer (0);
        auto* right = buffer.getWritePointer (1);
        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            const float peak = juce::jmax (std::abs (left[i]), std::abs (right[i]));
            const float target = peak > ceiling ? ceiling / peak : 1.0f;
            env = target < env ? target : target + release * (env - target);
            left[i]  *= env;
            right[i] *= env;
        }
    }

    juce::AudioProcessorEditor* createEditor() override { return new juce::GenericAudioProcessorEditor (*this); }
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Mini Master"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& data) override
    {
        if (auto xml = params.copyState().createXml())
            copyXmlToBinary (*xml, data);
    }

    void setStateInformation (const void* data, int size) override
    {
        if (auto xml = getXmlFromBinary (data, size))
            params.replaceState (juce::ValueTree::fromXml (*xml));
    }

private:
    APVTS params;
    using Filter = juce::dsp::ProcessorDuplicator<juce::dsp::IIR::Filter<float>, juce::dsp::IIR::Coefficients<float>>;
    Filter low, high;
    juce::dsp::Compressor<float> comp;
    double rate = 44100.0;
    float env = 1.0f, release = 0.0f;
};

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new MiniMaster(); }
