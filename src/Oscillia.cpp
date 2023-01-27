#include "plugin.hpp"
#include "components.hpp"


struct Oscillia : Module {
	enum ParamId {
		P_FREQ,
		P_NOTE,
		P_OCTAVE,
		PARAMS_LEN
	};
	enum InputId {
		I_FREQ,
		I_NOTE,
		I_OCTAVE,
		INPUTS_LEN
	};
	enum OutputId {
		O_CV,
		OUTPUTS_LEN
	};
	enum LightId {
		LIGHTS_LEN
	};
	float _c4freq = 261.63f;
	float _pa=0;
	float _pi=-1;
	float _lastFrame=0;
	float _lastNote=-1;
	float _lastOctave=-1;
	float _lastFreq=-1;
	std::string _notes[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
	dsp::ClockDivider _lowPriorityClock;

	Oscillia() {
		config(PARAMS_LEN, INPUTS_LEN, OUTPUTS_LEN, LIGHTS_LEN);
		configParam(P_FREQ, 1.f, 26580.f, 440.f, "Frequency");
		configParam(P_NOTE, 0.f, 11.f, 0.f,"Note");
		paramQuantities[P_NOTE]->snapEnabled = true;
		configParam(P_OCTAVE, -5.f, 5.f, 0.f,"Octave");
		paramQuantities[P_OCTAVE]->snapEnabled = true;
		configInput(I_FREQ, "Frequency");
		configInput(I_NOTE, "Note");
		configInput(I_OCTAVE, "Octave");
		configOutput(O_CV, "");
		_lowPriorityClock.setDivision(16);
	}

	float calculateNote(float freq) {

		//Calculate the number of semitones above or below C4
		float semitones_c = 12.0f * simd::log2(freq/_c4freq);

		//Calculate the note value
		float note = simd::fmod(semitones_c, 12.0f);
		note = (note < 0) ? 0 : note;
		DEBUG("%f, %f", note, semitones_c);
		return note;
	}

	float calculateOctave(float freq) {

		//Calculate the number of semitones above or below C4
		float semitones = 12.0f * rack::simd::log2(freq/_c4freq);

		//Calculate the octave value
		float octave = floorf((semitones - 9.0f) / 12.0f);
		octave= (octave < -5.0f) ? -5 : octave;
		return octave;
	}

	float calculateFreq(float note, float octave) {

		//Calculate the number of semitones above or below C4
		float semitones = note + (octave * 12.0f) + 9.0f;

		//Calculate the frequency
		float frequency = _c4freq * simd::pow(2.0f, semitones/12.0f);

		return frequency;
	}


	std::string noteName(float note, float octave) {
		// Constants
		//calculate the note value
		int noteValue = (int) note;
		//Note name
		std::string noteName = _notes[noteValue] + std::to_string(octave + 4);
		return noteName;
	}


	void process(const ProcessArgs& args) override {
		float freq=params[P_FREQ].getValue();
		float note=params[P_NOTE].getValue();
		float octave=params[P_OCTAVE].getValue();


		if(_lowPriorityClock.process()){
			if(freq!=_lastFreq) {
				// calculate note
				note=calculateNote(freq);
				_lastNote=note;
				params[P_NOTE].setValue(note);

				// calculate octave
				octave=calculateOctave(freq);
				_lastOctave=octave;
				params[P_OCTAVE].setValue(octave);
				
				paramQuantities[P_NOTE]->description=noteName(note, octave);

				_lastFreq=freq;
			}

			if(note!=_lastNote) {
				// calculate freq
				freq=calculateFreq(note,octave);
				_lastFreq=freq;
				params[P_FREQ].setValue(freq);

				paramQuantities[P_NOTE]->description=noteName(note, octave);
				_lastNote=note;
			}

			if(octave!=_lastOctave) {
				// calculate freq
				freq=calculateFreq(note,octave);
				_lastFreq=freq;
				params[P_FREQ].setValue(freq);
				
				paramQuantities[P_NOTE]->description=noteName(note, octave);	

				_lastOctave=octave;
			}
		}
		_lastFreq=freq;
		float diff=args.frame-_lastFrame;
		_lastFrame=args.frame;
		_pi=(freq/args.sampleRate) * diff;
		_pa+=_pi;
		if(_pa>1) {
			_pa=-1+(_pa-1);
		}
		float v=simd::sin(2*M_PI*_pa);
		outputs[O_CV].setVoltage(v);
	}
};


struct OscilliaWidget : ModuleWidget {
	OscilliaWidget(Oscillia* module) {
		setModule(module);

		setPanel(createPanel(asset::plugin(pluginInstance, "res/Oscillia.svg")));

		float sy=10;
		float sx=10;
		float xOffset=5;
		float yOffset=15;
		float y=yOffset;
		float x=xOffset;
		addParam(createParamCentered<CoffeeKnob8mm>(mm2px(Vec(x, y)), module, Oscillia::P_FREQ));
		y+=sx;
		addParam(createParamCentered<CoffeeKnob8mm>(mm2px(Vec(x, y)), module, Oscillia::P_NOTE));
		y+=sx;
		addParam(createParamCentered<CoffeeKnob8mm>(mm2px(Vec(x, y)), module, Oscillia::P_OCTAVE));
		y=yOffset;
		x+=sx;
		addInput(createInputCentered<CoffeeInputPort>(mm2px(Vec(x, y)), module, Oscillia::I_FREQ));
		y+=sy;
		addInput(createInputCentered<CoffeeInputPort>(mm2px(Vec(x, y)), module, Oscillia::I_NOTE));
		y+=sy;
		addInput(createInputCentered<CoffeeInputPort>(mm2px(Vec(x, y)), module, Oscillia::I_OCTAVE));

		addOutput(createOutputCentered<CoffeeOutputPort>(mm2px(Vec(7.752, 94.423)), module, Oscillia::O_CV));
	}
};


Model* modelOscillia = createModel<Oscillia, OscilliaWidget>("Oscillia");