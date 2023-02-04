#include "plugin.hpp"
#include "components.hpp"
#define NUM_LFO 8

struct Lentus : Module
{
	enum ParamId
	{
		P_FREQ,
		P_FREQ_SW,
		ENUMS(P_LFOFACTOR, NUM_LFO),
		ENUMS(P_PHASEOFFSET, NUM_LFO),
		ENUMS(P_FACTOR_SW, NUM_LFO),
		ENUMS(P_WAVE_BUTTON, NUM_LFO),
		P_SCALE,
		P_OFFSET,
		P_RESET_BUTTON,
		PARAMS_LEN
	};
	enum InputId
	{
		I_FREQ,
		I_CLOCK,
		I_RESET,
		INPUTS_LEN
	};
	enum OutputId
	{
		O_CV,
		ENUMS(O_LFO, NUM_LFO),
		OUTPUTS_LEN
	};
	enum LightId
	{
		L_ERRFREQ,
		ENUMS(L_ACTIVE, NUM_LFO),
		ENUMS(L_WAVE, NUM_LFO * 4),
		LIGHTS_LEN
	};
	float _pa[NUM_LFO];
	float _pi[NUM_LFO];
	float _lastPhaseAdjust[NUM_LFO];
	int _waveForm[NUM_LFO];
	float _lfofactor[NUM_LFO];
	float _lastlfofactor[NUM_LFO];

	float _tempo = 0;
	bool _ready = false;
	float _lastFrame = 0;
	float _lastClockFrame = 0;
	float _lastFreq = -1;
	float _freq = 0;
	float _rate = 0;
	float _freqScales[3] = {0.01f, 0.1f, 1.f};

	int _menu_stepInputScale = 0;
	float _menu_stepInputScales[3] = {1.f, 5.f, 10.f};
	bool _menuSnapFactor = true;
	bool _menuSnapPhaseOffset = true;

	std::string _waveName[4] = {"Sine", "Triangle", "Saw", "Square"};

	dsp::BooleanTrigger _waveButton[NUM_LFO];
	dsp::BooleanTrigger resetButton;
	dsp::SchmittTrigger resetTrigger;

	dsp::ClockDivider _lowPriorityClock;
	dsp::SchmittTrigger _clockTrigger;

	Lentus()
	{
		config(PARAMS_LEN, INPUTS_LEN, OUTPUTS_LEN, LIGHTS_LEN);
		configButton(P_RESET_BUTTON, "Reset");
		configParam(P_FREQ, 0.f, 100.f, 0.f, "Frequency", "Hz");
		configSwitch(P_FREQ_SW, 0, 2, 0, string::f("Frequency Scale"), {"0.01", "0.1", "1"});
		configParam(P_SCALE, -10.f, 10.f, 1.f, "Output Scale");
		configParam(P_OFFSET, -10.f, 10.f, 0.f, "Output Offset");
		for (int i = 0; i < NUM_LFO; i++)
		{
			configButton(P_WAVE_BUTTON + i, string::f("LFO %d wave", i + 1));
			configParam(P_LFOFACTOR + i, 0.f, 16.f, 0.f, string::f("LFO %d factor", i + 1));
			paramQuantities[P_LFOFACTOR + i]->snapEnabled = true;
			configParam(P_PHASEOFFSET + i, 0.f, 360.f, 1.f, string::f("LFO %d Phase Offset", i + 1));
			paramQuantities[P_PHASEOFFSET + i]->snapEnabled = true;
			configOutput(O_LFO + i, string::f("LFO %d output", i + 1));
			configSwitch(P_FACTOR_SW + i, 0, 1, 0, string::f("LFO %d mode", i + 1), {"Divider", "Multiplier"});
		}
		configInput(I_CLOCK, "External Clock");
		configInput(I_RESET, "External Reset");
		configInput(I_FREQ, "External Frequency");
		configOutput(O_CV, "");

		_lowPriorityClock.setDivision(128);
		_ready = true;

		// zero the arrays
		for (int i = 0; i < NUM_LFO; i++)
		{
			_waveForm[i] = 0;
		}
		reset();
	}

