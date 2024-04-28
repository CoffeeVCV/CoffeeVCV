#include "plugin.hpp"
#include "components.hpp"

struct Ondulo : Module
{
	enum ParamId
	{
		P_FREQ,
		P_PHASE,
		P_VSCALE,
		P_VOFFSET,
		P_WAVEFORM_BUTTON,
		P_FREQSCALE_SW,
		P_INPUTRANGE_SW,
		P_INPUTINPUTFREQRANGE_SW,
		PARAMS_LEN
	};
	enum InputId
	{
		I_FREQ,
		INPUTS_LEN
	};
	enum OutputId
	{
		O_VOUT,
		O_VINV,
		OUTPUTS_LEN
	};
	enum LightId
	{
		L_ERRFREQ,
		L_KNOBINACTIVE,
		LIGHTS_LEN
	};

	float _pi = 0;
	float _pa = 0;
	float _lastFrame = -1;
	int _waveForm = 0;
	float _freq = 0;
	float _lastFreq = -1;
	int _freqScales[4] = {1, 10, 100, 1000};
	std::string _waveName[4] = {"Sine", "Triangle", "Saw", "Square"};
	dsp::BooleanTrigger _waveButton;
	dsp::ClockDivider _lowPriority;

	float _inputVoltageranges[3] = {1, 5, 10};
	float _inputVoltageRange = 0;

	float _inputFreqRanges[4] = {10, 100, 1000, 10000};
	float _inputFreqRange = 100;

	Ondulo()
	{
		config(PARAMS_LEN, INPUTS_LEN, OUTPUTS_LEN, LIGHTS_LEN);
		configParam(P_FREQ, 0.f, 10.f, 0.f, "Frequency", "");
		configParam(P_PHASE, 0.f, 360.f, 0.f, "Phase Offset", "º");
		configParam(P_VSCALE, -10.f, 10.f, 1.f, "Scale");
		configParam(P_VOFFSET, -5.f, 5.f, 0.f, "Offset");
		configButton(P_WAVEFORM_BUTTON, "Wave");
		configSwitch(P_INPUTRANGE_SW, 0.f, 2.f, 1.f, "Input Range");
		configSwitch(P_INPUTINPUTFREQRANGE_SW, 0.f, 2.f, 1.f, "Input Frequency Range");

		configInput(I_FREQ, "Frequency");

		configOutput(O_VOUT, "vOut");
		configOutput(O_VINV, "vInv");

		paramQuantities[P_WAVEFORM_BUTTON]->description = _waveName[_waveForm];

		_lowPriority.setDivision(128);
	}

	float calculateWave(float phaseAccumulator, float phaseAdjust, int waveForm)
	{
		float output = 0.0f;
		switch (waveForm)
		{
		case 0: // Sine
			output = sin(2.0f * M_PI * (phaseAccumulator + phaseAdjust));
			break;
		case 1: // Triangle
			output = asin(sinf(2.0f * M_PI * (phaseAccumulator + phaseAdjust))) * 2.0f / M_PI;
			break;
		case 2: // Sawtooth
			output = ((2.0f * ((phaseAccumulator + phaseAdjust) - floor(phaseAccumulator + phaseAdjust))) - 1.0f);
			break;
		case 3: // Square
			output = sinf(2.0f * M_PI * (phaseAccumulator + phaseAdjust)) > 0.0f ? 1.0f : -1.0f;
			break;
		default:
			output = sinf(2.0f * M_PI * (phaseAccumulator + phaseAdjust));
			break;
		}
		//DEBUG("%f, %f, %f", output, phaseAccumulator, phaseAdjust);
		return output;
	}

