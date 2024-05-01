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
		P_MODE_SWITCH,
		P_CV1,
		P_CV2,
		P_CV3,
		P_CV4,
		PARAMS_LEN
	};
	enum InputId
	{
		I_TRIG,
		I_RESET,
		I_STEP,
		I_CV1,
		I_CV2,
		I_CV3,
		I_CV4,
		INPUTS_LEN
	};
	enum OutputId
	{
		OVAR_CV,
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

	enum Mode
	{
		BALANCED,
		ADDITIVE,
		SUBTRACTIVE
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
		configSwitch(P_MODE_SWITCH, 0.f, 2.f, 0.f, "Variance Mode");
		configParam(P_CV1, -10.f, 10.f, 0.f, "Start V");
		configParam(P_CV2, -10.f, 10.f, 10.f, "Target V");
		configParam(P_CV3, 0.f, 5.f, 0.5f, "Upper variance%");
		configParam(P_CV4, 0.f, 5.f, 0.5f, "Lower variance%");
		configParam(P_STEPSELECT, 1.f, NUM_STEPS, NUM_STEPS, "Steps");
		paramQuantities[P_STEPSELECT]->snapEnabled = true;

		configInput(I_RESET, "Reset");
		configInput(I_TRIG, "Trig");
		configInput(I_STEP, "Steps");
		configInput(I_CV1, "Start V");
		configInput(I_CV2, "Target V");
		configInput(I_CV3, "Upper variance%");
		configInput(I_CV4, "Lower variance%");

		configOutput(OVAR_CV, "With variance");
		configOutput(OSTD_CV, "No Variance");
		configOutput(O_EOC, "End of Cycle Trigger");
		_lowPriorityClock.setDivision(128);
		reset();
	}

	void reset()
	{
		_step = 0;
		_oldstep = -1;
		_clock_ready = false;
		_vout = params[P_CV1].getValue();
		_steps = params[P_STEPSELECT].getValue();
	}

	void process(const ProcessArgs &args) override
	{
		if (_lowPriorityClock.process())
		{
			_mode = params[P_MODE_SWITCH].getValue();
			if(_mode == BALANCED){
				paramQuantities[P_MODE_SWITCH]->description = string::f("Mode : Balanced");
			} else if (_mode == ADDITIVE){
				paramQuantities[P_MODE_SWITCH]->description = string::f("Mode : Additive");
			} else if (_mode == SUBTRACTIVE){
				paramQuantities[P_MODE_SWITCH]->description = string::f("Mode : Subtractive");
			}

			if (params[P_STEPSELECT].getValue() != _steps)
			{
				reset();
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
		if (_resetButton.process(params[P_RESET_BUTTON].getValue()) | _resetTrigger.process(inputs[I_RESET].getVoltage(), 0.1f, 2.f))
		{
			reset();
		}

		// Clock button
		bool clock = _clockTrigger.process(inputs[I_TRIG].getVoltage());
		bool clockbutton = _clockButton.process(params[P_TRIG_BUTTON].getValue());
		if (_clock_ready && (clock || clockbutton))
		{
			DEBUG("Connected clock triggerd : %d", _step);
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
			lights[L_ACTIVE + _step].setBrightness(255);
			// Define the bounds and compute input voltages
			float v1 = inputs[I_CV1].isConnected() ? inputs[I_CV1].getVoltage() : params[P_CV1].getValue();
			float v2 = inputs[I_CV2].isConnected() ? inputs[I_CV2].getVoltage() : params[P_CV2].getValue();
			float upperVariance = inputs[I_CV3].isConnected() ? inputs[I_CV3].getVoltage() : params[P_CV3].getValue();
			float lowerVariance = inputs[I_CV4].isConnected() ? inputs[I_CV4].getVoltage() : params[P_CV4].getValue();

			// Compute the voltage delta and per-step increment
			float v_delta = v2 - v1;
			float v_step = v_delta / _steps;
			float variance = 0;
			float result = v1 + (v_step * _step);  // Default result without variance

			// Apply variance only on steps between the first and last
			if (_step >= 1 && _step < _steps - 1)
			{
				// Calculate random variance within the range specified by upper and lower variance
				float varianceRange = fabs(upperVariance - lowerVariance);
				float minVariance = fmin(upperVariance, lowerVariance);
				variance = minVariance + (random::uniform() * varianceRange);

				// Apply variance based on the current mode
				switch (_mode)
				{
					case ADDITIVE:
						result += variance;
						break;
					case SUBTRACTIVE:
						result -= variance;
						break;
					default:
						// Balancing variance: apply randomly as addition or subtraction
						variance = (random::uniform() * 2 - 1) * variance;  // Randomly decide direction
						result += variance;
						break;
				}
			}

			// Debug output to help trace values during development or testing
			DEBUG("Step: %d, Start V: %f, Target V: %f, Variance: %f", _step, v1, v2, variance);

			// Set the output voltages
			outputs[OVAR_CV].setVoltage(result);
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
		x = xOffset+sx;
		y += sy;
		addOutput(createOutputCentered<CoffeeOutputPort>(mm2px(Vec(x, y)), module, Lapsus::O_EOC));

		x = xOffset;
		y += sy+sy;
		addParam(createParamCentered<CoffeeSwitch3PosHori>(mm2px(Vec(x, y)), module, Lapsus::P_MODE_SWITCH));

		x = xOffset;
		y += sy;
		addParam(createParamCentered<CoffeeKnob6mm>(mm2px(Vec(x, y)), module, Lapsus::P_CV1));
		x += sx;
		addInput(createInputCentered<CoffeeInputPort>(mm2px(Vec(x, y)), module, Lapsus::I_CV1));

		x = xOffset;
		y += sy;
		addParam(createParamCentered<CoffeeKnob6mm>(mm2px(Vec(x, y)), module, Lapsus::P_CV2));
		x += sx;
		addInput(createInputCentered<CoffeeInputPort>(mm2px(Vec(x, y)), module, Lapsus::I_CV2));



		x = xOffset;
		y += sy;
		addParam(createParamCentered<CoffeeKnob6mm>(mm2px(Vec(x, y)), module, Lapsus::P_CV3));
		x += sx;
		addInput(createInputCentered<CoffeeInputPort>(mm2px(Vec(x, y)), module, Lapsus::I_CV3));

		x = xOffset;
		y += sy;
		addParam(createParamCentered<CoffeeKnob6mm>(mm2px(Vec(x, y)), module, Lapsus::P_CV4));
		x += sx;
		addInput(createInputCentered<CoffeeInputPort>(mm2px(Vec(x, y)), module, Lapsus::I_CV4));


		x = xOffset;
		y += sy+sy;
		addOutput(createOutputCentered<CoffeeOutputPort>(mm2px(Vec(x, y)), module, Lapsus::OSTD_CV));
		x += sx;
		addOutput(createOutputCentered<CoffeeOutputPort>(mm2px(Vec(x, y)), module, Lapsus::OVAR_CV));


	}
};

Model *modelLapsus = createModel<Lapsus, LapsusWidget>("Lapsus");