	void reset()
	{
		for (int i = 0; i < NUM_LFO; i++)
		{
			_pa[i] = 0;
			_pi[i] = 0;
			_lfofactor[i] = -1;
			_lastlfofactor[i] = -1;
		}
	}

	float calculateWave(float phaseAccumulator, float phaseAdjust, int waveForm)
	{
		float output = 0.0f;
		switch (waveForm)
		{
		case 0: // Sine
			output = simd::sin(2.0f * M_PI * (phaseAccumulator + phaseAdjust));
			break;
		case 1: // Triangle
			output = asin(sinf(2.0f * M_PI * (phaseAccumulator + phaseAdjust))) * 2.0f / M_PI;
			break;
		case 2: // Sawtooth
			output = (2.0f * (phaseAccumulator + phaseAdjust) - 1.0f);
			break;
		case 3: // Square
			output = sinf(2.0f * M_PI * (phaseAccumulator + phaseAdjust)) > 0.0f ? 1.0f : -1.0f;
			break;
		default:
			output = sinf(2.0f * M_PI * (phaseAccumulator + phaseAdjust));
		}
		return output;
	}

	void process(const ProcessArgs &args) override
	{
		// do low priority stuff
		if (_lowPriorityClock.process())
		{
			for (int i = 0; i < NUM_LFO; i++)
			{
				//set snap on/off
				paramQuantities[P_LFOFACTOR + i]->snapEnabled = _menuSnapFactor;
				paramQuantities[P_PHASEOFFSET + i]->snapEnabled = _menuSnapPhaseOffset;
				paramQuantities[P_WAVE_BUTTON + i]->description = _waveName[_waveForm[i]];

				//set active light
				if (params[P_LFOFACTOR + i].getValue() == 0)
				{
					lights[L_ACTIVE + i].setBrightness(0);
				}
				else
				{
					lights[L_ACTIVE + i].setBrightness(1);
				}

				//set wavefrom light
				for (int j = 0; j < 4; j++)
				{
					int k = (i * 4) +j;
					DEBUG("k=%d, wf=%d",k,_waveForm[i]);
					float v = (_waveForm[i] == j ) ? 1 : 0;
					lights[L_WAVE + k].setBrightness(v);
				}
			}
		}

		for (int i = 0; i < NUM_LFO; i++)
		{
			if (_waveButton[i].process(params[P_WAVE_BUTTON + i].getValue()))
			{
				_waveForm[i] = (_waveForm[i] + 1) % 4;
				DEBUG("%d %d", i, _waveForm[i]);
				paramQuantities[P_WAVE_BUTTON + i]->description = _waveName[i];
			}
		}

		// Reset trigger and button
		if (resetButton.process(params[P_RESET_BUTTON].getValue()) | resetTrigger.process(inputs[I_RESET].getVoltage(), 0.1f, 2.f))
		{
			reset();
		}

		// get the frequency from the dial - default source
		int scale = params[P_FACTOR_SW].getValue();
		_freq = params[P_FREQ].getValue() * _freqScales[scale];

		// or use the clock if it's connected
		// clock trigger
		if (inputs[I_CLOCK].isConnected())
		{
			bool clock = _clockTrigger.process(inputs[I_CLOCK].getVoltage());
			if (_ready && clock)
			{
				_ready = false;

				// calculate tempo, so that we can calculate the gate time
				if (_lastClockFrame > 0)
				{
					float clockDelta = args.frame - _lastClockFrame;
					_freq = 1 / (clockDelta / args.sampleRate);
				}
				_lastClockFrame = args.frame;
			}
			_ready = !_clockTrigger.isHigh();
		}

		// or use the freq input, if connected.
		if (inputs[P_FREQ].isConnected())
		{
			_freq = inputs[I_FREQ].getVoltage();
			if (_freq < 0)
			{
				_freq = 0;
				lights[L_ERRFREQ].setBrightness(1);
			}
			else
			{
				lights[L_ERRFREQ].setBrightness(0);
			}
		}

		if (_freq > 0)
		{
			// calculate lfos
			float delta = args.frame - _lastFrame;
			_lastFrame = args.frame;
			// loop though each lfo
			float summedOutput = 0;
			for (int i = 0; i < NUM_LFO; i++)
			{
				// if first run or knob changed, get the knob value
				if (_lfofactor[i] == -1 || _lastlfofactor[i] != params[P_LFOFACTOR + i].getValue())
				{
					_lfofactor[i] = params[P_LFOFACTOR + i].getValue();
					_lastlfofactor[i] = _lfofactor[i];
				}

				if (_lfofactor[i] != 0)
				{ // zero means don't need to calculate anything
					float phaseOffset = params[P_PHASEOFFSET + i].getValue() / 360;
					float thisFreq = 0;

					// divide or multiply
					if (params[P_FACTOR_SW + i].getValue() == 0)
					{
						thisFreq = _freq / _lfofactor[i];
					}
					else
					{
						thisFreq = _freq * _lfofactor[i];
					}

					// calculate phase increment and accumulator
					_pi[i] = (thisFreq / args.sampleRate) * delta;
					_pa[i] += _pi[i];

					// reset phase accumulator if needed
					if (_pa[i] > 1)
					{
						_pa[i] = -1 + (_pa[i] - 1);
					}
					float v = calculateWave(_pa[i], phaseOffset, _waveForm[i]);
					// DEBUG("%f %f %f %f", i, v, _pa[i], _pa[i]);
					v = (v * params[P_SCALE].getValue()) + params[P_OFFSET].getValue();
					outputs[O_LFO + i].setVoltage(v);
					summedOutput += v;
				}
				else
				{
					outputs[O_LFO + i].setVoltage(0.f);
				}
				outputs[O_CV].setVoltage(summedOutput);
			}
		}
	}
};

