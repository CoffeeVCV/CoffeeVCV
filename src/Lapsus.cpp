#include "plugin.hpp"
#include "components.hpp"

#define NUM_STEPS 16

struct Lapsus : Module
{
	enum ParamId
	{
		P_TRIG_BUTTON,
		P_RESET_BUTTON,
		P_STEPSELECT,
		P_LOCK_FIRST_STEP_SWITCH,
		P_LOCK_LAST_STEP_SWITCH,
		P_CV_START,
		P_CV_END,
		P_CV_VAR_SCALE,
		P_CV_VAR_BIAS,
		P_CV_VAR_SHARP,
		PARAMS_LEN
	};
	enum InputId
	{
		I_TRIG,
		I_RESET,
		I_STEP,
		I_CV_START,
		I_CV_END,
		I_CV_VAR_SCALE,
		I_CV_VAR_BIAS,
		I_CV_VAR_SHARP,
		INPUTS_LEN
	};
	enum OutputId
	{
		OVAR1_CV,
		OVAR2_CV,
		OSTD_CV,
		O_EOC,
		OUTPUTS_LEN
	};
	enum LightId
	{
		ENUMS(L_ACTIVE, NUM_STEPS),
		ENUMS(L_LIMIT, NUM_STEPS),
		LIGHTS_LEN
	};

	enum LOCKED_STATE
	{
		UNLOCKED,
		LOCKED
	};

	dsp::BooleanTrigger _resetButton;
	dsp::SchmittTrigger _resetTrigger;
	dsp::BooleanTrigger _clockButton;
	dsp::SchmittTrigger _clockTrigger;
	dsp::ClockDivider _lowPriorityClock;
	dsp::PulseGenerator _eocPulse;

	int _step = 0;	   // current step
	int _steps = 0;	   // number of steps
	int _oldstep = -1; // previous steps
	bool _clock_ready = false;
	float _vout = 0.f;
	int _mode=0;

	Lapsus()
	{
		config(PARAMS_LEN, INPUTS_LEN, OUTPUTS_LEN, LIGHTS_LEN);
		configButton(P_RESET_BUTTON, "Reset");
		configButton(P_TRIG_BUTTON, "Trigger");
		configSwitch(P_LOCK_FIRST_STEP_SWITCH, 0.f, 1.f, 1.f, "Lock first step");
		configSwitch(P_LOCK_LAST_STEP_SWITCH, 0.f, 1.f, 1.f, "Lock last step");
		configParam(P_CV_START, -10.f, 10.f, 0.f, "Start v");
		configParam(P_CV_END, -10.f, 10.f, 10.f, "End v");
		configParam(P_CV_VAR_SCALE, 0.f, 5.f, 0.5f, "Variance scale");
		configParam(P_CV_VAR_BIAS, -1.f, 1.f, 0.f, "Variance bias");
		configParam(P_CV_VAR_SHARP, 0.f, 1.f, 0.f, "Variance sharpness");
		configParam(P_STEPSELECT, 1.f, NUM_STEPS, NUM_STEPS, "Steps");
		paramQuantities[P_STEPSELECT]->snapEnabled = true;

		configInput(I_RESET, "Reset");
		configInput(I_TRIG, "Trig");
		configInput(I_STEP, "Steps");
		configInput(I_CV_START, "Start v");
		configInput(I_CV_END, "End v");
		configInput(I_CV_VAR_SCALE, "Variance scale");
		configInput(I_CV_VAR_BIAS, "Variance bias");
		configInput(I_CV_VAR_SHARP, "Variance sharpness");

		configOutput(OVAR1_CV, "With variance 1");
		configOutput(OVAR2_CV, "With variance 2");
		configOutput(OSTD_CV, "No Variance");
		configOutput(O_EOC, "End of Cycle Trigger");
		_lowPriorityClock.setDivision(64);
		reset();
	}

	void reset()
	{
		_step = 0;
		_oldstep = -1;
		_clock_ready = false;
		_vout = params[P_CV_START].getValue();
		//DEBUG("Resetting");
	}

	float calculate_variance(float v_step, float sharp, float r_scale, float bias){
		float r1=random::normal();
		float r2=random::uniform() * 2 - 1;
		float r = r1 * sharp + r2 * (1 - sharp);
		float variance=v_step * r * r_scale;
		float baisedvariance = variance + (v_step * bias); 
		return baisedvariance;
	}

