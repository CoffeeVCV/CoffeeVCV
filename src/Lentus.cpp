#include "plugin.hpp"
#include "components.hpp"
#define NUM_LFO 8

struct Lentus : Module {
	enum ParamId {
		P_FREQ,
		ENUMS(P_LFOFACTOR,NUM_LFO),
		ENUMS(P_PHASEOFFSET,NUM_LFO),
		ENUMS(P_FACTOR_SW,NUM_LFO),
		P_RESET_BUTTON,
		P_SWING,
		P_EOCPHASEOFFSET,
		PARAMS_LEN
	};
	enum InputId {
		I_FREQ,
		I_CLOCK,
		I_RESET,
		INPUTS_LEN
	};
	enum OutputId {
		O_CV,
		ENUMS(O_LFO,NUM_LFO),
		ENUMS(O_EOC,NUM_LFO),
		OUTPUTS_LEN
	};
	enum LightId {
		LIGHTS_LEN
	};
	float _pa[NUM_LFO];
	float _pi[NUM_LFO];
	float _lastPhaseAdjust[NUM_LFO];	
	float _lfofactor[NUM_LFO];
	float _lastlfofactor[NUM_LFO];

	float _tempo=0;
	bool _ready=false;
	float _lastFrame=0;
	float _lastClockFrame=0;
	float _lastFreq=-1;
	float _freq=0;
	float _rate=0;

	int _menu_stepInputScale=0;
	float _menu_stepInputScales[3] = {1.f, 5.f, 10.f};
	bool _menuSnapFactor=true;
	bool _menuSnapPhaseOffset=true;

	dsp::PulseGenerator _eocPulse[NUM_LFO];

	dsp::BooleanTrigger resetButton;
	dsp::SchmittTrigger resetTrigger;

	dsp::ClockDivider _lowPriorityClock;
	dsp::SchmittTrigger _clockTrigger;

	Lentus() {
		config(PARAMS_LEN, INPUTS_LEN, OUTPUTS_LEN, LIGHTS_LEN);
		configButton(P_RESET_BUTTON, "Reset");
		configParam(P_FREQ, 0.001f, 100.f, 4.f, "Frequency");
		configParam(P_SWING, 0.f, 5.f, 0.f, "Swing% +/-");
		configParam(P_EOCPHASEOFFSET, 0.f, 360.f, 0.f, "EOC Phase Offset Degrees");
		for(int i=0; i<NUM_LFO; i++){
			configParam(P_LFOFACTOR +i , 0.f, 16.f, 0.f, string::f("LFO %d factor", i + 1));
			paramQuantities[P_LFOFACTOR+i]->snapEnabled = true;
			configParam(P_PHASEOFFSET + i, 0.f, 360.f, 1.f, string::f("LFO %d Phase Offset", i + 1));
			paramQuantities[P_PHASEOFFSET+i]->snapEnabled = true;
			configOutput(O_LFO + i, string::f("LFO %d output", i + 1));
			configOutput(O_EOC + i, string::f("LFO %d End of Cycle", i + 1));
			configSwitch(P_FACTOR_SW+i, 0, 1, 0, string::f("LFO %d mode", i + 1), {"Divider", "Multiplier"});

		}
		configInput(I_CLOCK,"External Clock");
		configInput(I_RESET,"External Reset");
		configInput(I_FREQ,"External Frequency");
		configOutput(O_CV, "");

		_lowPriorityClock.setDivision(32);
		_ready = true;

		//zero the arrays
		reset();
	}

	void reset(){
		for(int i=0; i<NUM_LFO; i++){
			_pa[i]=0;
			_pi[i]=0;
			_lfofactor[i]=-1;
			_lastlfofactor[i]=-1;
		}
	}