struct LentusWidget : ModuleWidget
{
	LentusWidget(Lentus *module)
	{
		setModule(module);

		setPanel(createPanel(asset::plugin(pluginInstance, "res/Lentus.svg")));

		float sy = 10;
		float sx = 10;
		float xOffset = 5;
		float yOffset = 15;
		float y = yOffset;
		float x = xOffset;

		addParam(createParamCentered<CoffeeKnob8mm>(mm2px(Vec(x, y)), module, Lentus::P_FREQ));
		x += sx;
		addParam(createParamCentered<CoffeeSwitch3PosVert>(mm2px(Vec(x, y)), module, Lentus::P_FREQ_SW));
		x += sx;

		addInput(createInputCentered<CoffeeInputPortIndicator>(mm2px(Vec(x, y)), module, Lentus::I_FREQ));
		addChild(createLightCentered<SmallLight<RedLight> >(mm2px(Vec(x + 3.5, y + 3.5)), module, Lentus::L_ERRFREQ));
		x += sx;
		addInput(createInputCentered<CoffeeInputPort>(mm2px(Vec(x, y)), module, Lentus::I_CLOCK));
		x += sx;
		addInput(createInputCentered<CoffeeInputPortButton>(mm2px(Vec(x, y)), module, Lentus::I_RESET));
		addParam(createParamCentered<CoffeeTinyButton>(mm2px(Vec(x + 3.5, y - 3.5)), module, Lentus::P_RESET_BUTTON));
		x = xOffset;
		y += sy;
		addParam(createParamCentered<CoffeeKnob6mm>(mm2px(Vec(x, y)), module, Lentus::P_SCALE));
		x += sx;
		addParam(createParamCentered<CoffeeKnob6mm>(mm2px(Vec(x, y)), module, Lentus::P_OFFSET));
		x += sx;
		addOutput(createOutputCentered<CoffeeOutputPort>(mm2px(Vec(x, y)), module, Lentus::O_CV));

		y += sy + sy;
		for (int i = 0; i < NUM_LFO; i++)
		{
			x = xOffset;
			addParam(createParamCentered<CoffeeSwitch2PosVert>(mm2px(Vec(x, y)), module, Lentus::P_FACTOR_SW + i));
			addParam(createParamCentered<Coffee3mmButtonPale>(mm2px(Vec(x + 4.25, y - 2.25)), module, Lentus::P_WAVE_BUTTON + i));

			addChild(createLightCentered<TinyLight<WhiteLight> >(mm2px(Vec(x + 3.5, y + 0.5)), module, Lentus::L_WAVE + (i * 4)+1));
			addChild(createLightCentered<TinyLight<WhiteLight> >(mm2px(Vec(x + 5, y + 1)), module, Lentus::L_WAVE + (i * 4)+2));
			addChild(createLightCentered<TinyLight<WhiteLight> >(mm2px(Vec(x + 3.5, y + 1.5)), module, Lentus::L_WAVE + (i * 4)+3));
			addChild(createLightCentered<TinyLight<WhiteLight> >(mm2px(Vec(x + 5, y + 2)), module, Lentus::L_WAVE + (i * 4)+4));

			x += sx;
			addParam(createParamCentered<CoffeeKnob8mm>(mm2px(Vec(x, y)), module, Lentus::P_LFOFACTOR + i));
			addChild(createLightCentered<TinyLight<WhiteLight> >(mm2px(Vec(x + 3.5, y + 3.5)), module, Lentus::L_ACTIVE + i));

			x += sx;
			addParam(createParamCentered<CoffeeKnob6mm>(mm2px(Vec(x, y)), module, Lentus::P_PHASEOFFSET + i));
			x += sx;
			addOutput(createOutputCentered<CoffeeOutputPort>(mm2px(Vec(x, y)), module, Lentus::O_LFO + i));
			y += sy;
		}
	}