	void process(const ProcessArgs &args) override
	{
		int knobFreqScale = params[P_FREQSCALE_SW].getValue();
		// process low priority
		if (_lowPriority.process())
		{
			int i = params[P_INPUTRANGE_SW].getValue();
			_inputVoltageRange = _inputVoltageranges[i];
			paramQuantities[P_INPUTRANGE_SW]->description = string::f("Input Voltage Range %.f v", _inputVoltageRange);

			int j = params[P_INPUTINPUTFREQRANGE_SW].getValue();
			_inputFreqRange = _inputFreqRanges[j];
			paramQuantities[P_INPUTINPUTFREQRANGE_SW]->description = string::f("0 - %.f hz", _inputFreqRange);

			paramQuantities[P_FREQSCALE_SW]->description = string::f("x %d", _freqScales[knobFreqScale]);

			if (_lastFreq != _freq)
			{
				paramQuantities[P_FREQ]->description = string::f("Frequency %f hz", _freq);
				_lastFreq = _freq;
			}

			lights[L_ERRFREQ].setBrightness(0);
		}

		if (_waveButton.process(params[P_WAVEFORM_BUTTON].getValue()))
		{
			_waveForm = (_waveForm + 1) % 4;
			paramQuantities[P_WAVEFORM_BUTTON]->description = _waveName[_waveForm];
		}


		if (inputs[I_FREQ].isConnected())
		{
			float _inputVoltage = inputs[I_FREQ].getVoltage();

			//detech out of range values, clamp them
			if (_inputVoltage >= _inputVoltageRange || _inputVoltage < 0)
			{
				_inputVoltage = clamp(_inputVoltage, 0.f, _inputFreqRange);
				lights[L_ERRFREQ].setBrightness(1);
			}

			_freq = _inputFreqRange * (_inputVoltage / _inputVoltageRange);
			//DEBUG("freq %f  iv %f  ivr %f", _freq, _inputVoltage, _inputFreqRange);

			lights[L_KNOBINACTIVE].setBrightness(1);
		} else {
			_freq = params[P_FREQ].getValue() * float(_freqScales[knobFreqScale]);
			lights[L_KNOBINACTIVE].setBrightness(0);
		}

		if (_freq > 0)
		{
			float delta = args.frame - _lastFrame;
			_lastFrame = args.frame;
			float phaseOffset = params[P_PHASE].getValue() / 360;

			// calculate phase increment and accumulator
			_pi = (_freq / args.sampleRate) * delta;
			_pa += _pi;
			//DEBUG("pi=%f, pa=%f", _pi, _pa);
			// reset phase accumulator if needed
			if (_pa > 1)
			{
				_pa = -1 + (_pa - 1);
			}
			float v = calculateWave(_pa, phaseOffset, _waveForm);
			// float s=params[P_SMOOTH].getValue();
			// v=floor(v/s)*s;
			v = (v * params[P_VSCALE].getValue()) + params[P_VOFFSET].getValue();
			//DEBUG("%f, %f, %f",v,params[P_VSCALE].getValue(),params[P_VOFFSET].getValue());
			outputs[O_VOUT].setVoltage(v);
			outputs[O_VINV].setVoltage(0 - v);
		}
	}
};

struct OnduloWidget : ModuleWidget
{
	OnduloWidget(Ondulo *module)
	{
		setModule(module);
		setPanel(createPanel(asset::plugin(pluginInstance, "res/Ondulo.svg")));

		float sy = 10;
		float sx = 10;
		float xOffset = 5;
		float yOffset = 15;
		float y = yOffset;
		float x = xOffset;

		addParam(createParamCentered<CoffeeInputButton5mm>(mm2px(Vec(x, y)), module, Ondulo::P_WAVEFORM_BUTTON));

		y += sy;
		addParam(createParamCentered<CoffeeSwitch4Pos>(mm2px(Vec(x, y)), module, Ondulo::P_FREQSCALE_SW));
		y += sy;
		addParam(createParamCentered<CoffeeKnob8mm>(mm2px(Vec(x, y)), module, Ondulo::P_FREQ));
		addChild(createLightCentered<TinyLight<RedLight> >(mm2px(Vec(x + 3.5, y + 3.5)), module, Ondulo::L_KNOBINACTIVE));


		y += sy;
		addParam(createParamCentered<CoffeeSwitch3PosHori>(mm2px(Vec(x, y)), module, Ondulo::P_INPUTRANGE_SW));
		y += sy;
		addParam(createParamCentered<CoffeeSwitch3PosHori>(mm2px(Vec(x, y)), module, Ondulo::P_INPUTINPUTFREQRANGE_SW));
		y += sy;
		addInput(createInputCentered<CoffeeInputPortIndicator>(mm2px(Vec(x, y)), module, Ondulo::I_FREQ));
		addChild(createLightCentered<SmallLight<RedLight> >(mm2px(Vec(x + 3.5, y + 3.5)), module, Ondulo::L_ERRFREQ));

		y += sy;
		addParam(createParamCentered<CoffeeKnob6mm>(mm2px(Vec(x, y)), module, Ondulo::P_PHASE));

		y += sy;
		addParam(createParamCentered<CoffeeKnob6mm>(mm2px(Vec(x, y)), module, Ondulo::P_VSCALE));
		y += sy;
		addParam(createParamCentered<CoffeeKnob6mm>(mm2px(Vec(x, y)), module, Ondulo::P_VOFFSET));
		y += sy;
		addOutput(createOutputCentered<CoffeeOutputPort>(mm2px(Vec(x, y)), module, Ondulo::O_VOUT));

		y += sy;
		addOutput(createOutputCentered<CoffeeOutputPort>(mm2px(Vec(x, y)), module, Ondulo::O_VINV));
	}
};

Model *modelOndulo = createModel<Ondulo, OnduloWidget>("Ondulo");