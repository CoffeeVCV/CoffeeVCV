#include "plugin.hpp"
#include "components.hpp"

struct Ondulo : Module
{
	enum ParamId
	{
		P_FREQ,
		P_PHASE,
		P_SMOOTH,
		P_VSCALE,
		P_VOFFSET,
		P_WAVEFORM_BUTTON,
		P_FREQSCALE_SW,
		PARAMS_LEN
	};
	enum InputId
	{
		I_FREQ,
		I_PHASE,
		I_SMOOTH,
		INPUTS_LEN
	};
	enum OutputId
	{
		O_CV1,
		OUTPUTS_LEN
	};
	enum LightId
	{
		LIGHTS_LEN
	};

	float _pi=0;
	float _pa=0;
	float _lastFrame=-1;
	int _waveForm=0;
	float _freq=0;
	float _freqScales[3]={1,10,100};
	std::string _waveName[4] = {"Sine", "Triangle", "Saw", "Square"};
	dsp::BooleanTrigger _waveButton;
	dsp::ClockDivider _lowPriority;
	bool _menuSnapPhaseOffset=false;
	int _menu_InputScale=0;
	float _menu_InputScales[3]={1,5,10};
	float _inputScale=1;
	int _menu_freqRange=0;
	float _menu_freqRanges[3]={100,1000,10000};
	float _freqRange=100;