	void appendContextMenu(Menu *menu) override
	{
		Lentus *module = dynamic_cast<Lentus *>(this->module);
		assert(module);
		menu->addChild(new MenuSeparator());
		menu->addChild(createSubmenuItem("SnapMenu", "", [=](Menu *menu)
										 {
			Menu* SnapMenu = new Menu();
			SnapMenu->addChild(createMenuItem("Snap LFO Factor", CHECKMARK(module->_menuSnapFactor == true), [module]() { module->_menuSnapFactor = !module->_menuSnapFactor; }));
			SnapMenu->addChild(createMenuItem("Snap Phase Offset", CHECKMARK(module->_menuSnapPhaseOffset == true), [module]() { module->_menuSnapPhaseOffset = !module->_menuSnapPhaseOffset; }));
			menu->addChild(SnapMenu); }));

		menu->addChild(createSubmenuItem("Output Scale", "", [=](Menu *menu)
										 {
			Menu* ScaleMenu = new Menu();
			ScaleMenu->addChild(createMenuItem("-1.0v to 1.0", CHECKMARK(module->_menu_stepInputScale == 0), [module]() { module->_menu_stepInputScale = 0; }));
			ScaleMenu->addChild(createMenuItem("-5.0v to 5.0", CHECKMARK(module->_menu_stepInputScale == 1), [module]() { module->_menu_stepInputScale = 1; }));
			ScaleMenu->addChild(createMenuItem("-10.0v to 10.0", CHECKMARK(module->_menu_stepInputScale == 2), [module]() { module->_menu_stepInputScale = 2; }));
			menu->addChild(ScaleMenu); }));
	};
};

Model *modelLentus = createModel<Lentus, LentusWidget>("Lentus");