	void process(const ProcessArgs& args) override {
		//do low priority stuff
		if(_lowPriorityClock.process()){
			for(int i=0; i<NUM_LFO; i++){
				paramQuantities[P_LFOFACTOR+i]->snapEnabled = _menuSnapFactor;
				paramQuantities[P_PHASEOFFSET+i]->snapEnabled = _menuSnapPhaseOffset;
			}
		}



		// Reset trigger and button
		if (resetButton.process(params[P_RESET_BUTTON].getValue()) | resetTrigger.process(inputs[I_RESET].getVoltage(), 0.1f, 2.f))
		{
			reset();
		}

		// clock trigger 
		bool clock = _clockTrigger.process(inputs[I_CLOCK].getVoltage());
		if (_ready && clock )
		{
			_ready = false;

			// calculate tempo, so that we can calculate the gate time
			if (_lastClockFrame > 0)
			{
				float clockDelta = args.frame - _lastClockFrame;
				_freq = 1/(clockDelta / args.sampleRate);
				//DEBUG("delta = %f, freq=%f", clockDelta,_freq);
			}
			_lastClockFrame = args.frame;
		}
		_ready = !_clockTrigger.isHigh();
		
		// calculate lfos
		float delta=args.frame - _lastFrame;
		_lastFrame=args.frame;
		//loop though each lfo
		for(int i=0;i<NUM_LFO;i++){

			// check eoc
			bool eoc = _eocPulse[i].process(args.sampleTime);
			outputs[O_EOC+i].setVoltage((eoc) ? 10.f : 0.f);

			float lfofactor=_lfofactor[i];
			//if first run or knob changed, get the knob value
			if(lfofactor==-1 || _lastlfofactor[i]!=params[P_LFOFACTOR+i].getValue()){
				lfofactor=params[P_LFOFACTOR+i].getValue();
				_lfofactor[i]=lfofactor;
				_lastlfofactor[i]=lfofactor;
			}

			if(lfofactor!=0){  // zero means don't need to calculate anything
				float phaseOffset=params[P_PHASEOFFSET+i].getValue()/360;
				float thisFreq=0;


				//divide or multiply
				if(params[P_FACTOR_SW+i].getValue()==0){
					thisFreq=_freq/_lfofactor[i];
				} else {
					thisFreq=_freq*_lfofactor[i]; 
				}

				//calculate phase increment and accumulator
				_pi[i]=(thisFreq/args.sampleRate) * delta;
				_pa[i]+=_pi[i];

				//if (abs(simd::sin(2*M_PI*_pa[i])-1)< 0.0001f) {
				if (abs(simd::fmod(_pa[i]+(params[P_EOCPHASEOFFSET].getValue()/360.0f),1))< 0.0001f) {
					DEBUG("%f %f",_pa[i],params[P_EOCPHASEOFFSET].getValue());
					outputs[O_EOC+i].setVoltage(10.f);
					_eocPulse[i].trigger(1e-3);
				}

				//reset phase accumulator if needed
				if(_pa[i]>1) {
					_pa[i]=-1+(_pa[i]-1);
					//DEBUG("%f",_pa[i]);

					//calculate swing
					_lfofactor[i]=params[P_LFOFACTOR+i].getValue();
					float newfactor=_lfofactor[i];
					float r=random::normal();
					float swing=params[P_SWING].getValue();
					if (r >= 0) {
						newfactor += (swing * r);
					} else {
						newfactor -= (swing * -r);
					}
					//DEBUG("%f %f",_lfofactor[i], newfactor);


				}
				float v=simd::sin(2*M_PI*(_pa[i]+phaseOffset));
				//DEBUG("%f %f %f %f", i, v, _pa[i], _pa[i]);
				outputs[O_LFO+i].setVoltage(v);
			} else {
				outputs[O_LFO+i].setVoltage(0.f);
			}
		}
	}
};



struct LentusWidget : ModuleWidget {
	LentusWidget(Lentus* module) {
		setModule(module);

		setPanel(createPanel(asset::plugin(pluginInstance, "res/Lentus.svg")));

		float sy=10;
		float sx=10;
		float xOffset=5;
		float yOffset=15;
		float y=yOffset;
		float x=xOffset;

		addInput(createInputCentered<CoffeeInputPort>(mm2px(Vec(x, y)), module, Lentus::I_CLOCK));
		x+=sx;
		addInput(createInputCentered<CoffeeInputPortButton>(mm2px(Vec(x, y)), module, Lentus::I_RESET));
		addParam(createParamCentered<CoffeeTinyButton>(mm2px(Vec(x + 3.5, y - 3.5)), module, Lentus::P_RESET_BUTTON));
		x-=sx;
		y+=sy;
		addInput(createInputCentered<CoffeeInputPort>(mm2px(Vec(x, y)), module, Lentus::I_FREQ));
		x+=sx;
		addParam(createParamCentered<CoffeeKnob8mm>(mm2px(Vec(x, y)), module, Lentus::P_SWING));
		x+=sx;
		addParam(createParamCentered<CoffeeKnob8mm>(mm2px(Vec(x, y)), module, Lentus::P_EOCPHASEOFFSET)); 
		x+=sx;
		addOutput(createOutputCentered<CoffeeOutputPort>(mm2px(Vec(x, y)), module, Lentus::O_CV));

		y+=sy+sy;
		for(int i=0; i<NUM_LFO;i++){
			x=xOffset;
			addParam(createParamCentered<CoffeeSwitch2PosVert>(mm2px(Vec(x, y)), module, Lentus::P_FACTOR_SW+i));
			x+=sx;
			addParam(createParamCentered<CoffeeKnob8mm>(mm2px(Vec(x, y)), module, Lentus::P_LFOFACTOR +i));
			x+=sx;			
			addParam(createParamCentered<CoffeeKnob6mm>(mm2px(Vec(x, y)), module, Lentus::P_PHASEOFFSET+i));
			x+=sx;	
			addOutput(createOutputCentered<CoffeeOutputPort>(mm2px(Vec(x, y)), module, Lentus::O_LFO + i));
			x+=sy;
			addOutput(createOutputCentered<CoffeeOutputPort>(mm2px(Vec(x, y)), module, Lentus::O_EOC + i));
			y+=sy;		}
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


Model* modelLentus = createModel<Lentus, LentusWidget>("Lentus");