	void process(const ProcessArgs &args) override
	{
		if (_lowPriorityClock.process())
		{
			int old_steps=_steps;
			if (inputs[I_STEP].isConnected()){
				_steps=int(inputs[I_STEP].getVoltage() / (10.0/NUM_STEPS));
				paramQuantities[P_STEPSELECT]->description = string::f("External used : %d",_steps);
			} else {
				_steps = params[P_STEPSELECT].getValue();
				paramQuantities[P_STEPSELECT]->description = string::f("");

			}

			if(_steps != old_steps) {
				//DEBUG("steps changed from %d to %d\n", old_steps, _steps);
				reset();
			}
			



			_mode = params[P_LOCK_FIRST_STEP_SWITCH].getValue();
			if(_mode == LOCKED){
				paramQuantities[P_LOCK_FIRST_STEP_SWITCH]->description = string::f("Locked");
			} else if (_mode == UNLOCKED){
				paramQuantities[P_LOCK_FIRST_STEP_SWITCH]->description = string::f("Variable");
			} 
			_mode = params[P_LOCK_LAST_STEP_SWITCH].getValue();
			if(_mode == LOCKED){
				paramQuantities[P_LOCK_LAST_STEP_SWITCH]->description = string::f("Locked");
			} else if (_mode == UNLOCKED){
				paramQuantities[P_LOCK_LAST_STEP_SWITCH]->description = string::f("Variable");
			} 


			for (int i = 0; i < NUM_STEPS; i++)
			{
				if (i == _step)
				{
					lights[L_ACTIVE + i].setBrightness(1.0f); // Highlight the current step distinctly
				}
				else
				{
					lights[L_ACTIVE + i].setBrightness(0); // Inactive steps
					lights[L_LIMIT + i].setBrightness(0);  // Inactive steps
				}
			}
			lights[L_LIMIT + _steps-1].setBrightness(1.0f); 
		}

		// Reset trigger and button
		if (_resetButton.process(params[P_RESET_BUTTON].getValue()) || _resetTrigger.process(inputs[I_RESET].getVoltage(), 0.1f, 2.f))
		{
			reset();
		}




		// Clock button
		bool clock = _clockTrigger.process(inputs[I_TRIG].getVoltage());
		bool clockbutton = _clockButton.process(params[P_TRIG_BUTTON].getValue());
		if (_clock_ready && (clock || clockbutton))
		{
			//DEBUG("Connected clock triggerd : %d", _step);
			_clock_ready = false;

			// increment, rollover
			_step = (_step + 1) % _steps;
		}
		_clock_ready = !_clockTrigger.isHigh();

		bool eoc = _eocPulse.process(args.sampleTime);
		outputs[O_EOC].setVoltage((eoc) ? 10.f : 0.f);

		// if next step has occurred
		if (_oldstep != _step)
		{
			_oldstep = _step;
			lights[L_ACTIVE + _step].setBrightness(1);
			// Define the bounds and compute input voltages
			float v1 = inputs[I_CV_START].isConnected() ? inputs[I_CV_START].getVoltage() : params[P_CV_START].getValue();
			float v2 = inputs[I_CV_END].isConnected() ? inputs[I_CV_END].getVoltage() : params[P_CV_END].getValue();
			float r_scale = inputs[I_CV_VAR_SCALE].isConnected() ? inputs[I_CV_VAR_SCALE].getVoltage() : params[P_CV_VAR_SCALE].getValue();
			float bias = inputs[I_CV_VAR_BIAS].isConnected() ? inputs[I_CV_VAR_BIAS].getVoltage() : params[P_CV_VAR_BIAS].getValue();
			float sharp = inputs[P_CV_VAR_SHARP].isConnected() ? inputs[P_CV_VAR_SHARP].getVoltage() : params[P_CV_VAR_SHARP].getValue();

			// Compute the voltage delta and per-step increment
			float v_delta = v2 - v1;
			float v_step = v_delta / _steps;
			float result1 = v1 + (v_step * _step);  // Default result without variance
			float result2=result1;

			bool first_step_locked= params[P_LOCK_FIRST_STEP_SWITCH].getValue();
			bool last_step_locked= params[P_LOCK_LAST_STEP_SWITCH].getValue();

			bool applyVariance = true; // Initialize flag to control variance application

			if ((first_step_locked && _step == 0) || (last_step_locked && _step == _steps - 1)) {
				applyVariance = false; // Lock variance if current step is first or last and respective switch is enabled
			}

			if( applyVariance)
			{
					result1+=calculate_variance(v_step,sharp,r_scale,bias);
					result2+=calculate_variance(v_step,sharp,r_scale,bias);
					//DEBUG("Step: %d, nr: %f, Variance: %f, change %f", _step, r, variance,baisedvariance);
			}

			// Set the output voltages
			outputs[OVAR1_CV].setVoltage(result1);
			outputs[OVAR2_CV].setVoltage(result2);
			outputs[OSTD_CV].setVoltage(v1 + (v_step * _step));  // Output without variance

			if (_step == _steps - 1)
			{
				outputs[O_EOC].setVoltage(10.f);
				_eocPulse.trigger(1e-3);
			}
		}
	}
};