	Ondulo()
	{
		config(PARAMS_LEN, INPUTS_LEN, OUTPUTS_LEN, LIGHTS_LEN);
		configParam(P_FREQ, 0.f, 100.f, 0.f, "Frequency", "");
		configParam(P_PHASE, 0.f, 360.f, 0.f, "Phase Offset", "º");
		configParam(P_SMOOTH, 0.f, 1.f, 0.f, "Smoothness");
		configParam(P_VSCALE, -10.f, 10.f, 1.f, "Scale");
		configParam(P_VOFFSET, -5.f, 5.f, 0.f, "Offset");
		configButton(P_WAVEFORM_BUTTON, "Wave");
		configSwitch(P_FREQSCALE_SW,0.f,2.f,1.f,"Frequency Scale");

		configInput(I_FREQ, "Frequency");
		configInput(I_PHASE, "Phase Offset");
		configInput(I_SMOOTH, "Phase Offset");

		configOutput(O_CV1, "");
		_lowPriority.setDivision(128);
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
			//output = (2.0f * (phaseAccumulator + phaseAdjust) - 1.0f);
			output = phaseAccumulator+phaseAdjust;
			if(output>1) {
				output=-1+(output-1);
			}
output = ((2.0f * ((phaseAccumulator + phaseAdjust) - floor(phaseAccumulator + phaseAdjust)))-1.0f);			break;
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
		//process low priority
		if(_lowPriority.process()){
			paramQuantities[P_PHASE]->snapEnabled = _menuSnapPhaseOffset;
			_inputScale = _menu_InputScales[_menu_InputScale];
			_freqRange = _menu_freqRanges[_menu_freqRange];
		}
		
		if (_waveButton.process(params[P_WAVEFORM_BUTTON].getValue()))
		{
			_waveForm = (_waveForm + 1) % 4;
			paramQuantities[P_WAVEFORM_BUTTON]->description = _waveName[_waveForm];
		}



		int scale=params[P_FREQSCALE_SW].getValue();
		_freq = params[P_FREQ].getValue() * _freqScales[scale];

		if(inputs[I_FREQ].isConnected()){
			_freq = clamp(inputs[I_FREQ].getVoltage(),0.f,_inputScale);
		}

		if (_freq > 0)
		{
			float delta = args.frame - _lastFrame;
			_lastFrame = args.frame;
			float phaseOffset = params[P_PHASE].getValue() / 360;

			// calculate phase increment and accumulator
			_pi = (_freq / args.sampleRate) * delta;
			_pa += _pi;

			// reset phase accumulator if needed
			if (_pa > 1)
			{
				_pa = -1 + (_pa - 1);
			}
			float v = calculateWave(_pa, phaseOffset, _waveForm);
			// DEBUG("%f %f %f %f", i, v, _pa[i], _pa[i]);
			//float s=params[P_SMOOTH].getValue();
			//v=floor(v/s)*s;
			v = (v * params[P_VSCALE].getValue()) + params[P_VOFFSET].getValue();
			outputs[O_CV1 ].setVoltage(v);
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
		addParam(createParamCentered<CoffeeKnob8mm>(mm2px(Vec(x, y)), module, Ondulo::P_FREQ));
		y+=sy;
		addParam(createParamCentered<CoffeeSwitch3PosHori>(mm2px(Vec(x, y)), module, Ondulo::P_FREQSCALE_SW));

		y += sy;
		addInput(createInputCentered<CoffeeInputPort>(mm2px(Vec(x, y)), module, Ondulo::I_FREQ));

		y += sy;
		addParam(createParamCentered<CoffeeKnob6mm>(mm2px(Vec(x, y)), module, Ondulo::P_PHASE));
		y += sy;
		addInput(createInputCentered<CoffeeInputPort>(mm2px(Vec(x, y)), module, Ondulo::I_PHASE));

		y += sy;
		addParam(createParamCentered<CoffeeKnob6mm>(mm2px(Vec(x, y)), module, Ondulo::P_SMOOTH));
		y += sy;
		addInput(createInputCentered<CoffeeInputPort>(mm2px(Vec(x, y)), module, Ondulo::I_SMOOTH));

		y += sy;
		addParam(createParamCentered<CoffeeKnob6mm>(mm2px(Vec(x, y)), module, Ondulo::P_VSCALE));
		y += sy;
		addParam(createParamCentered<CoffeeKnob6mm>(mm2px(Vec(x, y)), module, Ondulo::P_VOFFSET));
		y += sy;

		addOutput(createOutputCentered<CoffeeOutputPort>(mm2px(Vec(x, y)), module, Ondulo::O_CV1));
	}

	void appendContextMenu(Menu *menu) override
	{
		Ondulo *module = dynamic_cast<Ondulo *>(this->module);
		assert(module);
		menu->addChild(new MenuSeparator());
		menu->addChild(createSubmenuItem("SnapMenu", "", [=](Menu *menu)
										 {
			Menu* SnapMenu = new Menu();
			SnapMenu->addChild(createMenuItem("Snap Phase Offset", CHECKMARK(module->_menuSnapPhaseOffset == true), [module]() { module->_menuSnapPhaseOffset = !module->_menuSnapPhaseOffset; }));
			menu->addChild(SnapMenu); }));

		menu->addChild(createSubmenuItem("Input Scale", "", [=](Menu *menu)
										 {
			Menu* ScaleMenu = new Menu();
			ScaleMenu->addChild(createMenuItem("-1.0v to 1.0", CHECKMARK(module->_menu_InputScale == 0), [module]() { module->_menu_InputScale = 0; }));
			ScaleMenu->addChild(createMenuItem("-5.0v to 5.0", CHECKMARK(module->_menu_InputScale == 1), [module]() { module->_menu_InputScale = 1; }));
			ScaleMenu->addChild(createMenuItem("-10.0v to 10.0", CHECKMARK(module->_menu_InputScale == 2), [module]() { module->_menu_InputScale = 2; }));
			menu->addChild(ScaleMenu); }));

		menu->addChild(createSubmenuItem("Input Frequency Range", "", [=](Menu *menu)
										 {
			Menu* RangeMenu = new Menu();
			RangeMenu->addChild(createMenuItem("100hz", CHECKMARK(module->_menu_freqRange == 0), [module]() { module->_menu_freqRange = 0; }));
			RangeMenu->addChild(createMenuItem("1000hz", CHECKMARK(module->_menu_freqRange == 1), [module]() { module->_menu_freqRange = 1; }));
			RangeMenu->addChild(createMenuItem("10000hz", CHECKMARK(module->_menu_freqRange == 2), [module]() { module->_menu_freqRange = 2; }));
			menu->addChild(RangeMenu); }));	};
};

Model *modelOndulo = createModel<Ondulo, OnduloWidget>("Ondulo");