struct LapsusWidget : ModuleWidget
{
	LapsusWidget(Lapsus *module)
	{
		setModule(module);
		setPanel(createPanel(asset::plugin(pluginInstance, "res/Lapsus.svg")));

		float sy = 10;
		float sx = 10;
		float xOffset = 5;
		float yOffset = 15;
		float y = yOffset;
		float x = xOffset;

		addInput(createInputCentered<CoffeeInputPortButton>(mm2px(Vec(x, y)), module, Lapsus::I_TRIG));
		addParam(createParamCentered<CoffeeTinyButton>(mm2px(Vec(x + 3.5, y - 3.5)), module, Lapsus::P_TRIG_BUTTON));
		x += sx;
		// y += sy;
		addInput(createInputCentered<CoffeeInputPortButton>(mm2px(Vec(x, y)), module, Lapsus::I_RESET));
		addParam(createParamCentered<CoffeeTinyButton>(mm2px(Vec(x + 3.5, y - 3.5)), module, Lapsus::P_RESET_BUTTON));

		x = xOffset;
		y += sy;
		addParam(createParamCentered<CoffeeKnob8mm>(mm2px(Vec(x, y)), module, Lapsus::P_STEPSELECT));

		// lights
		x += sx / 2;
		for (int i = 0; i < 16; i++)
		{
			int ix = i % 4; // Determines the row by integer division
			int iy = i / 4; // Determines the column by modulus

			int lx = x + (ix * 2) + 2; // Calculate the x-coordinate for the light
			int ly = y + (iy * 2) - 4; // Calculate the y-coordinate for the light
			addChild(createLightCentered<TinyLight<WhiteLight> >(mm2px(Vec(lx, ly)), module, Lapsus::L_ACTIVE + i));
			addChild(createLightCentered<TinyLight<YellowLight> >(mm2px(Vec(lx, ly)), module, Lapsus::L_LIMIT + i));
		}
		x = xOffset;
		y += sy;
		addInput(createInputCentered<CoffeeInputPort>(mm2px(Vec(x, y)), module, Lapsus::I_STEP));
		x+=sx;
		addOutput(createOutputCentered<CoffeeOutputPort>(mm2px(Vec(x, y)), module, Lapsus::O_EOC));

		x = xOffset;
		y += sy;
		addParam(createParamCentered<CoffeeKnob6mm>(mm2px(Vec(x, y)), module, Lapsus::P_CV_START));
		x+=sx;
		addParam(createParamCentered<CoffeeKnob6mm>(mm2px(Vec(x, y)), module, Lapsus::P_CV_END));

		x = xOffset;
		y += sy;
		addInput(createInputCentered<CoffeeInputPort>(mm2px(Vec(x, y)), module, Lapsus::I_CV_START));
		x += sx;
		addInput(createInputCentered<CoffeeInputPort>(mm2px(Vec(x, y)), module, Lapsus::I_CV_END));

		x = xOffset;
		y += sy;
		addParam(createParamCentered<CoffeeSwitch2PosHori>(mm2px(Vec(x, y)), module, Lapsus::P_LOCK_FIRST_STEP_SWITCH));
		x +=sx;
		addParam(createParamCentered<CoffeeSwitch2PosHori>(mm2px(Vec(x, y)), module, Lapsus::P_LOCK_LAST_STEP_SWITCH));


		x = xOffset;
		y += sy;
		addParam(createParamCentered<CoffeeKnob6mm>(mm2px(Vec(x, y)), module, Lapsus::P_CV_VAR_SCALE));
		x += sx;
		addInput(createInputCentered<CoffeeInputPort>(mm2px(Vec(x, y)), module, Lapsus::I_CV_VAR_SCALE));

		x = xOffset;
		y += sy;
		addParam(createParamCentered<CoffeeKnob6mm>(mm2px(Vec(x, y)), module, Lapsus::P_CV_VAR_BIAS));
		x += sx;
		addInput(createInputCentered<CoffeeInputPort>(mm2px(Vec(x, y)), module, Lapsus::I_CV_VAR_BIAS));

		x = xOffset;
		y += sy;
		addParam(createParamCentered<CoffeeKnob6mm>(mm2px(Vec(x, y)), module, Lapsus::P_CV_VAR_SHARP));
		x += sx;
		addInput(createInputCentered<CoffeeInputPort>(mm2px(Vec(x, y)), module, Lapsus::I_CV_VAR_SHARP));

		x = xOffset+sx;
		y += sy;
		addOutput(createOutputCentered<CoffeeOutputPort>(mm2px(Vec(x, y)), module, Lapsus::OSTD_CV));


		x = xOffset;
		y += sy;
		addOutput(createOutputCentered<CoffeeOutputPort>(mm2px(Vec(x, y)), module, Lapsus::OVAR1_CV));
		x += sx;
		addOutput(createOutputCentered<CoffeeOutputPort>(mm2px(Vec(x, y)), module, Lapsus::OVAR2_CV));


	}
};

Model *modelLapsus = createModel<Lapsus, LapsusWidget>("Lapsus");